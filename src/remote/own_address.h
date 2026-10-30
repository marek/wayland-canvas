#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Which addresses are this machine's, for the connect check that never takes this machine for
// the Mac (docs/intents/apps/remote-desktops.md, Error states). A Mac announces its loopback
// addresses over Bonjour, so its `.local` name can resolve to 127.0.0.1 and fe80::1 here.
namespace remote {

// The addresses of this machine's interfaces, as text.
std::vector<std::string> machine_addresses();

// Whether `address` (IPv4 or IPv6 text) is loopback, the loopback interface's link-local address
// fe80::1 (with or without a zone), or one of `machine`.
bool is_machine_address(std::string_view address, std::span<const std::string> machine);

// The sentence for a host whose every resolved address is this machine's, naming the host, and the
// address it resolved to unless it is that address; null when some address is not this machine's,
// or none resolved.
std::optional<std::string> machine_sentence(std::string_view host,
	std::span<const std::string> resolved, std::span<const std::string> machine);

} // namespace remote
