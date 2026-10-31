#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>
#include "core/util.h"
#include "windows/view.h"

class LayerSurface;
class Output;
class Server;

// Which window holds the focus, which shell surface holds the keyboard, and
// the hit-testing and stacking that choose them
// (docs/intents/windows/window-management.md).
class Focus {
public:
	explicit Focus(Server &server) : server_(server) {}
	Focus(const Focus &) = delete;
	Focus &operator=(const Focus &) = delete;

	void init();
	void finish();

	View *focused_view() const { return view_; }
	// The keyboard-interactive layer surface that holds the keyboard: the
	// focused window has it when this is nullptr.
	LayerSurface *focused_layer() const { return layer_; }

	// What a canvas point lies on: the topmost window's surface there, or a
	// part of its title bar and border.
	std::optional<ViewHit> view_at(double cx, double cy, double zoom) const;
	// The window minimized most recently; nullptr when none is.
	View *last_minimized_view() const;

	// Activates and raises `view`; nullptr clears the focus.
	void focus_view(View *view);
	// The stacking order (Server::views, topmost first) has this one owner: a
	// window enters it on top when it maps, `raise` lifts one to the top
	// without focusing it, and `forget` takes one out. The order windows were
	// last focused in is kept apart from it, since a raise is not a use.
	void view_mapped(View &view);
	void raise(View &view);
	// The windows of `order`, topmost first, take the places in the stacking
	// order that they hold between them, in that order; the others stay where
	// they are, and a window of `order` that is not up is skipped.
	void arrange(std::span<View *const> order);
	// Keyboard focus follows a move onto `box`: the focused window keeps it
	// when it stands there, else the window used last whose frame centre is
	// there takes it (docs/intents/windows/window-management.md).
	void focus_in(wlr_box box);
	// Every mapped window that takes the focus, on any desktop, free area or
	// screen, most recently used first; the minimized ones follow the others,
	// in the same order. The window switcher walks it.
	std::vector<View *> cycle_order() const;
	// The keyboard goes to the nearest window in direction (dx, dy) on
	// `output`: one that takes the focus, is in sight there and is not
	// minimized, chosen by frame centres within the hop cone from the focused
	// window's (the screen's, when none stands there). It is raised; with none
	// that way nothing changes.
	void focus_toward(Output &output, int dx, int dy);
	// The focused window went away or hid, having been in sight on `screens`
	// (Output::bit): the window used most recently among those in sight there
	// takes the focus, else none does. With no `screens` the output under the
	// cursor stands in.
	void hand_over(uint32_t screens);
	// `view` was just minimized: it is numbered as the latest, and the focus
	// moves on when it held it.
	void view_minimized(View &view);
	// `output` is being unplugged: a focused window only it showed gives the
	// focus to the window used most recently on the screen under the cursor,
	// or to none.
	void output_gone(const Output &output);
	// `view` or `layer` is going: the focus or the keyboard holder is cleared if it is
	// that one, and a window leaves the stacking order and the used order.
	void forget(View &view);
	void forget(LayerSurface &layer);

	// Every move of the keyboard goes through here. A seat grab that holds the
	// keyboard in place (an xdg popup's) swallows the move, so the keyboard
	// goes to the last target when the grab ends.
	void focus_keyboard(wlr_surface *surface);
	// A popup's grab on the seat ends, its client told it is done, and the
	// keyboard goes to the last target. A drag-and-drop in progress holds the
	// seat too and is left to its drop.
	void end_popup_grab();
	// The compositor gives the keyboard to a surface of its own (the session
	// lock's, an exclusive layer surface): a popup's grab ends first, so the
	// keyboard moves to it instead of staying with the popup's client.
	void take_keyboard(wlr_surface *surface);
	// A shell surface that takes the keyboard, on map or by a click, gets it
	// and is recorded as the holder, so the keyboard goes back to the window
	// when the surface goes; an exclusive holder elsewhere keeps it.
	void offer_keyboard(LayerSurface &layer, wlr_surface *surface);
	// The keyboard back from an on-demand shell surface to the focused window.
	void return_keyboard();
	// An exclusive layer surface owns the keyboard while one is mapped; with
	// the holder gone, the keyboard goes back to the window.
	void refocus_layers();

private:
	// The window used most recently among those that take the focus and are
	// in sight on one of `screens`; none for no screens.
	View *last_used_on(uint32_t screens) const;

	void handle_keyboard_grab_end();
	void handle_target_destroy();

	Server &server_;
	View *view_ = nullptr;
	LayerSurface *layer_ = nullptr;
	uint64_t minimize_counter_ = 0;
	// Every mapped window, most recently focused first; one never focused
	// follows those that were.
	std::vector<View *> used_;
	wlr_surface *keyboard_target_ = nullptr; // what focus_keyboard last asked for
	Listener keyboard_grab_end_, target_destroy_;
};
