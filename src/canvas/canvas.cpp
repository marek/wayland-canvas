#include "platform/output.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <span>
#include <vector>

#include "canvas/canvas.h"
#include "canvas/desktop.h"
#include "core/box.h"
#include "core/config.h"
#include "core/server.h"
#include "windows/placement.h"
#include "windows/view.h"

namespace {

// The board's slices as canvas boxes.
wlr_box slice_frame(const Rect &area, const Slice &slice) {
	return box_snapped(slice_box(area, slice, config::tile_gap));
}

// Reading order of where the views stand: rows top to bottom, left to right.
bool standing_before(const View *a, const View *b) {
	Rect ra = a->frame_rect(), rb = b->frame_rect();
	if (ra.cy() != rb.cy()) {
		return ra.cy() < rb.cy();
	}
	return ra.cx() < rb.cx();
}

// The frame a window rests in: its own, and for a maximized or fullscreen one
// the frame its restore box would have.
wlr_box resting_frame(const View &view) {
	if (view.mode == WindowMode::normal || wlr_box_empty(&view.saved)) {
		return view.frame_box();
	}
	int tb = view.deco.ssd ? config::titlebar_height : 0;
	int bw = view.deco.ssd ? config::border_width : 0;
	return wlr_box{view.saved.x - bw, view.saved.y - tb - bw,
		view.saved.width + 2 * bw, view.saved.height + tb + 2 * bw};
}

} // namespace

Canvas::Canvas(Server &server)
	: desktops(server), fullscreen_desktops(server), server_(server) {
}

std::vector<View *> Canvas::views_in(wlr_box box, Minimized minimized) const {
	std::vector<View *> out;
	for (View *view : server_.views) {
		if (!view->mapped || (view->minimized && minimized == Minimized::skip)) {
			continue;
		}
		Point centre = box_centre(view->frame_box());
		if (!wlr_box_contains_point(&box, centre.x, centre.y)) {
			continue;
		}
		out.push_back(view);
	}
	return out;
}

Desktop *Canvas::desktop_of(const View &view) {
	// A window a tiled desktop's grid holds is that desktop's wherever a zoom
	// has moved the frame's edges; any other is the desktop its centre is in.
	if (view.board_seat.has_value()) {
		if (Desktop *holder = desktops.find(view.board_seat->desktop)) {
			return holder;
		}
	}
	Point centre = box_centre(view.frame_box());
	return desktops.at(centre.x, centre.y);
}

std::vector<View *> Canvas::board_views(const Desktop &desktop) {
	std::vector<View *> out;
	for (View *view : server_.views) {
		// Minimized windows keep their slice remembered but hold none of the
		// board while they are away.
		if (view->seated_on(desktop.id()) && view->mapped && !view->minimized) {
			out.push_back(view);
		}
	}
	return out;
}

std::vector<Slice> Canvas::held_slices(const Desktop &desktop) {
	std::vector<View *> views = board_views(desktop);
	std::vector<Slice> out;
	out.reserve(views.size());
	for (View *view : views) {
		out.push_back(view->board_seat->slice);
	}
	return out;
}

Rect Canvas::tiling_area(const Desktop &desktop) {
	Point centre = desktop.centre();
	const Output *picked = server_.outputs.showing(centre.x, centre.y);
	if (picked == nullptr) {
		picked = server_.outputs.under_cursor();
	}
	if (picked == nullptr) {
		return desktop.rect();
	}
	return rect_of_box(picked->usable_canvas_box(desktop.frame(), desktop.scale()));
}

void Canvas::tile(wlr_box area, const Output &output) {
	std::vector<View *> in_area = views_in(area);
	std::erase_if(in_area, [](const View *view) { return !tiles(view->kind()); });
	if (in_area.empty()) {
		server_.hint.set("No windows to tile here");
		return;
	}
	Rect usable = rect_of_box(output.usable_canvas_box(area, 1.0)); // a free spot rests at 1
	std::sort(in_area.begin(), in_area.end(), standing_before);
	std::vector<Slice> occupied;
	for (View *view : in_area) {
		std::optional<SlicePlacement> placed = place_new(occupied);
		if (!placed.has_value()) {
			continue;
		}
		if (placed->halved != no_slice) {
			// The holder keeps the left/top half of what was halved.
			View *holder = in_area[placed->halved];
			Slice kept = halve_slice(occupied[placed->halved]).first;
			holder->set_frame(slice_frame(usable, kept));
			occupied[placed->halved] = kept;
		}
		occupied.push_back(placed->slice);
		view->set_frame(slice_frame(usable, placed->slice));
	}
	server_.hint.set(std::format("Tiled {} window{}",
		in_area.size(), in_area.size() == 1 ? "" : "s"));
}

void Canvas::toggle_tiling(DesktopId id) {
	Desktop *desktop = desktops.find(id);
	if (desktop == nullptr) {
		return;
	}
	bool on = !desktop->tiling();
	set_tiling(id, on);
	server_.hint.set(std::format("Tiling {} for Desktop {}", on ? "on" : "off",
		desktop->number()));
}

void Canvas::set_tiling(DesktopId id, bool on) {
	Desktop *desktop = desktops.find(id);
	if (desktop == nullptr || desktop->tiling() == on) {
		return;
	}
	desktops.set_tiling(id, on);
	if (on) {
		// Every window standing in the desktop joins the board, in reading
		// order of where it stands; maximized and fullscreen ones stay off it.
		std::vector<View *> standing;
		for (View *view : server_.views) {
			if (view->mapped && !view->minimized && view->mode == WindowMode::normal
					&& desktop->contains(
						view->frame_rect().cx(), view->frame_rect().cy())) {
				standing.push_back(view);
			}
		}
		std::sort(standing.begin(), standing.end(), standing_before);
		for (View *view : standing) {
			join(*desktop, *view);
		}
		return;
	}
	// Windows stay where the board left them, marked not tiled; the board
	// and every remembered slice, minimized windows' included, is dropped
	// with it.
	for (View *view : server_.views) {
		if (view->seated_on(id)) {
			leave_board(*view);
		}
	}
}

void Canvas::place_on_slice(View &view, const Desktop &desktop, Slice slice) {
	view.board_seat = BoardSeat{desktop.id(), slice};
	// A maximized or fullscreen view keeps its box: the slice is only its
	// reservation while the state lasts.
	if (view.mode != WindowMode::normal) {
		return;
	}
	view.set_frame(slice_frame(tiling_area(desktop), slice));
}

void Canvas::join(Desktop &desktop, View &view) {
	// Every way onto a board comes through here — a window opened, dropped,
	// combined in, tiling switched on — so the kind is asked here once.
	if (!tiles(view.kind())) {
		return;
	}
	std::vector<View *> views = board_views(desktop);
	std::vector<Slice> occupied = held_slices(desktop);
	std::optional<SlicePlacement> placed = place_new(occupied);
	if (!placed.has_value()) {
		return; // an empty board is all free; unreachable
	}
	if (placed->halved != no_slice) {
		View *holder = views[placed->halved];
		place_on_slice(*holder, desktop, halve_slice(holder->board_seat->slice).first);
	}
	place_on_slice(view, desktop, placed->slice);
}

void Canvas::seat(View &view, Desktop &desktop, Slice slice) {
	if (!tiles(view.kind())) {
		return;
	}
	std::vector<Slice> held = held_slices(desktop);
	bool free = std::ranges::none_of(held,
		[&slice](const Slice &other) { return other.intersects(slice); });
	if (free) {
		place_on_slice(view, desktop, slice);
	} else {
		join(desktop, view);
	}
}

void Canvas::step(View &view, int axis, int dir) {
	if (!view.board_seat.has_value()) {
		return;
	}
	Desktop *desktop = desktops.find(view.board_seat->desktop);
	if (desktop == nullptr || !desktop->tiling() || view.mode != WindowMode::normal
			|| view.minimized) {
		return;
	}
	Slice moved = step_slice(view.board_seat->slice, axis, dir);
	if (moved == view.board_seat->slice) {
		return; // already on that half; the near edge stays put
	}

	// The board after the move: the mover's new slice first, then every
	// window the growth does not cover.
	std::vector<View *> views{&view};
	std::vector<Slice> occupied{moved};
	std::vector<View *> covered;
	for (View *other : board_views(*desktop)) {
		if (other == &view) {
			continue;
		}
		if (other->board_seat->slice.intersects(moved)) {
			covered.push_back(other);
		} else {
			views.push_back(other);
			occupied.push_back(other->board_seat->slice);
		}
	}
	std::sort(covered.begin(), covered.end(), standing_before);

	// The covered windows take their new slices in reading order; a push that
	// would halve the moved slice back means nowhere is left, and the whole
	// step is not taken.
	std::vector<std::pair<View *, Slice>> pushes;
	for (View *other : covered) {
		std::optional<SlicePlacement> placed = place_new(occupied, 0);
		if (!placed.has_value() || placed->halved == 0) {
			return;
		}
		if (placed->halved != no_slice) {
			// The window whose slice was halved keeps the left/top half.
			View *holder = views[placed->halved];
			occupied[placed->halved] = halve_slice(occupied[placed->halved]).first;
			pushes.emplace_back(holder, occupied[placed->halved]);
		}
		pushes.emplace_back(other, placed->slice);
		views.push_back(other);
		occupied.push_back(placed->slice);
	}
	place_on_slice(view, *desktop, moved);
	for (const auto &[pushed, slice] : pushes) {
		place_on_slice(*pushed, *desktop, slice);
	}
}

void Canvas::drop(View &view) {
	Point centre = box_centre(view.frame_box());
	if (view.board_seat.has_value()) {
		// Dropped back on its own desktop: swap slices with the window
		// under the drop, or take the largest free slice under it.
		Desktop *home = desktops.find(view.board_seat->desktop);
		if (home != nullptr && home->tiling() && home->contains(centre.x, centre.y)) {
			Rect area = tiling_area(*home);
			Point at{(centre.x - area.x) / area.w, (centre.y - area.y) / area.h};
			for (View *other : board_views(*home)) {
				if (other != &view && other->board_seat->slice.contains(at.x, at.y)) {
					std::swap(view.board_seat->slice, other->board_seat->slice);
					place_on_slice(view, *home, view.board_seat->slice);
					place_on_slice(*other, *home, other->board_seat->slice);
					return;
				}
			}
			if (std::optional<Slice> under = largest_free_slice(
					held_slices(*home), at)) {
				place_on_slice(view, *home, *under);
				return;
			}
			// Nothing under: back to its slice.
			place_on_slice(view, *home, view.board_seat->slice);
			return;
		}
		// Dropped outside its desktop: it leaves the board.
		leave_board(view);
		return;
	}
	// Not on a board: join whichever tiled desktop the drop landed in, or
	// stay a floating window where it was dropped.
	if (Desktop *onto = desktops.at(centre.x, centre.y); onto != nullptr
			&& onto->tiling() && view.mode == WindowMode::normal) {
		join(*onto, view);
	} else {
		view.set_tiled(false);
	}
}

void Canvas::leave_board(View &view) {
	view.set_tiled(false);
	view.board_seat.reset();
}

void Canvas::settle(View &view) {
	if (view.board_seat.has_value()) {
		Desktop *home = desktops.find(view.board_seat->desktop);
		if (home == nullptr || !home->tiling()) {
			leave_board(view);
		} else if (view.minimized || view.mode != WindowMode::normal) {
			// The slice stays: remembered but free for takers while minimized,
			// reserved while maximized or fullscreen.
			view.set_tiled(false);
		} else {
			Point centre = box_centre(view.frame_box());
			if (!home->contains(centre.x, centre.y)) {
				// Carried off the desktop by a move: the board lets it go.
				leave_board(view);
				settle(view);
				return;
			}
			// Back from minimize or a state change: its own slice when free,
			// else placed like a new one.
			std::vector<Slice> occupied = held_slices(*home);
			occupied.erase(std::remove_if(occupied.begin(), occupied.end(),
				[&view](const Slice &s) { return s == view.board_seat->slice; }),
				occupied.end());
			if (largest_free_slice(occupied) == view.board_seat->slice) {
				place_on_slice(view, *home, view.board_seat->slice);
			} else {
				join(*home, view);
			}
		}
		return;
	}
	// A window without a board joins the tiled desktop it stands on, if any.
	if (view.mapped && !view.minimized) {
		Point centre = box_centre(view.frame_box());
		if (Desktop *onto = desktops.at(centre.x, centre.y); onto != nullptr
				&& onto->tiling() && view.mode == WindowMode::normal) {
			join(*onto, view);
			return;
		}
	}
	view.set_tiled(false);
}

bool Canvas::movable(const View &view) const {
	if (fullscreen_desktops.own_desktop(view) == nullptr) {
		return true;
	}
	server_.hint.set("Leave fullscreen to move the window");
	return false;
}

bool Canvas::move_window(View &view, int dx, int dy) {
	return carry(view, dx, dy, nullptr);
}

Desktop *Canvas::move_to_desktop(View &view, Desktop &target, const Output &seen_on) {
	Point from;
	if (Desktop *cur = desktop_of(view)) {
		from = cur->centre();
	} else {
		Rect seen = seen_on.viewport();
		from = Point{seen.cx(), seen.cy()};
	}
	Point to = target.centre();
	if (!carry(view, static_cast<int>(std::round(to.x - from.x)),
			static_cast<int>(std::round(to.y - from.y)), nullptr)) {
		return nullptr;
	}
	Desktop *own = fullscreen_desktops.own_desktop(view);
	return own != nullptr ? own : &target;
}

bool Canvas::move_to_screen(View &view, const Output &from, const Output &to) {
	Camera leaving = resting_view(from), landing = resting_view(to);
	Rect into = landing.viewport(to.width, to.height);
	Rect usable = rect_of_box(to.usable_canvas_box(box_of_viewport(into), landing.zoom));
	if (usable.w < 1 || usable.h < 1) {
		usable = into;
	}
	// Where the restore box stands, so a maximized window restores onto the
	// screen it moved to.
	Rect rest = rect_of_box(resting_frame(view));
	Point at = screen_landing(rest, leaving.viewport(from.width, from.height), into, usable);
	return carry(view, static_cast<int>(std::round(at.x - rest.x)),
		static_cast<int>(std::round(at.y - rest.y)), &to);
}

bool Canvas::carry(View &view, int dx, int dy, const Output *on) {
	if (!view.mapped || !movable(view)) {
		return false;
	}
	wlr_box was = view.frame_box();
	view.translate(dx, dy);
	if (view.board_seat.has_value()) {
		// Settle lets a normal window carried off its board go; a maximized
		// or fullscreen one would keep its slice reserved on the old desktop.
		Desktop *home = desktops.find(view.board_seat->desktop);
		Point centre = box_centre(view.frame_box());
		if (home == nullptr || !home->tiling() || !home->contains(centre.x, centre.y)) {
			leave_board(view);
		}
	}
	// A maximized or fullscreen window fills where it lands; fullscreen over
	// other windows there goes on to a desktop of its own, made beside the
	// right one because the window is at the screen it lands on by now.
	bool fitted = view.fit_area(on);
	// The window's dialogs stand over it still.
	wlr_box now = view.frame_box();
	for (View *other : server_.views) {
		if (other->shell_parent() == &view) {
			other->translate(now.x - was.x, now.y - was.y);
		}
	}
	if (view.mode == WindowMode::fullscreen) {
		fullscreen_desktops.enter(view, fullscreen_area(view, on));
		fitted = view.fit_area(on) || fitted;
	}
	if (fitted) {
		view.visibility_changed();
	}
	settle(view);
	return true;
}

void Canvas::remove_desktop(DesktopId id) {
	Desktop *desktop = desktops.find(id);
	if (desktop != nullptr && desktop->tiling()) {
		// Abandoning a tiled desktop leaves its windows where they are,
		// off its board.
		for (View *view : server_.views) {
			if (view->seated_on(id)) {
				leave_board(*view);
			}
		}
	}
	desktops.remove(id);
}

void Canvas::move_desktop(DesktopId id, int x, int y) {
	Desktop *desktop = desktops.find(id);
	if (desktop == nullptr) {
		return;
	}
	if (desktop->tiling()) {
		// The one case a frame carries its windows: a tiled desktop keeps
		// its board wherever the frame goes.
		int dx = x - desktop->frame().x;
		int dy = y - desktop->frame().y;
		for (View *view : server_.views) {
			if (view->mapped && !view->minimized && desktop_of(*view) == desktop) {
				view->move(view->x + dx, view->y + dy);
			}
		}
	}
	desktops.move(id, x, y);
	// A moved frame takes windows in with it: their desktop may change.
	server_.outputs.visibility_changed();
}

void Canvas::abandon(std::optional<DesktopId> desktop) {
	Desktop *found = desktops.find(desktop);
	if (found == nullptr) {
		server_.hint.set("Nothing to abandon here");
		return;
	}
	int number = found->number();
	// An overview aimed at it keeps its box, now a free spot.
	remove_desktop(found->id());
	server_.hint.set(
		std::format("Abandoned Desktop {} — its windows stay on the canvas", number));
}

void Canvas::combine(DesktopId into, DesktopId from, wlr_box from_area) {
	if (into == from) {
		return;
	}
	Desktop *into_desktop = desktops.find(into);
	Desktop *from_desktop = desktops.find(from);
	if (into_desktop == nullptr || from_desktop == nullptr) {
		return;
	}
	int dx = into_desktop->frame().x - from_area.x;
	int dy = into_desktop->frame().y - from_area.y;
	std::vector<View *> incoming = views_in(from_area, Minimized::take);
	// The board holds its windows past a zoom that moved the frame off them.
	for (View *view : server_.views) {
		if (view->mapped && view->seated_on(from)
				&& std::ranges::find(incoming, view) == incoming.end()) {
			incoming.push_back(view);
		}
	}
	for (View *view : incoming) {
		view->translate(dx, dy);
		// Whatever board they came from is gone with their desktop.
		view->board_seat.reset();
	}
	std::sort(incoming.begin(), incoming.end(), standing_before);
	int from_number = from_desktop->number(), into_number = into_desktop->number();
	bool from_tiled = from_desktop->tiling();
	remove_desktop(from);
	if (into_desktop->tiling()) {
		// The incoming windows join the board like new ones.
		for (View *view : incoming) {
			// A minimized window joins when it is restored.
			if (view->mode == WindowMode::normal && !view->minimized) {
				join(*into_desktop, *view);
			}
		}
	} else if (from_tiled) {
		// A tiled desktop combined into an untiled one leaves its windows
		// where the translation put them, marked not tiled.
		for (View *view : incoming) {
			view->set_tiled(false);
		}
	}
	server_.hint.set(std::format("Combined Desktop {} into Desktop {}",
		from_number, into_number));
}

void Canvas::combine_nearest(std::optional<DesktopId> into) {
	Desktop *into_desktop = desktops.find(into);
	if (into_desktop == nullptr) {
		server_.hint.set("Nothing to combine here");
		return;
	}
	Desktop *from = desktops.nearest(into_desktop->id());
	if (from == nullptr) {
		server_.hint.set("No other desktop to combine");
		return;
	}
	combine(into_desktop->id(), from->id(), from->frame());
}

wlr_box Canvas::spot_at(double cx, double cy, const Output &output) {
	if (Desktop *desktop = desktops.at(cx, cy)) {
		return desktop->frame();
	}
	return centred_box(output.width, output.height, cx, cy);
}

void Canvas::settle_scale(DesktopId id, double scale) {
	Desktop *desktop = desktops.find(id);
	if (desktop == nullptr) {
		return;
	}
	desktops.set_scale(id, scale);
	for (const std::unique_ptr<Output> &output : server_.outputs) {
		if (output->overview.active() && output->overview.target().desktop == id) {
			output->overview.set_target(desktop->frame(), id, false);
		}
	}
	server_.hint.set(std::format("Desktop {} · {} %", desktop->number(),
		static_cast<int>(std::round(scale * 100))));
}

void Canvas::step_scale(Output &output, int steps) {
	// The desktop the camera is coming to rest on, not the one it passes: a
	// held key steps faster than the camera eases, and a desktop that has
	// shrunk under the view is still the one being scaled.
	Camera ahead = output.camera.destination();
	Desktop *desktop = desktops.best_overlap(ahead.viewport(output.width, output.height));
	if (desktop == nullptr) {
		output.pin_desktop();
		desktop = output.desktop_showing();
	}
	if (desktop == nullptr) {
		return;
	}
	settle_scale(desktop->id(), stepped_scale(desktop->scale(), steps));
	output.goto_desktop(*desktop);
}
