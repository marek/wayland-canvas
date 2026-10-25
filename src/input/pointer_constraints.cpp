#include "input/pointer_constraints.h"

#include "core/server.h"
#include "input/input.h"
#include "platform/output.h"
#include "windows/view.h"

PointerConstraints::PointerConstraints(Server &server) : server_(server) {}

void PointerConstraints::init() {
	relative_ = wlr_relative_pointer_manager_v1_create(server_.display);
	constraints_ = wlr_pointer_constraints_v1_create(server_.display);
	new_constraint_.connect<&PointerConstraints::handle_new_constraint>(
		constraints_->events.new_constraint, this);
	pointer_focus_.connect<&PointerConstraints::handle_pointer_focus>(
		server_.seat->pointer_state.events.focus_change, this);
	keyboard_focus_.connect<&PointerConstraints::handle_keyboard_focus>(
		server_.seat->keyboard_state.events.focus_change, this);
}

void PointerConstraints::finish() {
	new_constraint_.disconnect();
	pointer_focus_.disconnect();
	keyboard_focus_.disconnect();
	set_region_.disconnect();
	constraint_destroy_.disconnect();
	active_ = nullptr;
}

std::optional<PointerConstraints::Under> PointerConstraints::under_cursor() {
	std::optional<PointerRouter::ContactHit> hit =
		server_.input.router.client_at(server_.cursor->x, server_.cursor->y);
	if (!hit.has_value()) {
		return std::nullopt;
	}
	return Under{.surface = hit->surface, .sx = hit->sx, .sy = hit->sy, .scale = hit->scale};
}

std::optional<Point> PointerConstraints::limit(const std::optional<Under> &under, Point target) {
	Point cursor{server_.cursor->x, server_.cursor->y};
	// A compositor grab (Super+drag, a title bar drag) moves the cursor as
	// ever; so does the cursor over something other than the constrained
	// surface, which the pointer focus is about to leave.
	if (active_ == nullptr || server_.input.grab.active() || !under.has_value()
			|| under->surface != active_->surface) {
		return target;
	}
	if (active_->type == WLR_POINTER_CONSTRAINT_V1_LOCKED) {
		return std::nullopt;
	}
	// The region is the surface's, in its px; the cursor moves in layout px,
	// `scale` of the surface's to one.
	Point wanted{under->sx + (target.x - cursor.x) * under->scale,
		under->sy + (target.y - cursor.y) * under->scale};
	std::optional<Point> inside = closest_in_rects(region_, wanted);
	if (!inside.has_value()) {
		return std::nullopt; // a region with no area holds the pointer where it is
	}
	Point to{cursor.x + (inside->x - under->sx) / under->scale,
		cursor.y + (inside->y - under->sy) / under->scale};
	if (to == cursor) {
		return std::nullopt;
	}
	return to;
}

std::optional<Point> PointerConstraints::relative(const wlr_pointer_motion_event &event) {
	Point cursor{server_.cursor->x, server_.cursor->y};
	Point target{cursor.x + event.delta_x, cursor.y + event.delta_y};
	if (server_.input.grab.active() || server_.seat->pointer_state.focused_surface == nullptr) {
		return target;
	}
	std::optional<Under> under = under_cursor();
	// Told in the surface's px, as wl_pointer.motion is.
	double scale = under.has_value() && under->surface == server_.seat->pointer_state.focused_surface
		? under->scale : 1.0;
	wlr_relative_pointer_manager_v1_send_relative_motion(relative_, server_.seat,
		static_cast<uint64_t>(event.time_msec) * 1000, event.delta_x * scale,
		event.delta_y * scale, event.unaccel_dx * scale, event.unaccel_dy * scale);
	return limit(under, target);
}

std::optional<Point> PointerConstraints::absolute(Point target) {
	if (active_ == nullptr) {
		return target;
	}
	return limit(under_cursor(), target);
}

void PointerConstraints::pull_in() {
	if (active_ == nullptr || active_->type != WLR_POINTER_CONSTRAINT_V1_CONFINED) {
		return;
	}
	Point cursor{server_.cursor->x, server_.cursor->y};
	std::optional<Under> under = under_cursor();
	if (!under.has_value() || under->surface != active_->surface) {
		return;
	}
	std::optional<Point> inside = closest_in_rects(region_, Point{under->sx, under->sy});
	if (!inside.has_value() || inside == Point{under->sx, under->sy}) {
		return;
	}
	wlr_cursor_warp_closest(server_.cursor, nullptr,
		cursor.x + (inside->x - under->sx) / under->scale,
		cursor.y + (inside->y - under->sy) / under->scale);
	// The pointer focus is worked out again with the next frame; the cursor
	// moves under a client that is mid-event.
	server_.pointer_focus_stale = true;
	server_.outputs.damage_all();
}

bool PointerConstraints::keyboard_on(const wlr_surface *surface) const {
	wlr_surface *focus = server_.seat->keyboard_state.focused_surface;
	if (focus == nullptr) {
		return false;
	}
	if (focus == surface) {
		return true;
	}
	View *view = View::from_surface(focus);
	return view != nullptr && view == View::from_surface(const_cast<wlr_surface *>(surface));
}

void PointerConstraints::update() {
	wlr_surface *focus = server_.seat->pointer_state.focused_surface;
	wlr_pointer_constraint_v1 *want = nullptr;
	if (focus != nullptr && keyboard_on(focus)) {
		want = wlr_pointer_constraints_v1_constraint_for_surface(constraints_, focus,
			server_.seat);
	}
	if (want == active_) {
		return;
	}
	deactivate();
	if (want != nullptr) {
		activate(*want);
	}
}

void PointerConstraints::activate(wlr_pointer_constraint_v1 &constraint) {
	active_ = &constraint;
	set_region_.connect<&PointerConstraints::handle_set_region>(constraint.events.set_region, this);
	constraint_destroy_.connect<&PointerConstraints::handle_constraint_destroy>(
		constraint.events.destroy, this);
	load_region();
	wlr_pointer_constraint_v1_send_activated(&constraint);
	pull_in();
}

void PointerConstraints::deactivate() {
	wlr_pointer_constraint_v1 *constraint = active_;
	if (constraint == nullptr) {
		return;
	}
	active_ = nullptr;
	set_region_.disconnect();
	constraint_destroy_.disconnect();
	apply_hint(*constraint);
	// A one-shot constraint is destroyed by this.
	wlr_pointer_constraint_v1_send_deactivated(constraint);
}

void PointerConstraints::apply_hint(const wlr_pointer_constraint_v1 &constraint) {
	const auto &hint = constraint.current.cursor_hint;
	if (constraint.type != WLR_POINTER_CONSTRAINT_V1_LOCKED || !hint.enabled) {
		return;
	}
	std::optional<Under> under = under_cursor();
	if (!under.has_value() || under->surface != constraint.surface) {
		return; // the surface is no longer under the cursor: its px lead nowhere
	}
	wlr_cursor_warp_closest(server_.cursor, nullptr,
		server_.cursor->x + (hint.x - under->sx) / under->scale,
		server_.cursor->y + (hint.y - under->sy) / under->scale);
	server_.pointer_focus_stale = true;
	server_.outputs.damage_all();
}

void PointerConstraints::load_region() {
	region_.clear();
	int count = 0;
	const pixman_box32_t *boxes = pixman_region32_rectangles(&active_->region, &count);
	for (int i = 0; i < count; i++) {
		region_.push_back(Rect{static_cast<double>(boxes[i].x1), static_cast<double>(boxes[i].y1),
			static_cast<double>(boxes[i].x2 - boxes[i].x1),
			static_cast<double>(boxes[i].y2 - boxes[i].y1)});
	}
}

void PointerConstraints::handle_new_constraint(wlr_pointer_constraint_v1 *) {
	update();
}

void PointerConstraints::handle_pointer_focus(wlr_seat_pointer_focus_change_event *) {
	update();
}

void PointerConstraints::handle_keyboard_focus(wlr_seat_keyboard_focus_change_event *) {
	update();
}

void PointerConstraints::handle_set_region() {
	load_region();
	pull_in();
}

// The client let go of the constraint, or its surface went: the pointer is
// free, with no deactivated event to send for a resource on its way out.
void PointerConstraints::handle_constraint_destroy() {
	wlr_pointer_constraint_v1 *constraint = active_;
	active_ = nullptr;
	set_region_.disconnect();
	constraint_destroy_.disconnect();
	if (constraint != nullptr) {
		apply_hint(*constraint);
	}
}
