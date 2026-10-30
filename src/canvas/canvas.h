#pragma once

#include <optional>
#include <vector>

#include "canvas/desktop.h"
#include "canvas/fullscreen_desktops.h"
#include "core/util.h"

class Output;
class Server;
class View;

// The infinite canvas: its desktops and the arrangements that act on its regions.
class Canvas {
public:
	explicit Canvas(Server &server);

	// Whether views_in takes the minimized ones: they hold a place on the
	// canvas they come back to.
	enum class Minimized { skip, take };
	// Mapped views whose centre lies in `box`, topmost first; the minimized
	// ones only when taken.
	std::vector<View *> views_in(wlr_box box, Minimized minimized = Minimized::skip) const;
	// The desktop whose board holds the view, else the one its centre lies in.
	Desktop *desktop_of(const View &view);
	// The views in `area` whose kind tiles, as slices on a one-shot board,
	// once: a free spot has no tiling switch. They keep no board membership.
	void tile(wlr_box area, const Output &output);
	// Flips a desktop's tiling switch (set_tiling), a hint naming the result.
	void toggle_tiling(DesktopId id);
	// Sets a desktop's tiling switch: on lays its standing windows onto the
	// board by the new-window rule; off leaves them where the board left
	// them, marked not tiled. A switch already so changes nothing.
	void set_tiling(DesktopId id, bool on);
	// Super+Left/Right/Up/Down: steps the focused view's slice and pushes the
	// windows it covers. `axis` is 0 for x, 1 for y; `dir` -1 toward the
	// first (left, up) half, +1 toward the second. A step that leaves a
	// covered window nowhere to go is not taken.
	void step(View &view, int axis, int dir);
	// A view's board membership may have changed (opened, closed, a state
	// toggled, a move ended): it returns to its slice when it is still free,
	// joins the board where it stands, or leaves the board behind.
	void settle(View &view);
	// A restored window takes the slice it held on a tiled desktop's board
	// when no window there holds one overlapping it, else the place a new
	// window gets; a view whose kind does not tile stays off the board.
	void seat(View &view, Desktop &desktop, Slice slice);
	// Drops the view from its board: marked not tiled, slice and membership
	// dropped with it.
	void leave_board(View &view);
	// A tiled view's drag ended: inside its desktop it swaps slices with the
	// window under the drop or takes the largest free slice under it; outside
	// the desktop it leaves the board.
	void drop(View &view);
	// Takes a desktop away; its windows stay where they stand. A tiled
	// desktop's are marked not tiled and drop their slices.
	void remove_desktop(DesktopId id);
	// Moves a desktop's frame. A tiled desktop carries its windows with it; the
	// windows of any other stay on the canvas and may belong to another
	// desktop after.
	void move_desktop(DesktopId id, int x, int y);
	// Abandons the desktop (remove_desktop), or says there is none; a hint
	// names it.
	void abandon(std::optional<DesktopId> desktop);
	// The views in `from_area` move into `into`, keeping their offsets; `from` is removed.
	void combine(DesktopId into, DesktopId from, wlr_box from_area);
	// Carries a window by (dx, dy) to stand on another desktop or screen,
	// the box it restores to with it. A maximized window is fitted to the
	// maximize area where it lands; a fullscreen one covers where it lands,
	// on a desktop of its own when that is over other windows (the rules of
	// windows/window-management.md). It leaves the board it stood on and
	// joins the one it lands on, as settle does. False, and nothing moved,
	// for a window that is not movable.
	bool move_window(View &view, int dx, int dy);
	// Whether the window can be carried: not one fullscreen on a desktop of
	// its own, which is its place until it leaves fullscreen; a hint says so.
	bool movable(const View &view) const;
	// move_window to `target`, the window keeping its offset from the centre
	// of the desktop it stands on, from the centre of `seen_on`'s view when
	// it stands on none. The cameras stay. Returns the desktop the view
	// follows to: `target`, or the desktop of its own a fullscreen window
	// over other windows there was given; nullptr when the window did not move.
	Desktop *move_to_desktop(View &view, Desktop &target, const Output &seen_on);
	// move_window to the screen `to`: the window lands at the same place
	// relative to the view `to` rests at as it has in the view `from` rests
	// at, inside what `to`'s bars leave; a maximized or fullscreen window is
	// fitted to `to`'s area. The cameras stay, but for a screen that follows
	// a fullscreen window to the desktop of its own.
	bool move_to_screen(View &view, const Output &from, const Output &to);
	// Combines the desktop nearest `into` into it (combine), or says why
	// nothing is combined.
	void combine_nearest(std::optional<DesktopId> into);
	// Settles a desktop's scale: the frame resizes around its centre, an
	// overview targeting it follows the frame, and a hint names the scale.
	// Nothing else follows: no window is resized or re-flowed, and no
	// client is told.
	void settle_scale(DesktopId id, double scale);
	// Moves the scale of the desktop the normal view of `output` shows
	// (or is easing to) by `steps` zoom-key steps, clamped, settled like
	// a pinch and the camera easing to it. A free view is pinned as a
	// desktop first, as a Super pinch does.
	void step_scale(Output &output, int steps);
	// The desktop frame at the point, or an output-sized box centred on it.
	wlr_box spot_at(double cx, double cy, const Output &output);

	// The frames: asked freely, and created, raised and scaled in place. A
	// change that reaches a window is one of the verbs above.
	Desktops desktops;
	FullscreenDesktops fullscreen_desktops;

private:
	// move_window's work: `on` is the screen the window lands on, null for a
	// landing known by its place on the canvas.
	bool carry(View &view, int dx, int dy, const Output *on);
	// The views the desktop's board holds: mapped, unminimized, and held by
	// membership through zooms and states. Maximize and fullscreen keep their
	// slice reserved while they last.
	std::vector<View *> board_views(const Desktop &desktop);
	// The slices those views hold, aligned with board_views().
	std::vector<Slice> held_slices(const Desktop &desktop);
	// The desktop's frame inset by the bars of the output that shows it,
	// at the desktop's scale.
	Rect tiling_area(const Desktop &desktop);
	// Puts the view on its slice's box, told it is tiled. Maximized and
	// fullscreen views only get the slice.
	void place_on_slice(View &view, const Desktop &desktop, Slice slice);
	// A new window on the desktop's board: the largest free slice, or half of
	// the largest slice when none is free. The view joins the board, unless
	// its kind does not tile (windows/view_kind.h).
	void join(Desktop &desktop, View &view);

	Server &server_;
};
