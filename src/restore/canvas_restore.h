#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "core/geometry.h"

class Server;

// The canvas's side of restore at login
// (docs/intents/workspace/restore-at-login.md): the desktops of the session a
// login brings back take the place of the start-up desktop, and each screen
// that has a saved view comes up on it. With nothing brought back it does
// nothing, and the canvas starts as at a first start.
class CanvasRestore {
public:
	explicit CanvasRestore(Server &server);
	CanvasRestore(const CanvasRestore &) = delete;
	CanvasRestore &operator=(const CanvasRestore &) = delete;

	// Replaces the desktops the start-up made with the saved ones, each as
	// numbered, framed, scaled and tiled as saved, and sets the saved views
	// aside for the screens that come up; the screens already up take theirs.
	// After SessionKeeper::start, before any client can map a window.
	void start();

	// The view saved for the screen `name`, once: later asks for it find
	// none, so a screen that is plugged out and in again starts as a new one.
	std::optional<Camera> take_view(std::string_view name);

private:
	Server &server_;
	std::map<std::string, Camera, std::less<>> views_;
};
