#pragma once

#include <optional>
#include <vector>
#include "core/geometry.h"
#include "core/util.h"
#include "input/pointer_router.h"

class Server;

// pointer-constraints-v1 and relative-pointer-v1
// (docs/intents/input/keyboard-and-pointer.md). A client that asks has the
// pointer locked in place or confined to a region of its surface, and is told
// how far the pointer moved: a game, a virtual machine, a drawing program.
// A constraint is active exactly while its surface has the pointer focus and
// its window has the keyboard, and stands down the moment either moves on.
class PointerConstraints {
public:
	explicit PointerConstraints(Server &server);
	PointerConstraints(const PointerConstraints &) = delete;
	PointerConstraints &operator=(const PointerConstraints &) = delete;

	void init(); // the globals and the seat's focus
	void finish(); // before the seat goes

	// A pointer moved by `event`'s delta: the client with the pointer focus is
	// told, and the answer is where the cursor goes, nullopt when the pointer
	// holds still (locked, or pushed against the edge of its region).
	std::optional<Point> relative(const wlr_pointer_motion_event &event);
	// A pointer that reports positions wants the cursor at `target` (layout
	// px); the same answer.
	std::optional<Point> absolute(Point target);

	// The canvas moved under the pointer, or the constraint changed: a
	// confined cursor outside its region goes to the nearest point inside.
	void pull_in();

private:
	// Where a surface sits under the cursor, as the pointer focus sees it.
	struct Under {
		wlr_surface *surface = nullptr;
		double sx = 0, sy = 0; // the cursor in the surface's own px
		double scale = 1; // surface px per layout px
	};
	std::optional<Under> under_cursor();
	// The active constraint's answer for a cursor wanted at `target`;
	// nullopt for the cursor staying where it is.
	std::optional<Point> limit(const std::optional<Under> &under, Point target);
	// Whether the keyboard is on the window `surface` belongs to.
	bool keyboard_on(const wlr_surface *surface) const;

	// Activates the constraint the pointer focus calls for, deactivates the
	// one it no longer does.
	void update();
	void activate(wlr_pointer_constraint_v1 &constraint);
	void deactivate();
	// The cursor goes where a lock's client said it should be on release.
	void apply_hint(const wlr_pointer_constraint_v1 &constraint);
	void load_region();

	void handle_new_constraint(wlr_pointer_constraint_v1 *constraint);
	void handle_pointer_focus(wlr_seat_pointer_focus_change_event *event);
	void handle_keyboard_focus(wlr_seat_keyboard_focus_change_event *event);
	void handle_set_region();
	void handle_constraint_destroy();

	Server &server_;
	wlr_pointer_constraints_v1 *constraints_ = nullptr;
	wlr_relative_pointer_manager_v1 *relative_ = nullptr;
	wlr_pointer_constraint_v1 *active_ = nullptr;
	// The active constraint's region, in its surface's px.
	std::vector<Rect> region_;
	Listener new_constraint_, pointer_focus_, keyboard_focus_;
	Listener set_region_, constraint_destroy_;
};
