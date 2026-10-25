#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>
#include "canvas/camera.h"
#include "canvas/desktop.h"
#include "core/geometry.h"
#include "platform/layer.h"
#include "canvas/overview.h"
#include "platform/output_power_rules.h"
#include "core/util.h"

class Server;

// A monitor: its own camera onto the canvas, its overview and its layer surfaces.
class Output {
public:
	Output(Server &server, wlr_output *wlr, uint32_t bit);
	~Output();
	Output(const Output &) = delete;
	Output &operator=(const Output &) = delete;

	void damage();
	// What this output shows, or where it looks, changed: repaints it and
	// has every window's outputs worked out again before the next frame.
	void visibility_changed();
	Rect viewport() const;
	Point local_to_canvas(double ox, double oy) const;
	Point canvas_to_local(double cx, double cy) const;
	// `area` on the canvas, shown at `zoom`, less what this output's bars
	// (exclusive zones) cover of it.
	wlr_box usable_canvas_box(wlr_box area, double zoom) const;
	bool tick(double now); // advances camera motion and the frame fade; true while still moving
	bool is_panning() const;
	bool interactive() const; // false while the compositor owns the pointer (overview, animation)
	Desktop *desktop_showing() const;
	double resting_zoom() const; // the zoom the camera rests at: the filling desktop's scale, else 1
	void goto_desktop(const Desktop &desktop); // eases onto it at its scale
	// Holds this output off, or lets go, for one reason. The output is on
	// while no reason holds it off; it is the only place that commits the
	// output's power, so a protocol that configures outputs drives this too.
	// False, logged, when the backend refuses the change: the reasons then
	// stay as they were.
	bool set_off(output_power::Reason reason, bool off);
	bool held_off_by(output_power::Reason reason) const {
		return (off_ & output_power::bit(reason)) != 0;
	}
	bool off() const { return off_ != 0; }
	// The closed lid or a configuration took the output out of the layout: it
	// shows no canvas.
	bool parked() const { return output_power::leaves_layout(off_); }
	// One head of a wlr-output-management configuration: power through the
	// configuration's reason, then mode, scale, transform and adaptive sync in
	// one commit, then the position. False, logged, when the backend refuses.
	// An output kept dark by the lid or a client keeps its mode, scale and
	// transform (a client asks again once it is lit); its position is
	// remembered.
	bool apply_head(const wlr_output_head_v1_state &head);
	// The scale the clients of a surface shown on several outputs render
	// for: `scale` with one more output folded in (0 before the first), the
	// sharpest winning, with no floor (docs/intents/render/hidpi.md).
	static double sharper_scale(double scale, const wlr_output &output);
	// Tells `surface`'s client to render for `scale`: through
	// fractional-scale, and rounded up as the preferred buffer scale.
	static void tell_scale(wlr_surface *surface, double scale);
	void goto_direction(double dx, double dy);
	// A pan in the normal view is a look away
	// (docs/intents/canvas/infinite-canvas.md): the camera jumps to `to`,
	// and the view it rested at before the look away began is kept.
	void look_to(const Camera &to);
	void pan(double dx, double dy); // a look away by (dx, dy) canvas px
	// Eases back to the view the look away left; false when none is under
	// way — nothing panned, or the camera moved otherwise since.
	bool pan_back();
	void forget_look_away();
	void pin_desktop();

	// defined in layer.cpp
	void arrange_layers();
	// Releases what this output holds before it is destroyed: its layer
	// surfaces are destroyed, and the ones on the plane go to another
	// output when one is left.
	void release_layers();
	std::optional<LayerHit> layer_surface_at(int layer, double ox, double oy) const;
	// A plugin's surface on the plane under an output-local point.
	std::optional<LayerHit> canvas_surface_at(double ox, double oy) const;
	bool has_wallpaper() const;

	Server &server;
	wlr_output *const wlr;
	const uint32_t bit; // View::output_mask's bit for this output; Outputs picks it
	int lx = 0, ly = 0, width = 0, height = 0; // layout position and logical size

	CameraMotion camera;
	Overview overview;
	double frames_alpha = 0; // desktop outlines faded in while panning

	// Indexed by zwlr_layer_shell_v1_layer; the front of each is the topmost.
	std::array<std::vector<std::unique_ptr<LayerSurface>>, 4> layers;
	wlr_box usable{}; // output-local area not covered by exclusive zones

	bool dirty = false;

private:
	void handle_frame();
	void handle_needs_frame();
	void handle_request_state(wlr_output_event_request_state *event);
	void handle_destroy();
	bool commit_enabled(bool enabled);
	double fade_last_ = 0; // clock for the desktop-frame fade
	std::uint8_t off_ = 0; // output_power::bit of each reason holding it off
	// The view the camera rested at before the look away, and where the
	// last pan left the camera: moved anywhere else since, the look away
	// is over.
	struct LookAway {
		Camera from, left;
	};
	std::optional<LookAway> look_away_;

	Listener frame_, needs_frame_, request_state_, destroy_;
};
