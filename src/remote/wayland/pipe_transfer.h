#pragma once

#include <functional>
#include <optional>
#include <string>
#include <glib.h>

namespace remote::wl {

// How long a clipboard transfer may take, and how much text it may carry: a
// peer that never reads or never ends cannot hold the session.
inline constexpr unsigned pipe_transfer_timeout_ms = 3000;
inline constexpr std::size_t pipe_transfer_limit = 8 * 1024 * 1024;

// Writes `text` to the pipe `fd` on the default main loop and closes it. The
// transfer owns itself: it ends when the text is written, the reader goes, or
// the time is up.
void write_text(int fd, std::string text);

// Reads the pipe `fd` to its end on the default main loop and closes it.
class PipeReader {
public:
	// `done` gets the text, or nothing when the read failed, was too long or timed out.
	using Done = std::function<void(std::optional<std::string>)>;

	PipeReader(int fd, Done done);
	// A reader destroyed before it is done never calls `done`; `done` may destroy its reader.
	~PipeReader();
	PipeReader(const PipeReader &) = delete;
	PipeReader &operator=(const PipeReader &) = delete;

private:
	static gboolean readable(gint fd, GIOCondition condition, gpointer data);
	static gboolean timed_out(gpointer data);
	void finish(std::optional<std::string> text);

	int fd_;
	Done done_;
	std::string text_;
	guint fd_source_ = 0;
	guint timeout_source_ = 0;
};

} // namespace remote::wl
