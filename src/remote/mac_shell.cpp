#include "remote/mac_shell.h"

#include <cstdio>

#include "remote/sentences.h"

namespace remote {

namespace {

constexpr unsigned deadline_ms = 20000;

using BytesPtr = Handle<GBytes, g_bytes_unref>;

std::string text_of(GBytes *bytes) {
	if (bytes == nullptr) {
		return {};
	}
	gsize size = 0;
	const char *data = static_cast<const char *>(g_bytes_get_data(bytes, &size));
	return std::string(data != nullptr ? data : "", size);
}

} // namespace

MacShell::MacShell(Children &children, SshTarget target)
	: children_(children), target_(std::move(target)) {}

void MacShell::run(std::string command, std::string input, Done done) {
	queue_.push_back({std::move(command), std::move(input), std::move(done)});
	if (!running_) {
		next();
	}
}

void MacShell::next() {
	if (queue_.empty()) {
		return;
	}
	running_ = std::move(queue_.front());
	queue_.pop_front();
	std::string why;
	process_ = children_.start(command_argv(target_, running_->command),
		static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE
			| G_SUBPROCESS_FLAGS_STDERR_PIPE), why);
	if (process_ == nullptr) {
		std::fprintf(stderr, "wayland-canvas-remote: cannot run %s: %s\n", running_->command.c_str(),
			why.c_str());
		finish(std::nullopt);
		return;
	}
	const AsyncCallback ended = completion([this, token = life_.token()](GObject *source,
			GAsyncResult *result) {
		GBytes *out = nullptr;
		GBytes *err = nullptr;
		g_subprocess_communicate_finish(G_SUBPROCESS(source), result, &out, &err, nullptr);
		const BytesPtr out_owner(out);
		const BytesPtr err_owner(err);
		if (token.expired()) {
			return;
		}
		if (!g_subprocess_get_if_exited(G_SUBPROCESS(source))
				|| g_subprocess_get_exit_status(G_SUBPROCESS(source)) != 0) {
			std::fprintf(stderr, "wayland-canvas-remote: %s on the Mac failed: %s\n",
				running_->command.c_str(), last_line(text_of(err)).c_str());
			finish(std::nullopt);
			return;
		}
		finish(text_of(out));
	});
	const BytesPtr input(g_bytes_new(running_->input.data(), running_->input.size()));
	g_subprocess_communicate_async(process_.get(), input.get(), nullptr, ended.function, ended.data);
	deadline_.after(deadline_ms, [this] { g_subprocess_force_exit(process_.get()); });
}

void MacShell::finish(std::optional<std::string> output) {
	deadline_.cancel();
	process_.reset();
	const Done done = std::move(running_->done);
	running_.reset();
	done(std::move(output));
	if (!running_) {
		next();
	}
}

} // namespace remote
