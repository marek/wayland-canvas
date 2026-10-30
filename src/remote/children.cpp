#include "remote/children.h"

#include <sys/prctl.h>

#include <algorithm>
#include <csignal>

namespace remote {

namespace {

// Runs in the forked child before it executes its program.
void die_with_parent(gpointer) {
	prctl(PR_SET_PDEATHSIG, SIGTERM);
}

} // namespace

SubprocessPtr Children::start(const std::vector<std::string> &argv, GSubprocessFlags flags,
		std::string &why) {
	if (ending_) {
		why = "the session is ending";
		return nullptr;
	}
	const Handle<GSubprocessLauncher, g_object_unref> launcher(g_subprocess_launcher_new(flags));
	g_subprocess_launcher_set_child_setup(launcher.get(), die_with_parent, nullptr, nullptr);
	std::vector<const char *> arguments;
	for (const std::string &argument : argv) {
		arguments.push_back(argument.c_str());
	}
	arguments.push_back(nullptr);
	GError *raw = nullptr;
	SubprocessPtr child(g_subprocess_launcher_spawnv(launcher.get(), arguments.data(), &raw));
	if (child == nullptr) {
		why = raw != nullptr ? raw->message : "the program could not be started";
		g_clear_error(&raw);
		return nullptr;
	}
	running_.emplace_back(static_cast<GSubprocess *>(g_object_ref(child.get())));
	const GSubprocess *watched = child.get();
	const AsyncCallback waited = completion([this, token = life_.token(), watched](GObject *, GAsyncResult *) {
		if (!token.expired()) {
			exited(watched);
		}
	});
	g_subprocess_wait_async(child.get(), nullptr, waited.function, waited.data);
	return child;
}

void Children::end_all(unsigned grace_ms, std::function<void()> done) {
	ending_ = true;
	done_ = std::move(done);
	for (const SubprocessPtr &child : running_) {
		g_subprocess_send_signal(child.get(), SIGTERM);
	}
	grace_.after(grace_ms, [this] {
		for (const SubprocessPtr &child : running_) {
			g_subprocess_force_exit(child.get());
		}
	});
	check_done();
}

void Children::exited(const GSubprocess *child) {
	std::erase_if(running_, [child](const SubprocessPtr &running) { return running.get() == child; });
	check_done();
}

void Children::check_done() {
	if (!ending_ || !running_.empty() || !done_ || settle_.armed()) {
		return;
	}
	settle_.after(0, [this] {
		grace_.cancel();
		std::function<void()> done = std::move(done_);
		done_ = nullptr;
		done();
	});
}

} // namespace remote
