#include "windows/focus.h"

#include <algorithm>

#include "core/config.h"
#include "core/server.h"
#include "platform/layer.h"
#include "platform/output.h"
#include "windows/view_kind.h"

void Focus::init() {
	keyboard_grab_end_.connect<&Focus::handle_keyboard_grab_end>(
		server_.seat->events.keyboard_grab_end, this);
}

void Focus::finish() {
	keyboard_grab_end_.disconnect();
	target_destroy_.disconnect();
	keyboard_target_ = nullptr;
}

std::optional<ViewHit> Focus::view_at(double cx, double cy, double zoom) const {
	for (View *view : server_.views) {
		if (!view->mapped || view->minimized) {
			continue;
		}
		wlr_box geo = view->shell_geometry();
		// Canvas point -> toplevel surface-local coordinates.
		double lx = cx - (view->x - geo.x);
		double ly = cy - (view->y - geo.y);
		double sub_x = 0, sub_y = 0;
		wlr_surface *found = view->surface_at(lx, ly, &sub_x, &sub_y);
		if (found != nullptr) {
			return ViewHit{view, found, sub_x, sub_y, DecoPart::none, 0};
		}
		DecoHit hit = view->deco.hit(cx, cy, zoom);
		if (hit.part != DecoPart::none) {
			return ViewHit{view, nullptr, 0, 0, hit.part, hit.edges};
		}
	}
	return std::nullopt;
}

View *Focus::last_used_on(uint32_t screens) const {
	for (View *view : used_) {
		if (view->mapped && !view->minimized && takes_focus(view->kind())
				&& (server_.outputs.viewed_by(*view) & screens) != 0) {
			return view;
		}
	}
	return nullptr;
}

View *Focus::last_minimized_view() const {
	View *best = nullptr;
	for (View *view : server_.views) {
		if (!view->minimized) {
			continue;
		}
		if (best == nullptr || view->minimize_seq > best->minimize_seq) {
			best = view;
		}
	}
	return best;
}

std::vector<View *> Focus::cycle_order() const {
	std::vector<View *> order;
	for (View *view : used_) {
		if (view->mapped && takes_focus(view->kind())) {
			order.push_back(view);
		}
	}
	std::ranges::stable_partition(order, [](const View *view) { return !view->minimized; });
	return order;
}

void Focus::focus_toward(Output &output, int dx, int dy) {
	Rect viewport = output.viewport();
	Point from{viewport.cx(), viewport.cy()};
	std::vector<View *> views;
	std::vector<Rect> frames;
	std::optional<std::size_t> held;
	for (View *view : server_.views) {
		if (!view->mapped || view->minimized || !takes_focus(view->kind())) {
			continue;
		}
		Rect frame = view->frame_rect();
		if (!frame.intersects(viewport)) {
			continue;
		}
		if (view == view_) {
			held = views.size();
			from = {frame.cx(), frame.cy()};
		}
		views.push_back(view);
		frames.push_back(frame);
	}
	std::optional<std::size_t> best = nav_pick_direction(from.x, from.y, dx, dy, frames, held,
		config::hop_cone_deg);
	if (best.has_value()) {
		focus_view(views[*best]);
	}
}

void Focus::view_mapped(View &view) {
	server_.views.insert(server_.views.begin(), &view);
	used_.push_back(&view);
}

void Focus::raise(View &view) {
	std::erase(server_.views, &view);
	server_.views.insert(server_.views.begin(), &view);
}

void Focus::arrange(std::span<View *const> order) {
	std::vector<View *> up;
	std::vector<std::size_t> places;
	for (View *view : order) {
		if (std::ranges::find(server_.views, view) != server_.views.end()) {
			up.push_back(view);
		}
	}
	for (std::size_t i = 0; i < server_.views.size(); i++) {
		if (std::ranges::find(up, server_.views[i]) != up.end()) {
			places.push_back(i);
		}
	}
	for (std::size_t i = 0; i < up.size(); i++) {
		server_.views[places[i]] = up[i];
		up[i]->damage();
	}
}

void Focus::focus_view(View *view) {
	View *prev = view_;
	if (prev != view) {
		server_.changed(Change::windows);
		view_ = view;
		if (prev != nullptr) {
			prev->focus_changed(false);
		}
		if (view != nullptr) {
			raise(*view);
			std::erase(used_, view);
			used_.insert(used_.begin(), view);
			view->focus_changed(true);
		}
	}
	// The keyboard follows the focused window. An exclusive layer surface
	// (a lock screen) keeps it; an on-demand one (a panel) gives it up to a
	// window being focused, the one already focused behind it included.
	if (view != nullptr && layer_ != nullptr && !layer_->holds_keyboard_exclusively()) {
		layer_ = nullptr;
	}
	if (layer_ == nullptr) {
		focus_keyboard(view != nullptr ? view->surface() : nullptr);
	}
}

void Focus::focus_in(wlr_box box) {
	if (view_ != nullptr) {
		Rect frame = view_->frame_rect();
		if (wlr_box_contains_point(&box, frame.cx(), frame.cy())) {
			return;
		}
	}
	for (View *view : used_) {
		if (!view->mapped || view->minimized || !takes_focus(view->kind())) {
			continue;
		}
		Point centre = box_centre(view->frame_box());
		if (wlr_box_contains_point(&box, centre.x, centre.y)) {
			focus_view(view);
			return;
		}
	}
}

void Focus::hand_over(uint32_t screens) {
	if (screens == 0) {
		Output *under = server_.outputs.under_cursor();
		screens = under != nullptr ? under->bit : 0;
	}
	focus_view(last_used_on(screens));
}

void Focus::view_minimized(View &view) {
	view.minimize_seq = ++minimize_counter_;
	if (view_ == &view) {
		hand_over(server_.outputs.viewed_by(view));
	}
}

void Focus::output_gone(const Output &output) {
	if (view_ == nullptr) {
		return;
	}
	uint32_t shown_on = server_.outputs.viewed_by(*view_);
	if ((shown_on & output.bit) == 0 || (shown_on & ~output.bit) != 0) {
		return;
	}
	Output *left = server_.outputs.under_cursor(&output);
	focus_view(left != nullptr ? last_used_on(left->bit) : nullptr);
}

void Focus::forget(View &view) {
	if (view_ == &view) {
		view_ = nullptr;
	}
	std::erase(server_.views, &view);
	std::erase(used_, &view);
}

void Focus::forget(LayerSurface &layer) {
	if (layer_ == &layer) {
		layer_ = nullptr;
	}
}

void Focus::focus_keyboard(wlr_surface *surface) {
	keyboard_target_ = surface;
	if (surface == nullptr) {
		target_destroy_.disconnect();
		wlr_seat_keyboard_notify_clear_focus(server_.seat);
		return;
	}
	target_destroy_.connect<&Focus::handle_target_destroy>(surface->events.destroy, this);
	// With no keyboard yet the focus is still recorded: wlroots enters the
	// surface once its client binds the first keyboard that appears.
	wlr_keyboard *keyboard = wlr_seat_get_keyboard(server_.seat);
	if (keyboard == nullptr) {
		wlr_seat_keyboard_notify_enter(server_.seat, surface, nullptr, 0, nullptr);
		return;
	}
	wlr_seat_keyboard_notify_enter(server_.seat, surface,
		keyboard->keycodes, keyboard->num_keycodes, &keyboard->modifiers);
}

void Focus::handle_keyboard_grab_end() {
	focus_keyboard(keyboard_target_);
}

void Focus::end_popup_grab() {
	if (server_.seat->drag == nullptr) {
		wlr_seat_pointer_end_grab(server_.seat);
	}
}

void Focus::take_keyboard(wlr_surface *surface) {
	// The grab's end enters the recorded target: the surface, not the one
	// the keyboard is leaving.
	keyboard_target_ = surface;
	if (server_.seat->keyboard_state.focused_surface != surface) {
		end_popup_grab();
	}
	focus_keyboard(surface);
}

void Focus::handle_target_destroy() {
	keyboard_target_ = nullptr;
	target_destroy_.disconnect();
}

void Focus::offer_keyboard(LayerSurface &layer, wlr_surface *surface) {
	if (layer_ == nullptr || layer_ == &layer || !layer_->holds_keyboard_exclusively()) {
		layer_ = &layer;
		focus_keyboard(surface);
	}
}

void Focus::return_keyboard() {
	layer_ = nullptr;
	focus_keyboard(view_ != nullptr && view_->mapped ? view_->surface() : nullptr);
}

void Focus::refocus_layers() {
	if (LayerSurface *holder = exclusive_keyboard_holder(server_)) {
		layer_ = holder;
		take_keyboard(holder->wlr->surface);
		return;
	}
	if (layer_ == nullptr || layer_->mapped) {
		// A still-mapped on-demand surface keeps the keyboard it got on
		// map or by a click.
		return;
	}
	return_keyboard();
}
