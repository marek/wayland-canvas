#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include "core/geometry.h"
#include "core/util.h"

class Output;
class Server;

// text-input-v3 and input-method-v2 (docs/intents/platform/protocols.md): the
// relay between the text input of the client that has the keyboard and the
// seat's one input method (fcitx5, ibus). A text input's enable, disable and
// state become the input method's activate, deactivate and done; what the
// input method commits, pre-edits and deletes goes back to the text input. The
// input method's keyboard grab takes the keys a client would get, after the
// bindings; its popup is drawn beside the text cursor
// (docs/intents/input/keyboard-and-pointer.md).
class InputMethod {
public:
	explicit InputMethod(Server &server);
	~InputMethod();
	InputMethod(const InputMethod &) = delete;
	InputMethod &operator=(const InputMethod &) = delete;

	void init(); // the globals and the seat's keyboard focus
	void finish(); // before the seat goes

	// The input method hands the keys it did not use back through a virtual
	// keyboard of its own: those already passed the bindings and the grab, and
	// go to the focused client as they are.
	bool is_method_keyboard(const wlr_keyboard *keyboard) const;
	// A key the bindings passed on: taken by the input method's keyboard grab
	// while it holds the keyboard. False when the key is for the focused
	// client; a release follows its press, so the one that went to the grab
	// ends there even when the grab is gone.
	bool take_key(wlr_keyboard *keyboard, const wlr_keyboard_key_event &event);
	// The same for a keyboard's modifier state; the input method's own
	// keyboard never feeds the grab back to itself.
	bool take_modifiers(wlr_keyboard *keyboard);

	// Where a popup is drawn: on the plane in canvas px (at the zoom of the
	// output drawing it, as an xdg popup is) when the text cursor is a window's
	// or a plugin surface's; on the screen of its output in output-local px
	// when it is a shell surface's.
	struct Place {
		bool on_plane = false;
		Point at; // the popup surface's top-left corner
	};
	// Calls `draw` for each popup mapped now that `output` shows.
	void for_each_popup(const Output &output,
		std::function_ref<void(wlr_surface *surface, const Place &place)> draw) const;

private:
	struct TextInput;
	struct Popup;
	// Where the focused text input's cursor is: canvas px on the plane or
	// output-local px on a screen, and the area a popup is kept inside.
	struct Spot {
		bool on_plane = false;
		Output *output = nullptr;
		bool has_rectangle = false; // the client said where its cursor is
		Rect cursor;
		Rect bounds;
	};

	void handle_new_text_input(wlr_text_input_v3 *text_input);
	void handle_new_input_method(wlr_input_method_v2 *method);
	void handle_focus_change(wlr_seat_keyboard_focus_change_event *event);
	void handle_commit();
	void handle_grab_keyboard(wlr_input_method_keyboard_grab_v2 *grab);
	void handle_grab_destroy();
	void handle_destroy();
	void handle_new_popup(wlr_input_popup_surface_v2 *popup);

	// Enters `surface` into the text inputs of its client, leaves it from
	// the others.
	void set_focus(wlr_surface *surface);
	void focus_text_input(TextInput &input, wlr_surface *surface);
	void text_input_enabled(TextInput &input);
	void text_input_committed(TextInput &input);
	void text_input_disabled(TextInput &input);
	void text_input_destroyed(TextInput &input);
	void deactivate(TextInput &input);
	void send_state(TextInput &input);
	// The text input the input method is active for.
	TextInput *active_input() const;

	std::optional<Spot> spot() const;
	// Tells each popup where the text cursor is, in the popup's own px.
	void tell_popups();
	void popup_changed();

	Server &server_;
	wlr_text_input_manager_v3 *text_inputs_ = nullptr;
	wlr_input_method_manager_v2 *methods_ = nullptr;
	wlr_input_method_v2 *method_ = nullptr;
	// Keys whose press went to the grab, for their release to follow.
	std::array<bool, 256> grabbed_{};
	std::vector<std::unique_ptr<TextInput>> inputs_;
	std::vector<std::unique_ptr<Popup>> popups_;
	Listener new_text_input_, new_method_, focus_change_;
	Listener commit_, grab_keyboard_, grab_destroy_, destroy_, new_popup_;
};
