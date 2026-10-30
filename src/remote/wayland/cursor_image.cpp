#include "remote/wayland/cursor_image.h"
#include <algorithm>
#include <cstring>

namespace remote::wl {

CursorImage::CursorImage(wl_compositor *compositor, wl_shm *shm) :
	shm_(shm), surface_(wl_compositor_create_surface(compositor)) {
}

void CursorImage::set(const Cursor &cursor) {
	chosen_ = true;
	std::size_t pixels = static_cast<std::size_t>(std::max(cursor.width, 0))
		* static_cast<std::size_t>(std::max(cursor.height, 0));
	buffer_ = pixels > 0 && cursor.argb.size() >= pixels
		? ShmBuffer::create(shm_, {cursor.width, cursor.height}, ShmBuffer::Format::argb) : nullptr;
	if (buffer_ == nullptr) {
		wl_surface_attach(surface_.get(), nullptr, 0, 0);
		wl_surface_commit(surface_.get());
		return;
	}
	int scale = std::max(cursor.scale, 1);
	hot_x_ = cursor.hot_x / scale;
	hot_y_ = cursor.hot_y / scale;
	std::memcpy(buffer_->pixels(), cursor.argb.data(), pixels * sizeof(std::uint32_t));
	wl_surface_set_buffer_scale(surface_.get(), scale);
	wl_surface_attach(surface_.get(), buffer_->buffer(), 0, 0);
	wl_surface_damage_buffer(surface_.get(), 0, 0, cursor.width, cursor.height);
	wl_surface_commit(surface_.get());
}

void CursorImage::apply(wl_pointer *pointer, std::uint32_t serial) const {
	wl_pointer_set_cursor(pointer, serial, buffer_ != nullptr ? surface_.get() : nullptr, hot_x_, hot_y_);
}

} // namespace remote::wl
