#include "remote/wayland/cursor_image.h"
#include <algorithm>
#include <cstring>

namespace remote::wl {

CursorImage::CursorImage(wl_compositor *compositor, wl_shm *shm) :
	shm_(shm), surface_(wl_compositor_create_surface(compositor)) {
}

// The buffer is a whole number of logical pixels at its scale, as a compositor sizes a cursor by its
// logical size: an image of 19 rows at scale 2 would be drawn 18 rows tall, resampled. The padding
// the rows are given is transparent.
void CursorImage::set(const Cursor &cursor) {
	chosen_ = true;
	const std::size_t width = static_cast<std::size_t>(std::max(cursor.width, 0));
	const std::size_t height = static_cast<std::size_t>(std::max(cursor.height, 0));
	const int scale = std::max(cursor.scale, 1);
	const int padded_width = (cursor.width + scale - 1) / scale * scale;
	const int padded_height = (cursor.height + scale - 1) / scale * scale;
	buffer_ = width * height > 0 && cursor.argb.size() >= width * height
		? ShmBuffer::create(shm_, {padded_width, padded_height}, ShmBuffer::Format::argb) : nullptr;
	if (buffer_ == nullptr) {
		wl_surface_attach(surface_.get(), nullptr, 0, 0);
		wl_surface_commit(surface_.get());
		return;
	}
	hot_x_ = cursor.hot_x / scale;
	hot_y_ = cursor.hot_y / scale;
	for (std::size_t row = 0; row < height; row++) {
		std::memcpy(buffer_->pixels() + row * static_cast<std::size_t>(padded_width), cursor.argb.data() + row * width,
			width * sizeof(std::uint32_t));
	}
	wl_surface_set_buffer_scale(surface_.get(), scale);
	wl_surface_attach(surface_.get(), buffer_->buffer(), 0, 0);
	wl_surface_damage_buffer(surface_.get(), 0, 0, padded_width, padded_height);
	wl_surface_commit(surface_.get());
}

void CursorImage::apply(wl_pointer *pointer, std::uint32_t serial) const {
	wl_pointer_set_cursor(pointer, serial, buffer_ != nullptr ? surface_.get() : nullptr, hot_x_, hot_y_);
}

} // namespace remote::wl
