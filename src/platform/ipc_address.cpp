#include "platform/ipc_address.h"

#include <cstdlib>
#include <cstring>
#include <format>
#include <string_view>
#include <sys/socket.h>
#include <utility>

#include "core/config.h"

std::optional<DisplayPlace> display_place(const char *runtime_dir, const char *display) {
	if (display == nullptr || *display == '\0') {
		return std::nullopt;
	}
	std::string_view name = display;
	std::string dir = runtime_dir != nullptr ? runtime_dir : "";
	if (std::size_t slash = name.rfind('/'); slash != std::string_view::npos) {
		dir = std::string(name.substr(0, slash));
		name = name.substr(slash + 1);
	}
	if (dir.empty() || name.empty()) {
		return std::nullopt;
	}
	return DisplayPlace{std::move(dir), std::string(name)};
}

std::string ipc_socket_path(const char *runtime_dir, const char *display) {
	std::optional<DisplayPlace> place = display_place(runtime_dir, display);
	if (!place.has_value()) {
		return {};
	}
	return std::format("{}/{}-{}.sock", place->dir, config::ipc_socket_prefix, place->name);
}

std::string control_socket_path() {
	const char *exported = std::getenv("WAYLAND_CANVAS_SOCKET");
	if (exported != nullptr && *exported != '\0') {
		return exported;
	}
	return ipc_socket_path(std::getenv("XDG_RUNTIME_DIR"), std::getenv("WAYLAND_DISPLAY"));
}

bool fill_socket_address(sockaddr_un &addr, const std::string &path) {
	addr.sun_family = AF_UNIX;
	if (path.size() >= sizeof(addr.sun_path)) {
		return false;
	}
	std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
	return true;
}
