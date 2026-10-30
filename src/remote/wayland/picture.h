#pragma once

#include <memory>
#include <span>
#include <vector>
#include "remote/wayland/damage.h"
#include "remote/wayland/protocol.h"
#include "remote/wayland/shm_buffer.h"

namespace remote::wl {

// The pixels of one surface in two shm buffers, so the compositor reads one
// while the next picture is written into the other. Each buffer tracks what
// it lacks of the latest picture: an update copies only that into the buffer
// it attaches, and reports only the update itself as damage.
class Picture {
public:
	// `viewport` may be null: the surface is then its buffer's size at the scale.
	Picture(wl_shm *shm, wl_surface *surface, wp_viewport *viewport,
		ShmBuffer::Format format = ShmBuffer::Format::xrgb);

	// Stages the picture for the next attach: `damage` (the picture's pixels)
	// of `image` is what changed since the last call; a different size or
	// scale takes the whole picture. False when no buffer could be made.
	bool stage(const Image &image, int scale, std::span<const Rect> damage);
	// Puts the staged buffer on the surface with its damage, and sets the
	// size the surface is drawn at; the commit is the caller's. Without a
	// staged buffer only the size is set.
	void attach(Size destination);

	bool has_picture() const { return size_.width > 0; }
	Size size() const { return size_; }
	int scale() const { return scale_; }

private:
	ShmBuffer *free_buffer();
	void copy_pending(ShmBuffer &buffer, const Image &image) const;

	wl_shm *shm_;
	wl_surface *surface_;
	wp_viewport *viewport_;
	ShmBuffer::Format format_;
	std::vector<std::unique_ptr<ShmBuffer>> buffers_;
	ShmBuffer *staged_ = nullptr;
	ShmBuffer *attached_ = nullptr;
	Damage staged_damage_;
	Size size_;
	int scale_ = 1;
};

} // namespace remote::wl
