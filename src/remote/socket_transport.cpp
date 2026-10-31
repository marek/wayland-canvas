#include "remote/socket_transport.h"

namespace remote {

namespace {

constexpr unsigned connect_timeout_s = 10;

} // namespace

void connect_endpoint(const Endpoint &endpoint, GCancellable *cancel, const AsyncCallback &done) {
	const Handle<GSocketClient, g_object_unref> client(g_socket_client_new());
	g_socket_client_set_timeout(client.get(), connect_timeout_s);
	g_socket_client_set_enable_proxy(client.get(), FALSE);
	const Handle<GSocketConnectable, g_object_unref> target(
		G_SOCKET_CONNECTABLE(g_network_address_new(endpoint.host.c_str(),
			static_cast<guint16>(endpoint.port))));
	g_socket_client_connect_async(client.get(), target.get(), cancel, done.function, done.data);
}

SocketTransport::SocketTransport(const Endpoint &endpoint, TransportEvents &events)
	: events_(events), cancel_(g_cancellable_new()) {
	const AsyncCallback done = completion([this, token = life_.token()](GObject *source,
			GAsyncResult *result) {
		GError *raw = nullptr;
		GSocketConnection *connection = g_socket_client_connect_finish(G_SOCKET_CLIENT(source), result, &raw);
		const Handle<GError, g_error_free> error(raw);
		if (token.expired()) {
			if (connection != nullptr) {
				g_object_unref(connection);
			}
			return;
		}
		if (connection == nullptr) {
			over(error != nullptr ? error->message : "the connection failed");
			return;
		}
		connected(connection);
	});
	connect_endpoint(endpoint, cancel_.get(), done);
}

SocketTransport::~SocketTransport() {
	g_cancellable_cancel(cancel_.get());
	in_.reset();
	out_.reset();
	if (connection_ != nullptr) {
		g_io_stream_close(G_IO_STREAM(connection_.get()), nullptr, nullptr);
	}
}

void SocketTransport::write(std::span<const std::uint8_t> bytes) {
	if (out_ != nullptr) {
		out_->write(bytes);
	}
}

void SocketTransport::finish(std::function<void()> done) {
	if (out_ == nullptr || over_) {
		done();
		return;
	}
	finished_ = std::move(done);
	out_->drained([this] {
		GError *raw = nullptr;
		g_socket_shutdown(g_socket_connection_get_socket(connection_.get()), FALSE, TRUE, &raw);
		if (raw != nullptr) {
			g_error_free(raw);
			tell_finished();
		}
	});
}

void SocketTransport::connected(GSocketConnection *connection) {
	connection_.reset(connection);
	GIOStream *stream = G_IO_STREAM(connection);
	in_ = std::make_unique<StreamReader>(g_io_stream_get_input_stream(stream),
		[this](std::span<const std::uint8_t> bytes) { events_.received(bytes); },
		[this](std::string why) { over(std::move(why)); });
	out_ = std::make_unique<StreamWriter>(g_io_stream_get_output_stream(stream),
		[this](std::string why) { over(std::move(why)); });
}

void SocketTransport::over(std::string detail) {
	if (over_) {
		return;
	}
	over_ = true;
	events_.closed(std::move(detail));
	tell_finished();
}

void SocketTransport::tell_finished() {
	if (finished_ == nullptr) {
		return;
	}
	const std::function<void()> done = std::move(finished_);
	finished_ = nullptr;
	done();
}

} // namespace remote
