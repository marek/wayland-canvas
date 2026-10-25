#include "input/input_method.h"

#include <algorithm>
#include "core/server.h"
#include "platform/layer.h"
#include "platform/output.h"
#include "windows/view.h"

// A client's text input. It follows the keyboard focus: `wlr->focused_surface`
// once the surface has been entered, `pending` while the surface waits for an
// input method to turn up.
struct InputMethod::TextInput {
	TextInput(InputMethod &relay, wlr_text_input_v3 *wlr) : wlr(wlr), relay_(relay) {
		enable_.connect<&TextInput::handle_enable>(wlr->events.enable, this);
		commit_.connect<&TextInput::handle_commit>(wlr->events.commit, this);
		disable_.connect<&TextInput::handle_disable>(wlr->events.disable, this);
		destroy_.connect<&TextInput::handle_destroy>(wlr->events.destroy, this);
	}
	TextInput(const TextInput &) = delete;
	TextInput &operator=(const TextInput &) = delete;

	wlr_text_input_v3 *const wlr;
	wlr_surface *pending = nullptr;
	// The input method was told this one is enabled.
	bool active = false;

	void set_pending(wlr_surface *surface) {
		pending_destroy_.disconnect();
		pending = surface;
		if (surface != nullptr) {
			pending_destroy_.connect<&TextInput::handle_pending_destroy>(
				surface->events.destroy, this);
		}
	}

private:
	void handle_enable() { relay_.text_input_enabled(*this); }
	void handle_commit() { relay_.text_input_committed(*this); }
	void handle_disable() { relay_.text_input_disabled(*this); }
	void handle_destroy() { relay_.text_input_destroyed(*this); }
	void handle_pending_destroy() { set_pending(nullptr); }

	InputMethod &relay_;
	Listener enable_, commit_, disable_, destroy_, pending_destroy_;
};

// The input method's popup surface (the candidate list).
struct InputMethod::Popup {
	Popup(InputMethod &relay, wlr_input_popup_surface_v2 *wlr) : wlr(wlr), relay_(relay) {
		commit_.connect<&Popup::handle_commit>(wlr->surface->events.commit, this);
		map_.connect<&Popup::handle_map>(wlr->surface->events.map, this);
		unmap_.connect<&Popup::handle_unmap>(wlr->surface->events.unmap, this);
		destroy_.connect<&Popup::handle_destroy>(wlr->events.destroy, this);
	}
	Popup(const Popup &) = delete;
	Popup &operator=(const Popup &) = delete;

	wlr_input_popup_surface_v2 *const wlr;
	// The rectangle the input method was last told, in the popup's px.
	std::optional<wlr_box> told;

private:
	void handle_commit() { relay_.tell_popups(); }
	void handle_map() { relay_.popup_changed(); }
	void handle_unmap() {
		told.reset();
		relay_.popup_changed();
	}
	void handle_destroy() {
		relay_.server_.outputs.damage_all();
		destroy_owned(relay_.popups_, this);
	}

	InputMethod &relay_;
	Listener commit_, map_, unmap_, destroy_;
};

InputMethod::InputMethod(Server &server) : server_(server) {}

InputMethod::~InputMethod() = default;

void InputMethod::init() {
	text_inputs_ = wlr_text_input_manager_v3_create(server_.display);
	methods_ = wlr_input_method_manager_v2_create(server_.display);
	new_text_input_.connect<&InputMethod::handle_new_text_input>(
		text_inputs_->events.new_text_input, this);
	new_method_.connect<&InputMethod::handle_new_input_method>(
		methods_->events.new_input_method, this);
	focus_change_.connect<&InputMethod::handle_focus_change>(
		server_.seat->keyboard_state.events.focus_change, this);
}

void InputMethod::finish() {
	new_text_input_.disconnect();
	new_method_.disconnect();
	focus_change_.disconnect();
	commit_.disconnect();
	grab_keyboard_.disconnect();
	grab_destroy_.disconnect();
	destroy_.disconnect();
	new_popup_.disconnect();
	inputs_.clear();
	popups_.clear();
	method_ = nullptr;
}

bool InputMethod::is_method_keyboard(const wlr_keyboard *keyboard) const {
	if (method_ == nullptr) {
		return false;
	}
	wlr_virtual_keyboard_v1 *virtual_keyboard =
		wlr_input_device_get_virtual_keyboard(const_cast<wlr_input_device *>(&keyboard->base));
	return virtual_keyboard != nullptr
		&& wl_resource_get_client(virtual_keyboard->resource)
			== wl_resource_get_client(method_->resource);
}

bool InputMethod::take_key(wlr_keyboard *keyboard, const wlr_keyboard_key_event &event) {
	bool tracked = event.keycode < grabbed_.size();
	bool pressed = event.state == WL_KEYBOARD_KEY_STATE_PRESSED;
	wlr_input_method_keyboard_grab_v2 *grab = method_ != nullptr ? method_->keyboard_grab : nullptr;
	if (!pressed && tracked && grabbed_[event.keycode]) {
		// The press went to the grab: so does its release, or nowhere when
		// the grab is gone since.
		grabbed_[event.keycode] = false;
		if (grab != nullptr) {
			wlr_input_method_keyboard_grab_v2_send_key(grab, event.time_msec, event.keycode,
				event.state);
		}
		return true;
	}
	if (grab == nullptr || !pressed) {
		return false;
	}
	if (tracked) {
		grabbed_[event.keycode] = true;
	}
	wlr_input_method_keyboard_grab_v2_set_keyboard(grab, keyboard);
	wlr_input_method_keyboard_grab_v2_send_key(grab, event.time_msec, event.keycode,
		event.state);
	return true;
}

bool InputMethod::take_modifiers(wlr_keyboard *keyboard) {
	if (method_ == nullptr || method_->keyboard_grab == nullptr
			|| is_method_keyboard(keyboard)) {
		return false;
	}
	wlr_input_method_keyboard_grab_v2_set_keyboard(method_->keyboard_grab, keyboard);
	wlr_input_method_keyboard_grab_v2_send_modifiers(method_->keyboard_grab,
		&keyboard->modifiers);
	return true;
}

void InputMethod::handle_new_text_input(wlr_text_input_v3 *text_input) {
	inputs_.push_back(std::make_unique<TextInput>(*this, text_input));
	// A client may make its text input after its window has the keyboard.
	focus_text_input(*inputs_.back(), server_.seat->keyboard_state.focused_surface);
}

void InputMethod::handle_new_input_method(wlr_input_method_v2 *method) {
	if (method_ != nullptr) {
		wlr_input_method_v2_send_unavailable(method); // one per seat
		return;
	}
	method_ = method;
	commit_.connect<&InputMethod::handle_commit>(method->events.commit, this);
	grab_keyboard_.connect<&InputMethod::handle_grab_keyboard>(method->events.grab_keyboard, this);
	destroy_.connect<&InputMethod::handle_destroy>(method->events.destroy, this);
	new_popup_.connect<&InputMethod::handle_new_popup>(method->events.new_popup_surface, this);
	// The text inputs that were waiting for an input method enter their
	// surfaces now.
	for (const std::unique_ptr<TextInput> &input : inputs_) {
		if (input->pending != nullptr) {
			wlr_surface *surface = input->pending;
			input->set_pending(nullptr);
			wlr_text_input_v3_send_enter(input->wlr, surface);
		}
	}
}

void InputMethod::handle_focus_change(wlr_seat_keyboard_focus_change_event *event) {
	set_focus(event->new_surface);
}

void InputMethod::set_focus(wlr_surface *surface) {
	for (const std::unique_ptr<TextInput> &input : inputs_) {
		focus_text_input(*input, surface);
	}
	server_.outputs.damage_all();
}

void InputMethod::focus_text_input(TextInput &input, wlr_surface *surface) {
	if (input.pending != nullptr) {
		if (surface != input.pending) {
			input.set_pending(nullptr);
		}
	} else if (input.wlr->focused_surface != nullptr) {
		if (surface == input.wlr->focused_surface) {
			return;
		}
		wlr_text_input_v3_send_leave(input.wlr);
		deactivate(input);
	} else {
		deactivate(input); // its surface went: wlroots dropped the focus unannounced
	}
	if (surface == nullptr || wl_resource_get_client(input.wlr->resource)
			!= wl_resource_get_client(surface->resource)) {
		return;
	}
	if (method_ != nullptr) {
		wlr_text_input_v3_send_enter(input.wlr, surface);
	} else {
		input.set_pending(surface);
	}
}

void InputMethod::handle_commit() {
	TextInput *input = active_input();
	if (input == nullptr) {
		return;
	}
	const wlr_input_method_v2_state &state = method_->current;
	if (state.preedit.text != nullptr) {
		wlr_text_input_v3_send_preedit_string(input->wlr, state.preedit.text,
			state.preedit.cursor_begin, state.preedit.cursor_end);
	}
	if (state.commit_text != nullptr) {
		wlr_text_input_v3_send_commit_string(input->wlr, state.commit_text);
	}
	if (state.delete_.before_length != 0 || state.delete_.after_length != 0) {
		wlr_text_input_v3_send_delete_surrounding_text(input->wlr,
			state.delete_.before_length, state.delete_.after_length);
	}
	wlr_text_input_v3_send_done(input->wlr);
}

void InputMethod::handle_grab_keyboard(wlr_input_method_keyboard_grab_v2 *grab) {
	// The grab learns the keymap and the modifiers of the keyboard in use.
	wlr_keyboard *keyboard = wlr_seat_get_keyboard(server_.seat);
	if (keyboard != nullptr) {
		wlr_input_method_keyboard_grab_v2_set_keyboard(grab, keyboard);
	}
	grab_destroy_.connect<&InputMethod::handle_grab_destroy>(grab->events.destroy, this);
}

void InputMethod::handle_grab_destroy() {
	grab_destroy_.disconnect();
	wlr_input_method_keyboard_grab_v2 *grab = method_ != nullptr ? method_->keyboard_grab : nullptr;
	if (grab != nullptr && grab->keyboard != nullptr) {
		// The focused client learns the modifiers it missed.
		wlr_seat_set_keyboard(server_.seat, grab->keyboard);
		wlr_seat_keyboard_notify_modifiers(server_.seat, &grab->keyboard->modifiers);
	}
}

void InputMethod::handle_destroy() {
	commit_.disconnect();
	grab_keyboard_.disconnect();
	grab_destroy_.disconnect();
	destroy_.disconnect();
	new_popup_.disconnect();
	method_ = nullptr;
	// The keyboard focus is still there: keep its surface at hand for an
	// input method that comes back.
	for (const std::unique_ptr<TextInput> &input : inputs_) {
		input->active = false;
		wlr_surface *surface = input->wlr->focused_surface;
		if (surface != nullptr) {
			wlr_text_input_v3_send_leave(input->wlr);
			input->set_pending(surface);
		}
	}
	server_.outputs.damage_all();
}

void InputMethod::handle_new_popup(wlr_input_popup_surface_v2 *popup) {
	popups_.push_back(std::make_unique<Popup>(*this, popup));
	popup_changed();
}

InputMethod::TextInput *InputMethod::active_input() const {
	if (method_ == nullptr) {
		return nullptr;
	}
	auto it = std::ranges::find_if(inputs_,
		[](const std::unique_ptr<TextInput> &input) { return input->active; });
	return it == inputs_.end() ? nullptr : it->get();
}

void InputMethod::text_input_enabled(TextInput &input) {
	if (input.wlr->focused_surface == nullptr || method_ == nullptr) {
		return; // enabled without the focus, or with no input method to tell
	}
	input.active = true;
	wlr_input_method_v2_send_activate(method_);
	send_state(input);
}

void InputMethod::text_input_committed(TextInput &input) {
	if (input.wlr->focused_surface == nullptr || !input.wlr->current_enabled
			|| method_ == nullptr) {
		return;
	}
	if (!input.active) {
		// Enabled when it entered again, with the state it left with:
		// wlroots reports that as a commit, not as an enable.
		text_input_enabled(input);
		return;
	}
	send_state(input);
}

void InputMethod::text_input_disabled(TextInput &input) {
	if (input.wlr->focused_surface != nullptr) {
		deactivate(input);
	}
}

void InputMethod::text_input_destroyed(TextInput &input) {
	deactivate(input);
	destroy_owned(inputs_, &input);
}

void InputMethod::deactivate(TextInput &input) {
	if (!input.active) {
		return;
	}
	input.active = false;
	if (method_ == nullptr) {
		return;
	}
	wlr_input_method_v2_send_deactivate(method_);
	send_state(input);
}

void InputMethod::send_state(TextInput &input) {
	wlr_text_input_v3 *text_input = input.wlr;
	if ((text_input->active_features & WLR_TEXT_INPUT_V3_FEATURE_SURROUNDING_TEXT) != 0) {
		wlr_input_method_v2_send_surrounding_text(method_,
			text_input->current.surrounding.text, text_input->current.surrounding.cursor,
			text_input->current.surrounding.anchor);
	}
	wlr_input_method_v2_send_text_change_cause(method_, text_input->current.text_change_cause);
	if ((text_input->active_features & WLR_TEXT_INPUT_V3_FEATURE_CONTENT_TYPE) != 0) {
		wlr_input_method_v2_send_content_type(method_, text_input->current.content_type.hint,
			text_input->current.content_type.purpose);
	}
	wlr_input_method_v2_send_done(method_);
	// The done maps or unmaps the popups, and the text cursor may have moved.
	tell_popups();
	server_.outputs.damage_all();
}

std::optional<InputMethod::Spot> InputMethod::spot() const {
	TextInput *input = active_input();
	wlr_surface *surface = input != nullptr ? input->wlr->focused_surface : nullptr;
	if (surface == nullptr) {
		return std::nullopt;
	}
	const wlr_text_input_v3_state &state = input->wlr->current;
	Spot spot;
	spot.has_rectangle = (state.features & WLR_TEXT_INPUT_V3_FEATURE_CURSOR_RECTANGLE) != 0;
	// In the surface's own px; a client that did not say takes the whole surface.
	Rect local = spot.has_rectangle
		? Rect{double(state.cursor_rectangle.x), double(state.cursor_rectangle.y),
			double(state.cursor_rectangle.width), double(state.cursor_rectangle.height)}
		: Rect{0, 0, double(surface->current.width), double(surface->current.height)};
	// The focused surface may be a subsurface of the window's: its rectangle is
	// then relative to the subsurface, which sits inside the root.
	wlr_surface *root = surface;
	while (wlr_subsurface *sub = wlr_subsurface_try_from_wlr_surface(root)) {
		if (sub->parent == nullptr) {
			break;
		}
		local.x += sub->current.x;
		local.y += sub->current.y;
		root = sub->parent;
	}

	auto on_plane = [&](Point origin) -> std::optional<Spot> {
		spot.on_plane = true;
		spot.cursor = {origin.x + local.x, origin.y + local.y, local.w, local.h};
		spot.output = server_.outputs.showing(spot.cursor.cx(), spot.cursor.cy());
		if (spot.output == nullptr) {
			spot.output = server_.outputs.under_cursor();
		}
		if (spot.output == nullptr) {
			return std::nullopt;
		}
		spot.bounds = spot.output->viewport();
		return spot;
	};

	if (View *view = View::from_surface(root)) {
		if (!view->mapped || view->minimized) {
			return std::nullopt;
		}
		return on_plane(view->surface_origin());
	}
	wlr_layer_surface_v1 *layer_surface = wlr_layer_surface_v1_try_from_wlr_surface(root);
	auto *layer = layer_surface != nullptr ? static_cast<LayerSurface *>(layer_surface->data) : nullptr;
	if (layer == nullptr || !layer->mapped || layer->output == nullptr) {
		return std::nullopt;
	}
	if (layer->canvas_box.has_value()) {
		return on_plane({double(layer->canvas_box->x), double(layer->canvas_box->y)});
	}
	spot.output = layer->output;
	spot.cursor = {layer->geo.x + local.x, layer->geo.y + local.y, local.w, local.h};
	spot.bounds = {0, 0, double(spot.output->width), double(spot.output->height)};
	return spot;
}

void InputMethod::tell_popups() {
	std::optional<Spot> where = spot();
	if (!where.has_value() || !where->has_rectangle) {
		return;
	}
	for (const std::unique_ptr<Popup> &popup : popups_) {
		wlr_surface *surface = popup->wlr->surface;
		if (!surface->mapped) {
			continue;
		}
		Rect at = popup_beside(where->cursor, where->bounds, surface->current.width,
			surface->current.height);
		wlr_box box{int(where->cursor.x - at.x), int(where->cursor.y - at.y),
			int(where->cursor.w), int(where->cursor.h)};
		if (popup->told.has_value() && wlr_box_equal(&*popup->told, &box)) {
			continue;
		}
		popup->told = box;
		wlr_input_popup_surface_v2_send_text_input_rectangle(popup->wlr, &box);
	}
}

void InputMethod::popup_changed() {
	tell_popups();
	server_.outputs.damage_all();
}

void InputMethod::for_each_popup(const Output &output,
		std::function_ref<void(wlr_surface *, const Place &)> draw) const {
	std::optional<Spot> where = spot();
	if (!where.has_value() || (!where->on_plane && where->output != &output)) {
		return;
	}
	for (const std::unique_ptr<Popup> &popup : popups_) {
		wlr_surface *surface = popup->wlr->surface;
		if (!surface->mapped) {
			continue;
		}
		Rect at = popup_beside(where->cursor, where->bounds, surface->current.width,
			surface->current.height);
		if (where->on_plane && !at.intersects(output.viewport())) {
			continue;
		}
		draw(surface, Place{.on_plane = where->on_plane, .at = {at.x, at.y}});
	}
}
