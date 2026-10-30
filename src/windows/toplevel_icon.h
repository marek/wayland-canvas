#pragma once

#include <cairo.h>
#include <optional>
#include <string>
#include <vector>

#include "core/util.h"

struct wlr_xdg_toplevel_icon_v1;

// A window's own icon (xdg-toplevel-icon-v1, docs/intents/platform/protocols.md):
// a theme name, square buffers of several sizes and scales, or both. It holds
// copies, so nothing of the client's stays held once it is made.
class ToplevelIcon {
public:
	// A copy of what `icon` holds; nullopt for an icon with neither a name nor
	// a buffer the compositor can read. A name that is not a theme icon name
	// (Icons::is_name: a path is none), a buffer over config::toplevel_icon_max_px
	// on a side, one of a format other than ARGB8888 and XRGB8888, and those
	// past config::toplevel_icon_max_buffers are left out.
	static std::optional<ToplevelIcon> copy_of(wlr_xdg_toplevel_icon_v1 &icon);

	// The icon theme name, never a path; empty for none.
	const std::string &name() const { return name_; }
	bool has_buffers() const { return !buffers_.empty(); }
	// The buffer whose side is nearest `pixels`, the one of the larger scale
	// when two are as near; nullptr for an icon without buffers. The surface
	// is ARGB32, premultiplied, and the icon's own.
	cairo_surface_t *nearest(int pixels) const;
	// The buffer with the longest side; nullptr for an icon without buffers.
	cairo_surface_t *largest() const;

private:
	struct Buffer {
		int scale = 1;
		CairoSurfacePtr surface;
	};

	std::string name_;
	std::vector<Buffer> buffers_;
};
