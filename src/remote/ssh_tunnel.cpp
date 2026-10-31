#include "remote/ssh_tunnel.h"

#include <format>

namespace remote {

SshTunnel::SshTunnel(Children &children, const std::vector<std::string> &argv,
		TransportEvents &events)
	: events_(events) {
	process_ = children.start(argv,
		static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE
			| G_SUBPROCESS_FLAGS_STDERR_PIPE), failure_);
	if (process_ == nullptr) {
		start_failed_.after(0, [this] { events_.closed(failure_); });
		return;
	}
	out_ = std::make_unique<StreamReader>(g_subprocess_get_stdout_pipe(process_.get()),
		[this](std::span<const std::uint8_t> bytes) { events_.received(bytes); },
		[this](std::string why) {
			failure_ = std::move(why);
			part_over();
		});
	err_ = std::make_unique<StreamReader>(g_subprocess_get_stderr_pipe(process_.get()),
		[this](std::span<const std::uint8_t> bytes) {
			error_text_.append(reinterpret_cast<const char *>(bytes.data()), bytes.size());
		},
		[this](std::string) { part_over(); });
	// a failed write shows as the process ending
	in_ = std::make_unique<StreamWriter>(g_subprocess_get_stdin_pipe(process_.get()),
		[](std::string) {});
	const AsyncCallback exited = completion([this, token = life_.token()](GObject *, GAsyncResult *) {
		if (!token.expired()) {
			part_over();
		}
	});
	g_subprocess_wait_async(process_.get(), nullptr, exited.function, exited.data);
}

SshTunnel::~SshTunnel() {
	if (process_ != nullptr) {
		g_subprocess_force_exit(process_.get());
	}
}

void SshTunnel::write(std::span<const std::uint8_t> bytes) {
	if (in_ != nullptr) {
		in_->write(bytes);
	}
}

void SshTunnel::finish(std::function<void()> done) {
	if (in_ == nullptr || parts_left_ == 0) {
		done();
		return;
	}
	finished_ = std::move(done);
	in_->drained([this] {
		g_output_stream_close(g_subprocess_get_stdin_pipe(process_.get()), nullptr, nullptr);
	});
}

void SshTunnel::part_over() {
	if (--parts_left_ == 0) {
		events_.closed(detail());
		tell_finished();
	}
}

void SshTunnel::tell_finished() {
	if (finished_ == nullptr) {
		return;
	}
	const std::function<void()> done = std::move(finished_);
	finished_ = nullptr;
	done();
}

// What the tunnel said at its end, or how it ended when it said nothing.
std::string SshTunnel::detail() const {
	if (!error_text_.empty()) {
		return error_text_;
	}
	if (!failure_.empty()) {
		return failure_;
	}
	if (g_subprocess_get_if_exited(process_.get()) && g_subprocess_get_exit_status(process_.get()) != 0) {
		return std::format("ssh ended with status {}", g_subprocess_get_exit_status(process_.get()));
	}
	return {};
}

} // namespace remote
