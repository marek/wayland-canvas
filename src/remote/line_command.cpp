#include "remote/line_command.h"

#include <format>
#include <functional>
#include <utility>

#include "remote/sentences.h"

namespace remote {

namespace {

// The most of a command's standard error that is kept: only its last line is reported.
constexpr std::size_t error_tail_bytes = 16 * 1024;

struct Later {
	Lifetime::Token token;
	std::function<void()> function;
};

// Runs `function` from the main loop, never inside the call that asked, unless the owner of
// `token` is gone by then. It may destroy that owner.
void later(Lifetime::Token token, std::function<void()> function) {
	g_idle_add_once([](gpointer data) {
		const std::unique_ptr<Later> job(static_cast<Later *>(data));
		if (!job->token.expired()) {
			job->function();
		}
	}, new Later{std::move(token), std::move(function)});
}

} // namespace

LineCommand::LineCommand(Children &children, std::vector<std::string> argv, std::string input,
		LineCommandEvents &events)
	: events_(events), cancel_(g_cancellable_new()), input_(std::move(input)) {
	process_ = children.start(argv,
		static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE
			| G_SUBPROCESS_FLAGS_STDERR_PIPE), failure_);
	if (process_ == nullptr) {
		later(life_.token(), [this] { events_.ended(failure_, -1); });
		return;
	}
	out_ = std::make_unique<StreamReader>(g_subprocess_get_stdout_pipe(process_.get()),
		[this](std::span<const std::uint8_t> bytes) { received(bytes); },
		[this](std::string) { output_over(); });
	err_ = std::make_unique<StreamReader>(g_subprocess_get_stderr_pipe(process_.get()),
		[this](std::span<const std::uint8_t> bytes) {
			error_text_.append(reinterpret_cast<const char *>(bytes.data()), bytes.size());
			if (error_text_.size() > error_tail_bytes) {
				error_text_.erase(0, error_text_.size() - error_tail_bytes);
			}
		},
		[this](std::string) { part_over(); });
	const AsyncCallback exited = completion([this, token = life_.token()](GObject *, GAsyncResult *) {
		if (!token.expired()) {
			part_over();
		}
	});
	g_subprocess_wait_async(process_.get(), cancel_.get(), exited.function, exited.data);
	write_input();
}

LineCommand::~LineCommand() {
	g_cancellable_cancel(cancel_.get());
	if (process_ != nullptr) {
		g_subprocess_force_exit(process_.get());
	}
}

// A command that ends before it has read its input shows as its ending, so a failed write says
// nothing.
void LineCommand::write_input() {
	GOutputStream *stdin_pipe = g_subprocess_get_stdin_pipe(process_.get());
	const AsyncCallback written = completion([](GObject *source, GAsyncResult *result) {
		GError *raw = nullptr;
		g_output_stream_write_all_finish(G_OUTPUT_STREAM(source), result, nullptr, &raw);
		g_clear_error(&raw);
		g_output_stream_close(G_OUTPUT_STREAM(source), nullptr, nullptr);
	});
	g_output_stream_write_all_async(stdin_pipe, input_.data(), input_.size(), G_PRIORITY_DEFAULT,
		cancel_.get(), written.function, written.data);
}

void LineCommand::received(std::span<const std::uint8_t> bytes) {
	if (overlong_) {
		return;
	}
	const Lifetime::Token token = life_.token();
	// what is kept holds no newline, so the scan starts where it ended
	const std::size_t scanned = partial_.size();
	partial_.append(reinterpret_cast<const char *>(bytes.data()), bytes.size());
	std::size_t start = 0;
	for (std::size_t end = partial_.find('\n', scanned); end != std::string::npos; end = partial_.find('\n', start)) {
		if (end - start > max_line_bytes) {
			stop_overlong();
			return;
		}
		std::string text = partial_.substr(start, end - start);
		start = end + 1;
		events_.line(std::move(text));
		if (token.expired()) {
			return;
		}
	}
	partial_.erase(0, start);
	if (partial_.size() > max_line_bytes) {
		stop_overlong();
	}
}

// The command is ended and what it still prints is dropped; its end says why.
void LineCommand::stop_overlong() {
	overlong_ = true;
	std::string().swap(partial_);
	g_subprocess_force_exit(process_.get());
}

// What the command printed last, with no newline after it, is a line too.
void LineCommand::output_over() {
	if (!partial_.empty()) {
		const Lifetime::Token token = life_.token();
		events_.line(std::exchange(partial_, {}));
		if (token.expired()) {
			return;
		}
	}
	part_over();
}

void LineCommand::part_over() {
	if (--parts_left_ == 0) {
		later(life_.token(), [this] { end(); });
	}
}

void LineCommand::end() {
	const bool exited = g_subprocess_get_if_exited(process_.get());
	std::string error = overlong_ ? std::format("it printed a line longer than {} MiB", max_line_bytes >> 20)
		: last_line(error_text_);
	events_.ended(std::move(error), exited ? g_subprocess_get_exit_status(process_.get()) : -1);
}

} // namespace remote
