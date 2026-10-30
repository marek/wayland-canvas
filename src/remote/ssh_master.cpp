#include "remote/ssh_master.h"

#include <glib/gstdio.h>

namespace remote {

namespace {

constexpr unsigned ready_poll_ms = 50;

} // namespace

SshMaster::SshMaster(Children &children, SshTarget target, SshMasterEvents &events)
	: events_(events), target_(std::move(target)) {
	remove_control_path();
	process_ = children.start(master_argv(target_),
		static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_PIPE),
		error_text_);
	if (process_ == nullptr) {
		start_failed_.after(0, [this] { events_.master_ended(error_text_, -1); });
		return;
	}
	err_ = std::make_unique<StreamReader>(g_subprocess_get_stderr_pipe(process_.get()),
		[this](std::span<const std::uint8_t> bytes) {
			error_text_.append(reinterpret_cast<const char *>(bytes.data()), bytes.size());
		},
		[this](std::string) {
			err_over_ = true;
			ended();
		});
	const AsyncCallback exited = completion([this, token = life_.token()](GObject *, GAsyncResult *) {
		if (token.expired()) {
			return;
		}
		exited_ = true;
		ended();
	});
	g_subprocess_wait_async(process_.get(), nullptr, exited.function, exited.data);
	ready_poll_.every(ready_poll_ms, [this] {
		if (exited_) {
			return false;
		}
		if (!g_file_test(target_.control_path.c_str(), G_FILE_TEST_EXISTS)) {
			return true;
		}
		ready_ = true;
		events_.master_ready();
		return false;
	});
}

void SshMaster::remove_control_path() const {
	g_unlink(target_.control_path.c_str());
}

void SshMaster::ended() {
	if (!err_over_ || !exited_) {
		return;
	}
	ready_poll_.cancel();
	const bool exited_normally = g_subprocess_get_if_exited(process_.get());
	events_.master_ended(error_text_, exited_normally ? g_subprocess_get_exit_status(process_.get()) : -1);
}

} // namespace remote
