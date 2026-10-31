#pragma once

#include <optional>
#include <string>

#include "remote/clipboard_sync.h"
#include "remote/glib_async.h"
#include "remote/mac_shell.h"
#include "remote/wayland/display.h"

namespace remote {

// The text on the clipboard here and on the Mac's, moved as ClipboardSync decides: the Mac's is
// written with `pbcopy` and read with `pbpaste` over the ssh connection, the one here through the
// Wayland selection. The Mac's own word that its clipboard changed is only the hint to read it.
class ClipboardBridge {
public:
	// `shared` is the account's clipboard option.
	ClipboardBridge(wl::Display &display, bool shared);
	ClipboardBridge(const ClipboardBridge &) = delete;
	ClipboardBridge &operator=(const ClipboardBridge &) = delete;

	// The commands the Mac's clipboard goes through, null until Remote Login answers or after it
	// ends. Nothing moves meanwhile.
	void set_shell(MacShell *shell);

	void keyboard_entered();
	void keyboard_left();
	// The Mac says its clipboard changed.
	void remote_changed();

private:
	void enter();
	void read_selection(unsigned entry);
	void decide(std::optional<ClipboardSync::Decision> decision);

	wl::Display &display_;
	ClipboardSync sync_;
	bool shared_;
	MacShell *shell_ = nullptr;
	bool keyboard_in_ = false;
	// Which entry's read of the selection an answer belongs to
	unsigned entries_ = 0;
	Timer read_timer_;
	Lifetime life_;
};

} // namespace remote
