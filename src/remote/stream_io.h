#pragma once

#include <gio/gio.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <span>
#include <string>

#include "core/handle.h"
#include "remote/glib_async.h"

namespace remote {

// Reads a stream chunk by chunk on the default main context until it ends. The callbacks may
// not destroy the reader.
class StreamReader {
public:
	using Chunk = std::function<void(std::span<const std::uint8_t>)>;
	// Called once, when the stream ended (empty) or reading it failed (why, as a sentence).
	using Done = std::function<void(std::string)>;

	StreamReader(GInputStream *stream, Chunk chunk, Done done);
	// Reading stops, and neither callback runs again.
	~StreamReader();
	StreamReader(const StreamReader &) = delete;
	StreamReader &operator=(const StreamReader &) = delete;

private:
	void next();

	Handle<GInputStream, g_object_unref> stream_;
	Chunk chunk_;
	Done done_;
	Handle<GCancellable, g_object_unref> cancel_;
	Lifetime life_;
};

// Writes to a stream in order, one write under way at a time, the rest queued. The callback may
// not destroy the writer.
class StreamWriter {
public:
	// Called once, with why, when a write failed; nothing is written after.
	using Failed = std::function<void(std::string)>;

	StreamWriter(GOutputStream *stream, Failed failed);
	// Writing stops, and the callback never runs again.
	~StreamWriter();
	StreamWriter(const StreamWriter &) = delete;
	StreamWriter &operator=(const StreamWriter &) = delete;

	void write(std::span<const std::uint8_t> bytes);
	// Runs `done` once, when nothing is queued or being written, or a write has failed and
	// nothing more will be: at once when that is so already. The callback may not destroy the writer.
	void drained(std::function<void()> done);

private:
	void next();
	void tell_drained();

	Handle<GOutputStream, g_object_unref> stream_;
	Failed failed_;
	std::function<void()> drained_;
	std::deque<std::string> queue_;
	// What the write under way is writing: it must stay where it is until it finishes
	std::string writing_;
	bool busy_ = false;
	bool broken_ = false;
	Handle<GCancellable, g_object_unref> cancel_;
	Lifetime life_;
};

} // namespace remote
