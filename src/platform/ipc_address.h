#pragma once

#include <optional>
#include <string>
#include <sys/un.h>

// Where the control socket (docs/intents/platform/ipc.md) is, for the compositor that binds it and
// for every client that reaches it: the compositor and the remote session program share one rule.

// Where the compositor `display` names keeps its files: the directory and the
// name in it. A socket name sits under `runtime_dir`; an absolute path, as
// $WAYLAND_DISPLAY allows, names its own directory.
struct DisplayPlace {
	std::string dir, name;
};
// Nullopt when either part is missing.
std::optional<DisplayPlace> display_place(const char *runtime_dir, const char *display);
// The control socket of the compositor `display` names:
// <dir>/wayland-canvas-<name>.sock. Empty when either part is missing.
std::string ipc_socket_path(const char *runtime_dir, const char *display);
// The control socket a client reaches: $WAYLAND_CANVAS_SOCKET, else the socket of the compositor
// $WAYLAND_DISPLAY names, which a process the compositor did not spawn knows only by. Empty when
// neither names one.
std::string control_socket_path();
// Fills `addr` with `path`. False when the path does not fit.
bool fill_socket_address(sockaddr_un &addr, const std::string &path);
