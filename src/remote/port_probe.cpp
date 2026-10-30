#include "remote/port_probe.h"

#include "remote/sentences.h"
#include "remote/socket_transport.h"

namespace remote {

PortProbe::PortProbe() : cancel_(g_cancellable_new()) {}

PortProbe::~PortProbe() {
	g_cancellable_cancel(cancel_.get());
}

void PortProbe::run(const Endpoint &endpoint, Done done) {
	const AsyncCallback finished = completion([token = life_.token(), done = std::move(done)](
			GObject *source, GAsyncResult *result) {
		GError *raw = nullptr;
		const Handle<GSocketConnection, g_object_unref> connection(
			g_socket_client_connect_finish(G_SOCKET_CLIENT(source), result, &raw));
		const Handle<GError, g_error_free> error(raw);
		if (token.expired()) {
			return;
		}
		if (connection == nullptr) {
			done(words_after_colon(error != nullptr ? error->message : "the connection failed"));
			return;
		}
		g_io_stream_close(G_IO_STREAM(connection.get()), nullptr, nullptr);
		done({});
	});
	connect_endpoint(endpoint, cancel_.get(), finished);
}

} // namespace remote
