#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "remote/account.h"
#include "remote/children.h"
#include "remote/ssh_command.h"
#include "remote/transport.h"

namespace remote {

// The way to a Mac's Screen Sharing, which a session and the check open alike: through the ssh
// master's tunnel, or straight to the port for an account that connects directly. It is open when
// it is returned; what goes wrong comes through `events`.
std::unique_ptr<Transport> open_screen_sharing(Children &children, Connection connection,
	const SshTarget &target, const Endpoint &endpoint, TransportEvents &events);

// The sentence for a way to Screen Sharing that never came up: through Remote Login it is what
// ssh printed, otherwise what the socket said; a way that ended with nothing to say dropped.
// `address` is the account's address as written, `detail` what the transport reported.
std::string link_failure(Connection connection, std::string_view address, std::string_view detail);

} // namespace remote
