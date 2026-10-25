#include "input/shortcut_inhibit.h"

#include "core/server.h"

ShortcutInhibit::ShortcutInhibit(Server &server) : server_(server) {}

void ShortcutInhibit::init() {
	manager_ = wlr_keyboard_shortcuts_inhibit_v1_create(server_.display);
	new_inhibitor_.connect<&ShortcutInhibit::handle_new_inhibitor>(
		manager_->events.new_inhibitor, this);
	focus_change_.connect<&ShortcutInhibit::handle_focus_change>(
		server_.seat->keyboard_state.events.focus_change, this);
}

void ShortcutInhibit::finish() {
	new_inhibitor_.disconnect();
	focus_change_.disconnect();
}

bool ShortcutInhibit::active() const {
	if (manager_ == nullptr) {
		return false;
	}
	wlr_keyboard_shortcuts_inhibitor_v1 *inhibitor = nullptr;
	wl_list_for_each(inhibitor, &manager_->inhibitors, link) {
		if (inhibitor->active && inhibitor->seat == server_.seat) {
			return true;
		}
	}
	return false;
}

bool ShortcutInhibit::is_exit_chord(xkb_keysym_t sym, uint32_t mods) {
	return sym == XKB_KEY_Escape && mods == WLR_MODIFIER_LOGO;
}

bool ShortcutInhibit::release() {
	if (manager_ == nullptr) {
		return false;
	}
	bool released = false;
	wlr_keyboard_shortcuts_inhibitor_v1 *inhibitor = nullptr;
	wl_list_for_each(inhibitor, &manager_->inhibitors, link) {
		if (inhibitor->active && inhibitor->seat == server_.seat) {
			wlr_keyboard_shortcuts_inhibitor_v1_deactivate(inhibitor);
			released = true;
		}
	}
	return released;
}

void ShortcutInhibit::follow(wlr_keyboard_shortcuts_inhibitor_v1 &inhibitor,
		const wlr_surface *focus) {
	bool wanted = focus != nullptr && inhibitor.surface == focus;
	if (wanted && !inhibitor.active) {
		wlr_keyboard_shortcuts_inhibitor_v1_activate(&inhibitor);
	} else if (!wanted && inhibitor.active) {
		wlr_keyboard_shortcuts_inhibitor_v1_deactivate(&inhibitor);
	}
}

void ShortcutInhibit::handle_new_inhibitor(wlr_keyboard_shortcuts_inhibitor_v1 *inhibitor) {
	follow(*inhibitor, server_.seat->keyboard_state.focused_surface);
}

void ShortcutInhibit::handle_focus_change(wlr_seat_keyboard_focus_change_event *event) {
	wlr_keyboard_shortcuts_inhibitor_v1 *inhibitor = nullptr;
	wl_list_for_each(inhibitor, &manager_->inhibitors, link) {
		follow(*inhibitor, event->new_surface);
	}
}
