#include "windows/toplevel_icon.h"

#include <drm_fourcc.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "apps/icons.h"
#include "core/config.h"

namespace {

using DataAccess = Handle<wlr_buffer, wlr_buffer_end_data_ptr_access>;

// A copy of the pixels of `buffer`, a square of ARGB8888 or XRGB8888 within
// the size limit; null for any other.
CairoSurfacePtr copy_pixels(wlr_buffer &buffer) {
	constexpr int bytes_per_pixel = 4;
	if (buffer.width != buffer.height || buffer.width <= 0
			|| buffer.width > config::toplevel_icon_max_px) {
		return nullptr;
	}
	void *data = nullptr;
	uint32_t format = 0;
	size_t stride = 0;
	if (!wlr_buffer_begin_data_ptr_access(&buffer, WLR_BUFFER_DATA_PTR_ACCESS_READ, &data,
			&format, &stride)) {
		return nullptr;
	}
	DataAccess access{&buffer};
	bool opaque = format == DRM_FORMAT_XRGB8888;
	size_t row_bytes = static_cast<size_t>(buffer.width) * bytes_per_pixel;
	if ((format != DRM_FORMAT_ARGB8888 && !opaque) || stride < row_bytes) {
		return nullptr;
	}
	CairoSurfacePtr copy{cairo_image_surface_create(CAIRO_FORMAT_ARGB32, buffer.width,
		buffer.height)};
	if (cairo_surface_status(copy.get()) != CAIRO_STATUS_SUCCESS) {
		return nullptr;
	}
	cairo_surface_flush(copy.get());
	auto *to = cairo_image_surface_get_data(copy.get());
	size_t to_stride = static_cast<size_t>(cairo_image_surface_get_stride(copy.get()));
	// The client's rows may sit anywhere in its pool: read them bytewise.
	for (int y = 0; y < buffer.height; y++) {
		const auto *from = static_cast<const uint8_t *>(data) + y * stride;
		uint8_t *row = to + y * to_stride;
		std::memcpy(row, from, row_bytes);
		if (!opaque) {
			continue;
		}
		for (int x = 0; x < buffer.width; x++) {
			row[x * bytes_per_pixel + 3] = 0xff;
		}
	}
	cairo_surface_mark_dirty(copy.get());
	return copy;
}

} // namespace

std::optional<ToplevelIcon> ToplevelIcon::copy_of(wlr_xdg_toplevel_icon_v1 &icon) {
	ToplevelIcon copy;
	if (icon.name != nullptr && Icons::is_name(icon.name)) {
		copy.name_ = icon.name;
	}
	wlr_xdg_toplevel_icon_v1_buffer *entry = nullptr;
	wl_list_for_each(entry, &icon.buffers, link) {
		if (copy.buffers_.size() == config::toplevel_icon_max_buffers) {
			break;
		}
		if (CairoSurfacePtr pixels = copy_pixels(*entry->buffer)) {
			copy.buffers_.push_back({entry->scale, std::move(pixels)});
		}
	}
	if (copy.name_.empty() && copy.buffers_.empty()) {
		return std::nullopt;
	}
	return copy;
}

cairo_surface_t *ToplevelIcon::nearest(int pixels) const {
	const Buffer *best = nullptr;
	int best_distance = 0;
	for (const Buffer &buffer : buffers_) {
		int distance = std::abs(cairo_image_surface_get_width(buffer.surface.get()) - pixels);
		if (best == nullptr || distance < best_distance
				|| (distance == best_distance && buffer.scale > best->scale)) {
			best = &buffer;
			best_distance = distance;
		}
	}
	return best != nullptr ? best->surface.get() : nullptr;
}

cairo_surface_t *ToplevelIcon::largest() const {
	const Buffer *best = nullptr;
	for (const Buffer &buffer : buffers_) {
		int side = cairo_image_surface_get_width(buffer.surface.get());
		if (best == nullptr || side > cairo_image_surface_get_width(best->surface.get())
				|| (side == cairo_image_surface_get_width(best->surface.get())
					&& buffer.scale > best->scale)) {
			best = &buffer;
		}
	}
	return best != nullptr ? best->surface.get() : nullptr;
}
