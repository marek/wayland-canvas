#pragma once

#include <gio/gio.h>

#include <memory>

#include "core/handle.h"
#include "remote/account.h"
#include "remote/stream_io.h"
#include "remote/transport.h"

namespace remote {

// Starts connecting to `endpoint` as every direct connection of the session is made: no proxy, and
// a connect that gives up after a while. `done` runs once, and g_socket_client_connect_finish on
// its source takes the result.
void connect_endpoint(const Endpoint &endpoint, GCancellable *cancel, const AsyncCallback &done);

// Screen Sharing straight to its port, for an account that connects directly: after Apple's login
// the keys and the picture cross the network unencrypted.
class SocketTransport : public Transport {
public:
	// Starts connecting to `endpoint`.
	SocketTransport(const Endpoint &endpoint, TransportEvents &events);
	~SocketTransport() override;
	void write(std::span<const std::uint8_t> bytes) override;
	// Once what was written is out, closes the sending side with a shutdown, and waits for the
	// machine to close its own: a close with unread picture in the socket would reset the
	// connection, which can take what was just sent with it.
	void finish(std::function<void()> done) override;

private:
	void connected(GSocketConnection *connection);
	void over(std::string detail);
	void tell_finished();

	TransportEvents &events_;
	Handle<GCancellable, g_object_unref> cancel_;
	Handle<GSocketConnection, g_object_unref> connection_;
	std::unique_ptr<StreamReader> in_;
	std::unique_ptr<StreamWriter> out_;
	std::function<void()> finished_;
	bool over_ = false;
	Lifetime life_;
};

} // namespace remote
