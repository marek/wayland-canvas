#include "remote/screen_link.h"

#include "remote/sentences.h"
#include "remote/socket_transport.h"
#include "remote/ssh_tunnel.h"

namespace remote {

namespace {

// Screen Sharing's port on the Mac itself, which the ssh tunnel reaches.
constexpr const char *screen_sharing = "localhost:5900";

} // namespace

std::unique_ptr<Transport> open_screen_sharing(Children &children, Connection connection,
		const SshTarget &target, const Endpoint &endpoint, TransportEvents &events) {
	if (connection == Connection::ssh) {
		return std::make_unique<SshTunnel>(children, tunnel_argv(target, screen_sharing), events);
	}
	return std::make_unique<SocketTransport>(endpoint, events);
}

std::string link_failure(Connection connection, std::string_view address, std::string_view detail) {
	if (detail.empty()) {
		return dropped_sentence(address, detail);
	}
	if (connection == Connection::ssh) {
		return ssh_failure(detail, address, 0);
	}
	return unreachable_sentence(address, words_after_colon(detail));
}

} // namespace remote
