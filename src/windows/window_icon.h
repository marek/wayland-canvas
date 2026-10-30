#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "windows/icon_file.h"
#include "windows/toplevel_icon.h"

// The icon a window sets for itself (xdg-toplevel-icon-v1), as the compositor
// holds it: the icon in force, the PNG of its buffers for the shell, and the
// one the client has asked for and the next commit puts in force.
class WindowIcon {
public:
	// The client asked for `icon`; nullopt unsets it. Nothing changes until apply().
	void ask(std::optional<ToplevelIcon> icon);
	// The window committed: the icon asked for, if any, is in force. Its PNG is
	// written on a worker under a new serial, and the old file goes once the new
	// one is there; `written` is called on the loop then, or when it could not
	// be. True when the icon changed.
	bool apply(IconFolder &folder, wl_event_loop &loop, uint64_t window,
		std::function<void()> written);
	// The window unmapped: the icon and what was asked for are gone, as is the
	// file, and a write under way is cancelled. True when there was an icon.
	bool drop();

	// The icon in force; nullptr for none.
	const ToplevelIcon *get() const { return current_.has_value() ? &*current_ : nullptr; }
	// The PNG of its buffers; empty when it has none, it is not written yet or
	// it could not be.
	const std::string &file() const { return file_.path(); }

private:
	std::optional<ToplevelIcon> current_, asked_;
	bool asking_ = false; // asked_ is the client's answer, an unset one too
	IconFile file_;
	uint32_t serial_ = 0;
	std::unique_ptr<IconWrite> write_; // the PNG of current_, until it is written
};
