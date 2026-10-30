#pragma once

#include <cstdint>
#include <memory>
#include "remote/wayland/protocol.h"
#include "remote/wayland/shm_buffer.h"

namespace remote::wl {

// The pointer's image over the display's surfaces: one cursor surface with the
// buffer drawn on it.
class CursorImage {
public:
	CursorImage(wl_compositor *compositor, wl_shm *shm);

	void set(const Cursor &cursor);
	// False until `set` has been called: the compositor's own cursor shows.
	bool chosen() const { return chosen_; }
	// Gives `pointer` the image, against the serial of its enter event.
	void apply(wl_pointer *pointer, std::uint32_t serial) const;

private:
	wl_shm *shm_;
	SurfacePtr surface_;
	std::unique_ptr<ShmBuffer> buffer_;
	bool chosen_ = false;
	int hot_x_ = 0, hot_y_ = 0; // surface-local, so in logical pixels
};

} // namespace remote::wl
