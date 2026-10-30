#include "remote/wayland/pipe_transfer.h"
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <glib-unix.h>
#include <unistd.h>

namespace remote::wl {

namespace {

// write() to a pipe whose reader has gone raises SIGPIPE, which would end the
// process: it is blocked for the call and the signal it raised is taken back.
ssize_t write_quietly(int fd, const char *data, std::size_t size) {
	sigset_t pipe_only, before;
	sigemptyset(&pipe_only);
	sigaddset(&pipe_only, SIGPIPE);
	pthread_sigmask(SIG_BLOCK, &pipe_only, &before);
	ssize_t wrote = write(fd, data, size);
	int error = errno;
	if (wrote < 0 && error == EPIPE) {
		timespec none = {};
		sigtimedwait(&pipe_only, nullptr, &none);
	}
	pthread_sigmask(SIG_SETMASK, &before, nullptr);
	errno = error;
	return wrote;
}

class TextWriter {
public:
	TextWriter(int fd, std::string text) : fd_(fd), text_(std::move(text)) {
		fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
		fd_source_ = g_unix_fd_add(fd, G_IO_OUT, &TextWriter::writable, this);
		timeout_source_ = g_timeout_add(pipe_transfer_timeout_ms, &TextWriter::timed_out, this);
	}

private:
	static gboolean writable(gint, GIOCondition, gpointer data) {
		TextWriter *writer = static_cast<TextWriter *>(data);
		while (writer->written_ < writer->text_.size()) {
			ssize_t wrote = write_quietly(writer->fd_, writer->text_.data() + writer->written_,
				writer->text_.size() - writer->written_);
			if (wrote < 0 && errno == EINTR) {
				continue;
			}
			if (wrote < 0 && errno == EAGAIN) {
				return G_SOURCE_CONTINUE;
			}
			if (wrote <= 0) {
				break;
			}
			writer->written_ += static_cast<std::size_t>(wrote);
		}
		writer->fd_source_ = 0;
		writer->end();
		return G_SOURCE_REMOVE;
	}

	static gboolean timed_out(gpointer data) {
		TextWriter *writer = static_cast<TextWriter *>(data);
		writer->timeout_source_ = 0;
		g_source_remove(writer->fd_source_);
		writer->fd_source_ = 0;
		writer->end();
		return G_SOURCE_REMOVE;
	}

	// Closes the pipe, so the reader sees the end, and deletes the writer.
	void end() {
		if (timeout_source_ != 0) {
			g_source_remove(timeout_source_);
		}
		close(fd_);
		delete this;
	}

	int fd_;
	std::string text_;
	std::size_t written_ = 0;
	guint fd_source_ = 0;
	guint timeout_source_ = 0;
};

} // namespace

void write_text(int fd, std::string text) {
	new TextWriter(fd, std::move(text));
}

PipeReader::PipeReader(int fd, Done done) : fd_(fd), done_(std::move(done)) {
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	fd_source_ = g_unix_fd_add(fd, static_cast<GIOCondition>(G_IO_IN | G_IO_HUP | G_IO_ERR),
		&PipeReader::readable, this);
	timeout_source_ = g_timeout_add(pipe_transfer_timeout_ms, &PipeReader::timed_out, this);
}

PipeReader::~PipeReader() {
	if (fd_source_ != 0) {
		g_source_remove(fd_source_);
	}
	if (timeout_source_ != 0) {
		g_source_remove(timeout_source_);
	}
	if (fd_ >= 0) {
		close(fd_);
	}
}

gboolean PipeReader::readable(gint, GIOCondition, gpointer data) {
	PipeReader *reader = static_cast<PipeReader *>(data);
	char buffer[4096];
	for (;;) {
		ssize_t got = read(reader->fd_, buffer, sizeof buffer);
		if (got < 0 && errno == EINTR) {
			continue;
		}
		if (got < 0 && errno == EAGAIN) {
			return G_SOURCE_CONTINUE;
		}
		std::size_t more = got > 0 ? static_cast<std::size_t>(got) : 0;
		if (more > 0 && reader->text_.size() + more <= pipe_transfer_limit) {
			reader->text_.append(buffer, more);
			continue;
		}
		// The end of the text, a failure, or more than is taken.
		reader->fd_source_ = 0;
		if (got == 0) {
			reader->finish(std::move(reader->text_));
		} else {
			reader->finish(std::nullopt);
		}
		return G_SOURCE_REMOVE;
	}
}

gboolean PipeReader::timed_out(gpointer data) {
	PipeReader *reader = static_cast<PipeReader *>(data);
	reader->timeout_source_ = 0;
	g_source_remove(reader->fd_source_);
	reader->fd_source_ = 0;
	reader->finish(std::nullopt);
	return G_SOURCE_REMOVE;
}

// The reader's sources are gone when this is called, and it may be destroyed by `done`.
void PipeReader::finish(std::optional<std::string> text) {
	if (timeout_source_ != 0) {
		g_source_remove(timeout_source_);
		timeout_source_ = 0;
	}
	close(fd_);
	fd_ = -1;
	Done done = std::move(done_);
	done(std::move(text));
}

} // namespace remote::wl
