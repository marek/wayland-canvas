#include <atomic>
#include <string_view>
#include "core/box.h"
#include "platform/layer.h"
#include "platform/output.h"
#include "core/server.h"
#include "windows/placement.h"
#include "windows/view_x11.h"
#include "windows/view_xdg.h"

namespace {

// The mode a window ends in when `off` is switched off: normal when it is in
// that mode, else the one it is in.
WindowMode without(WindowMode current, WindowMode off) {
	return current == off ? WindowMode::normal : current;
}

bool is_initialized(const View &view) {
	return view.initialized();
}

// Only honour requests stemming from a real button press on the focused
// window; anything else is a client trying its luck.
bool grab_allowed(const Server &server, const View &view) {
	return server.focus.focused_view() == &view
		&& !server.input.grab.active()
		&& server.seat->pointer_state.button_count > 0;
}

} // namespace

bool is_remote_screen(std::string_view app_id) {
	constexpr std::string_view prefix = "wayland-canvas-remote.";
	return app_id.starts_with(prefix) && app_id.find('.', prefix.size()) == std::string_view::npos;
}

wlr_box View::content_box() const {
	wlr_box geo = shell_geometry();
	return wlr_box{x, y, geo.width, geo.height};
}

wlr_box View::frame_box() const {
	wlr_box content = content_box();
	int tb = deco.titlebar();
	int bw = deco.border();
	return wlr_box{
		content.x - bw,
		content.y - tb - bw,
		content.width + 2 * bw,
		content.height + tb + 2 * bw,
	};
}

Rect View::frame_rect() const {
	return rect_of_box(frame_box());
}

Point View::surface_origin() const {
	wlr_box geo = shell_geometry();
	if (wlr_box_empty(&geo)) {
		return Point{static_cast<double>(x), static_cast<double>(y)};
	}
	return Point{static_cast<double>(x - geo.x), static_cast<double>(y - geo.y)};
}

void View::damage() {
	Rect frame = frame_rect();
	for (const std::unique_ptr<Output> &output : server.outputs) {
		if ((output_mask & output->bit)
				|| frame.intersects(output->viewport())) {
			output->damage();
		}
	}
}

void View::visibility_changed() {
	damage();
	server.outputs.visibility_changed();
}

void View::update_outputs(uint32_t mask) {
	uint32_t old = output_mask;
	output_mask = mask;
	// The scale the view's clients render for: the largest scale of the
	// outputs it is on. A desktop's scale is the compositor's scaling of the
	// picture and never reaches them, so a zoom never re-renders or resizes
	// a window.
	double scale = 0;
	for (const std::unique_ptr<Output> &output : server.outputs) {
		if (mask & output->bit) {
			scale = Output::sharper_scale(scale, *output->wlr);
		}
	}
	// Like wlr_scene: a view scrolled off every output keeps its last
	// outputs, so panning away and back never makes clients re-render.
	if (mask != 0 && mask != old) {
		for_each_surface([&](wlr_surface *surface, int, int) {
			for (const std::unique_ptr<Output> &output : server.outputs) {
				if (mask & output->bit) {
					wlr_surface_send_enter(surface, output->wlr);
				} else {
					wlr_surface_send_leave(surface, output->wlr);
				}
			}
			Output::tell_scale(surface, scale);
		});
		told_scale = scale;
	} else if (mask != 0 && scale != told_scale) {
		// Same outputs, a new scale: one of them changed its scale.
		for_each_surface([&](wlr_surface *surface, int, int) {
			Output::tell_scale(surface, scale);
		});
		told_scale = scale;
	}
	for (const std::unique_ptr<Output> &output : server.outputs) {
		bool was = old & output->bit, is = mask & output->bit;
		if (is && !was) {
			foreign_.output_enter(*output);
		} else if (was && !is) {
			foreign_.output_leave(*output);
		}
	}
}

void View::output_gone(const Output &output) {
	output_mask &= ~output.bit;
}

void View::move(int new_x, int new_y) {
	if (x == new_x && y == new_y) {
		return;
	}
	damage();
	x = new_x;
	y = new_y;
	visibility_changed();
	server.changed(Change::windows);
}

void View::translate(int dx, int dy) {
	move(x + dx, y + dy);
	saved.x += dx;
	saved.y += dy;
}

void View::close() {
	send_close();
}

void View::activate() {
	if (!mapped) {
		return;
	}
	if (minimized) {
		set_minimized(false);
	}
	server.focus.focus_view(this);
	reveal();
}

void View::reveal() {
	Output *output = server.outputs.under_cursor();
	if (output == nullptr) {
		return;
	}
	wlr_box frame = frame_box();
	Point centre = box_centre(frame);
	if (!output->overview.active()) {
		Rect vp = output->viewport();
		if (frame.x >= vp.x && frame.y >= vp.y
				&& frame.x + frame.width <= vp.x + vp.w
				&& frame.y + frame.height <= vp.y + vp.h) {
			return;
		}
	}
	Desktop *desktop = server.canvas.desktop_of(*this);
	wlr_box box = desktop != nullptr ? desktop->frame()
		: centred_box(output->width, output->height, centre.x, centre.y);
	if (output->overview.active()) {
		output->overview.set_target(box, id_of(desktop), false);
		output->overview.exit();
		return;
	}
	output->camera.animate_to(
		camera_for_box(box, desktop != nullptr ? desktop->scale() : 1.0));
}

void View::focus_changed(bool focused) {
	tell_activated(focused);
	foreign_.publish();
	damage();
}

void View::set_minimized(bool want) {
	if (minimized == want) {
		return;
	}
	minimized = want;
	if (want) {
		server.focus.view_minimized(*this);
	}
	foreign_.publish();
	visibility_changed();
	server.changed(Change::windows);
	server.canvas.settle(*this);
}

void View::set_maximized(bool want) {
	set_mode(want ? WindowMode::maximized : without(mode, WindowMode::maximized));
}

void View::set_fullscreen(bool want) {
	set_mode(want ? WindowMode::fullscreen : without(mode, WindowMode::fullscreen));
}

void View::set_mode(WindowMode want) {
	if (mode == want) {
		return;
	}
	drop_resize(); // a pending resize anchor must not fight the new box
	if (mode == WindowMode::normal) {
		saved = content_box();
	}
	switch_mode(want);
	if (want == WindowMode::fullscreen) {
		// Over other windows, or always for the Mac's screen, it goes to a desktop of its
		// own and covers that (canvas/fullscreen_desktops.h).
		server.canvas.fullscreen_desktops.enter(*this, fullscreen_area(*this), Follow::screen,
			is_remote_screen(shell_app_id()));
		// Fullscreen windows sit above everything else.
		if (mapped) {
			server.focus.raise(*this);
		}
	}
	if (!fit_area() && is_initialized(*this)) {
		if (!wlr_box_empty(&saved)) {
			configure_size(saved.width, saved.height);
			x = saved.x;
			y = saved.y;
		} else {
			configure_size(0, 0);
		}
	}
	visibility_changed();
	if (want != WindowMode::normal || !is_initialized(*this)) {
		server.canvas.settle(*this);
	} else {
		// The restored size arrives with the client's next commit; settling on
		// the stale maximized or fullscreen geometry would lose its slice.
		settle_pending = true;
	}
}

bool View::fit_area(const Output *on) {
	std::optional<wlr_box> area = area_for(*this, mode, on);
	if (!area.has_value()) {
		return false;
	}
	int tb = deco.titlebar();
	x = area->x;
	y = area->y + tb;
	if (is_initialized(*this)) {
		configure_size(area->width, area->height - tb);
	}
	return true;
}

void View::switch_mode(WindowMode want) {
	WindowMode was = mode;
	mode = want;
	announce_mode(was, false);
	announce_mode(want, true);
	foreign_.publish();
}

void View::announce_mode(WindowMode of, bool on) {
	if (!is_initialized(*this)) {
		return;
	}
	if (of == WindowMode::maximized) {
		tell_maximized(on);
	} else if (of == WindowMode::fullscreen) {
		tell_fullscreen(on);
	}
}

void View::set_frame(wlr_box frame) {
	int tb = deco.titlebar();
	drop_resize();
	int bw = deco.border();
	wlr_box content{
		frame.x + bw,
		frame.y + tb + bw,
		frame.width - 2 * bw,
		frame.height - tb - 2 * bw,
	};
	if (content.width < 1) {
		content.width = 1;
	}
	if (content.height < 1) {
		content.height = 1;
	}
	switch_mode(WindowMode::normal);
	if (is_initialized(*this)) {
		tell_tiled(true);
		configure_size(content.width, content.height);
	}
	x = content.x;
	y = content.y;
	tiled = true;
	visibility_changed();
}

void View::set_tiled(bool want) {
	// Only the xdg state and the flag: joining and leaving boards is
	// Canvas::settle's business.
	if (tiled == want) {
		return;
	}
	tiled = want;
	if (is_initialized(*this)) {
		tell_tiled(want);
	}
}

View *View::from_surface(wlr_surface *surface) {
	if (surface == nullptr) {
		return nullptr;
	}
	if (XdgView *view = XdgView::from_surface(surface)) {
		return view;
	}
	return X11View::from_surface(surface);
}

const char *View::ext_toplevel_identifier() const {
	return foreign_.identifier();
}

View::View(Server &server)
	: server(server), deco(*this), foreign_(*this) {
	static std::atomic<uint64_t> next_session_id = 1;
	session_id = next_session_id++;
}

View::~View() = default;

void View::handle_map() {
	mapped = true;
	laid_out_kind_ = kind();
	server.focus.view_mapped(*this);
	deco.refresh_mode();
	if (placed_by_client(kind())) {
		// A menu or a tooltip belongs where its client put it, beside the
		// window it hangs from; it joins no board and takes no focus
		// unless it asks for one.
		visibility_changed();
		return;
	}
	place(*this);
	// A window opened on a tiled desktop joins its board; a restored one
	// takes the slice it held.
	if (!server.window_restore.seat(*this)) {
		server.canvas.settle(*this);
	}
	foreign_.open();
	if (restored.has_value()) {
		// The restore gives the focus when every window is back.
		server.window_restore.mapped(*this);
	} else if (opens_minimized) {
		set_minimized(true);
	} else if (mode == WindowMode::fullscreen) {
		// Asked for its state back by name (open_named) and it was fullscreen: it could not
		// join its own desktop before it mapped, since the request came at the first commit.
		// fit_area(), as set_mode() calls it, reads the away box enter() just made.
		server.canvas.fullscreen_desktops.enter(*this, fullscreen_area(*this), Follow::screen,
			is_remote_screen(shell_app_id()));
		fit_area();
		server.focus.focus_view(this);
	} else if (launched_for.has_value() && !shown_anywhere(*this)) {
		// Launched for a spot no output shows (the overview closed
		// or moved on before it appeared): it opens there without taking the
		// keyboard from the window in front of the user, and a hint says where.
		server.hint.set(opened_where(*this));
	} else {
		server.focus.focus_view(this);
	}
	opens_minimized = false;
	launched_for.reset();
	visibility_changed();
	server.changed(Change::windows);
}

void View::handle_unmap() {
	bool held_focus = server.focus.focused_view() == this;
	uint32_t shown_on = held_focus ? server.outputs.viewed_by(*this) : 0;
	server.view_gone(*this);
	mapped = false;
	foreign_.close();
	if (held_focus) {
		server.focus.hand_over(shown_on);
	}
	// Reset state the client renegotiates when it remaps. The board needs no
	// re-layout: an unmapped window holds no slice, so its own frees up.
	mode = WindowMode::normal;
	tiled = false;
	board_seat.reset();
	restored.reset();
	opens_minimized = false;
	settle_pending = false;
	saved = wlr_box{0, 0, 0, 0};
	icon.drop(); // an unmapped xdg toplevel loses its attributes, the icon among them
	drop_resize();
	deco.set_hover(DecoPart::none);
	deco.set_pressed(DecoPart::none);
	visibility_changed();
	server.changed(Change::windows);
}

// The client's first commit, whichever shell it speaks: the window learns
// where it will open and what state it asked to open in.
void View::handle_first_commit() {
	deco.handle_initial_commit();
	launched_for = server.launches.spot_for(client_pid());
	// The window of a restore at login that takes a saved place opens as
	// saved. The state its app's own name for it gave back goes first: the
	// toplevel's session is told it is being restored before the first
	// configure goes out.
	std::optional<restore::SavedWindow> named = server.xdg_sessions.first_commit(*this);
	restored = server.window_restore.claim(*this, named);
	if (restored.has_value()) {
		open_restored();
		return;
	}
	// Until it maps, the frame waits where the window will open: a request
	// to start maximized or fullscreen, sent before this commit or after
	// it (foot asks after), fills the area around that spot.
	place(*this);
	if (named.has_value()) {
		open_named(*named);
		return;
	}
	if (wants_fullscreen()) {
		set_fullscreen(true);
	} else if (wants_maximized()) {
		set_maximized(true);
	} else {
		configure_size(0, 0);
	}
}

void View::open_restored() {
	const wlr_box &box = restored->window.box;
	if (restored->window.mode == WindowMode::normal) {
		place(*this);
		configure_size(box.width, box.height);
		return;
	}
	// The area a maximized or fullscreen window fills is the one of the screen
	// or desktop its box stood in, found by the box's centre; the box is what
	// leaving the mode restores.
	x = box.x + box.width / 2;
	y = box.y + box.height / 2;
	set_mode(restored->window.mode);
	saved = box;
}

void View::open_named(const restore::SavedWindow &window) {
	const wlr_box &box = window.box;
	opens_minimized = window.minimized;
	if (window.mode == WindowMode::normal) {
		configure_size(box.width, box.height);
		return;
	}
	// Leaving the mode gives the size back, where the window opens.
	wlr_box restores_to{x, y, box.width, box.height};
	set_mode(window.mode);
	saved = restores_to;
}

void View::handle_kind_change() {
	ViewKind before = laid_out_kind_, now = kind();
	if (!mapped || now == before) {
		return;
	}
	laid_out_kind_ = now;
	damage();
	if (!tiles(now)) {
		server.canvas.leave_board(*this);
	}
	// A window that stops being a dialog stays where it is.
	if (opens_over_parent(now) && !opens_over_parent(before)) {
		place(*this);
	}
	server.canvas.settle(*this);
	server.changed(Change::windows);
	visibility_changed();
}

void View::handle_commit() {
	if (!mapped) {
		return;
	}
	if (settle_pending) {
		settle_pending = false;
		server.canvas.settle(*this);
	}
	damage();
}

void View::handle_destroy() {
	server.view_gone(*this);
	foreign_.close();
	server.changed(Change::windows);
	destroy_owned(server.toplevels, this);
}

void View::handle_request_move() {
	if (!grab_allowed(server, *this)) {
		return;
	}
	Output *output = server.outputs.under_cursor();
	if (output != nullptr) {
		server.input.grab.begin_move(*this, *output);
	}
}

void View::handle_request_resize(uint32_t edges) {
	if (!grab_allowed(server, *this)) {
		return;
	}
	Output *output = server.outputs.under_cursor();
	if (output != nullptr) {
		server.input.grab.begin_resize(*this, *output, edges);
	}
}

void View::handle_set_names() {
	foreign_.publish();
	server.changed(Change::windows);
	damage();
}

void View::handle_icon_commit() {
	// the PNG is written off the loop: the window list names it once it is there
	auto written = [this] { server.changed(Change::windows); };
	if (!icon.apply(server.icon_folder, *server.loop, session_id, written)) {
		return;
	}
	server.changed(Change::windows);
	server.switcher.window_changed(*this);
}
