#pragma once

#include <span>
#include <string_view>

namespace sandbox {

// The Wayland interfaces a client that connected through a security context
// (docs/intents/platform/protocols.md) never sees: the ones that read the
// screen, the clipboard or other windows, type for the user, or run the
// session. Named by interface, so a global created later is covered by the
// name alone.
std::span<const std::string_view> privileged_interfaces();
bool privileged(std::string_view interface);

// The interface of the X server's shell, which only the Xwayland client sees.
inline constexpr std::string_view xwayland_shell = "xwayland_shell_v1";

} // namespace sandbox
