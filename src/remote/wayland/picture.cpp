#include "remote/wayland/picture.h"
#include <algorithm>
#include <cstring>

namespace remote::wl {

namespace {

constexpr std::size_t resting_buffers = 2;

} // namespace

Picture::Picture(wl_shm *shm, wl_surface *surface, wp_viewport *viewport, ShmBuffer::Format format) :
	shm_(shm), surface_(surface), viewport_(viewport), format_(format) {
}

ShmBuffer *Picture::free_buffer() {
	if (staged_ != nullptr) {
		return staged_;
	}
	// Alternate: the compositor may still be reading the last one attached.
	for (const std::unique_ptr<ShmBuffer> &buffer : buffers_) {
		if (buffer.get() != attached_ && !buffer->busy()) {
			return buffer.get();
		}
	}
	if (buffers_.size() >= resting_buffers && attached_ != nullptr && !attached_->busy()) {
		return attached_;
	}
	// Both are held: a third lasts until the compositor lets the others go.
	buffers_.push_back(ShmBuffer::create(shm_, size_, format_));
	if (buffers_.back() == nullptr) {
		buffers_.pop_back();
		return nullptr;
	}
	return buffers_.back().get();
}

void Picture::copy_pending(ShmBuffer &buffer, const Image &image) const {
	std::uint32_t *to = buffer.pixels();
	std::size_t stride = static_cast<std::size_t>(size_.width);
	std::size_t from_stride = static_cast<std::size_t>(image.row());
	for (const Rect &rect : buffer.pending.rects()) {
		std::size_t bytes = static_cast<std::size_t>(rect.width) * sizeof(std::uint32_t);
		for (int row = rect.y; row < rect.y + rect.height; row++) {
			std::memcpy(to + static_cast<std::size_t>(row) * stride + static_cast<std::size_t>(rect.x),
				image.pixels + static_cast<std::size_t>(row) * from_stride
					+ static_cast<std::size_t>(rect.x),
				bytes);
		}
	}
	buffer.pending.clear();
}

bool Picture::stage(const Image &image, int scale, std::span<const Rect> damage) {
	Size size{image.width, image.height};
	if (image.pixels == nullptr || size.width <= 0 || size.height <= 0) {
		return false;
	}
	scale = std::max(scale, 1);
	if (size != size_) {
		buffers_.clear();
		staged_ = nullptr;
		attached_ = nullptr;
		staged_damage_.add_all(size);
		size_ = size;
	}
	if (scale != scale_) {
		scale_ = scale;
		staged_damage_.add_all(size);
	}
	Damage changed;
	changed.add(damage, size);
	staged_damage_.add(changed.rects(), size);
	for (const std::unique_ptr<ShmBuffer> &buffer : buffers_) {
		buffer->pending.add(changed.rects(), size);
	}
	if (staged_damage_.empty()) {
		return true;
	}
	ShmBuffer *target = free_buffer();
	if (target == nullptr) {
		return false;
	}
	copy_pending(*target, image);
	staged_ = target;
	return true;
}

void Picture::attach(Size destination) {
	wl_surface_set_buffer_scale(surface_, scale_);
	if (viewport_ != nullptr && destination.width > 0 && destination.height > 0) {
		wp_viewport_set_destination(viewport_, destination.width, destination.height);
	}
	if (staged_ == nullptr) {
		return;
	}
	wl_surface_attach(surface_, staged_->buffer(), 0, 0);
	for (const Rect &rect : staged_damage_.rects()) {
		wl_surface_damage_buffer(surface_, rect.x, rect.y, rect.width, rect.height);
	}
	staged_->mark_busy();
	attached_ = staged_;
	staged_ = nullptr;
	staged_damage_.clear();
	// Past the resting two, a buffer the compositor has let go is not kept.
	for (std::size_t i = 0; i < buffers_.size() && buffers_.size() > resting_buffers;) {
		if (buffers_[i].get() != attached_ && !buffers_[i]->busy()) {
			buffers_.erase(buffers_.begin() + static_cast<std::ptrdiff_t>(i));
			continue;
		}
		i++;
	}
}

} // namespace remote::wl
