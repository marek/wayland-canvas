#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "core/handle.h"
#include "remote/children.h"
#include "remote/glib_async.h"
#include "remote/stream_io.h"

namespace remote {

// The longest line of a command's standard output that is read: a longer one ends the command.
inline constexpr std::size_t max_line_bytes = std::size_t{4} << 20;

class LineCommandEvents {
public:
	virtual ~LineCommandEvents() = default;
	// A line of the command's standard output, without its newline; empty lines too, and a last
	// one the command ended without a newline after. The handler may destroy the command.
	virtual void line(std::string text) = 0;
	// Once, from the main loop, when the command is gone and everything it printed has been
	// delivered: the last line of its standard error and its exit status (-1 when a signal ended
	// it, or it never started). A command that could not be started ends here too, and so does
	// one that printed a line over `max_line_bytes`: it is ended, and `error_text` says so. The
	// handler may destroy the command.
	virtual void ended(std::string error_text, int exit_status) = 0;
};

// A program that prints lines for as long as it runs, such as the Mac's window-list script over
// ssh: it starts at once, takes `input` on its standard input and closes it, and reports each
// line as it comes. Destroying it ends the program and silences its events.
class LineCommand {
public:
	LineCommand(Children &children, std::vector<std::string> argv, std::string input,
		LineCommandEvents &events);
	~LineCommand();
	LineCommand(const LineCommand &) = delete;
	LineCommand &operator=(const LineCommand &) = delete;

private:
	void write_input();
	void received(std::span<const std::uint8_t> bytes);
	void stop_overlong();
	void output_over();
	void part_over();
	void end();

	LineCommandEvents &events_;
	SubprocessPtr process_;
	std::unique_ptr<StreamReader> out_;
	std::unique_ptr<StreamReader> err_;
	Handle<GCancellable, g_object_unref> cancel_;
	// Written to the command's standard input, which is closed after it
	std::string input_;
	// The part of a line that has no newline yet
	std::string partial_;
	// A line passed `max_line_bytes`: the command was ended and what it prints is dropped
	bool overlong_ = false;
	std::string error_text_;
	std::string failure_;
	int parts_left_ = 3;
	Lifetime life_;
};

} // namespace remote
