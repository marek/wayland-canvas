#pragma once

// logind's names on the system bus.
namespace logind_bus {

inline constexpr const char *login1 = "org.freedesktop.login1";
inline constexpr const char *manager_path = "/org/freedesktop/login1";
inline constexpr const char *manager_iface = "org.freedesktop.login1.Manager";

} // namespace logind_bus
