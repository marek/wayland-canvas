#include "remote/stream_io.h"

namespace remote {

namespace {

constexpr gsize read_size = 64 * 1024;

using ErrorPtr = Handle<GError, g_error_free>;
using BytesPtr = Handle<GBytes, g_bytes_unref>;

} // namespace

StreamReader::StreamReader(GInputStream *stream, Chunk chunk, Done done)
	: stream_(static_cast<GInputStream *>(g_object_ref(stream))), chunk_(std::move(chunk)),
	  done_(std::move(done)), cancel_(g_cancellable_new()) {
	next();
}

StreamReader::~StreamReader() {
	g_cancellable_cancel(cancel_.get());
}

void StreamReader::next() {
	const AsyncCallback read = completion([this, token = life_.token()](GObject *source,
			GAsyncResult *result) {
		GError *raw = nullptr;
		const BytesPtr bytes(g_input_stream_read_bytes_finish(G_INPUT_STREAM(source), result, &raw));
		const ErrorPtr error(raw);
		if (token.expired()) {
			return;
		}
		if (error != nullptr) {
			done_(error->message);
			return;
		}
		gsize size = 0;
		const void *data = g_bytes_get_data(bytes.get(), &size);
		if (size == 0) {
			done_({});
			return;
		}
		chunk_({static_cast<const std::uint8_t *>(data), size});
		if (!token.expired()) {
			next();
		}
	});
	g_input_stream_read_bytes_async(stream_.get(), read_size, G_PRIORITY_DEFAULT, cancel_.get(),
		read.function, read.data);
}

StreamWriter::StreamWriter(GOutputStream *stream, Failed failed)
	: stream_(static_cast<GOutputStream *>(g_object_ref(stream))), failed_(std::move(failed)),
	  cancel_(g_cancellable_new()) {}

StreamWriter::~StreamWriter() {
	g_cancellable_cancel(cancel_.get());
}

void StreamWriter::write(std::span<const std::uint8_t> bytes) {
	if (broken_ || bytes.empty()) {
		return;
	}
	queue_.emplace_back(reinterpret_cast<const char *>(bytes.data()), bytes.size());
	if (!busy_) {
		next();
	}
}

void StreamWriter::drained(std::function<void()> done) {
	if (broken_ || (!busy_ && queue_.empty())) {
		done();
		return;
	}
	drained_ = std::move(done);
}

void StreamWriter::tell_drained() {
	if (drained_ == nullptr) {
		return;
	}
	const std::function<void()> done = std::move(drained_);
	drained_ = nullptr;
	done();
}

void StreamWriter::next() {
	if (queue_.empty()) {
		busy_ = false;
		tell_drained();
		return;
	}
	busy_ = true;
	writing_ = std::move(queue_.front());
	queue_.pop_front();
	const AsyncCallback written = completion([this, token = life_.token()](GObject *source,
			GAsyncResult *result) {
		GError *raw = nullptr;
		gsize count = 0;
		g_output_stream_write_all_finish(G_OUTPUT_STREAM(source), result, &count, &raw);
		const ErrorPtr error(raw);
		if (token.expired()) {
			return;
		}
		if (error != nullptr) {
			broken_ = true;
			queue_.clear();
			failed_(error->message);
			tell_drained();
			return;
		}
		next();
	});
	g_output_stream_write_all_async(stream_.get(), writing_.data(), writing_.size(),
		G_PRIORITY_DEFAULT, cancel_.get(), written.function, written.data);
}

} // namespace remote
