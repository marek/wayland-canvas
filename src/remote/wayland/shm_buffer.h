#pragma once

#include <cstdint>
#include <memory>
#include "remote/wayland/damage.h"
#include "remote/wayland/protocol.h"

namespace remote::wl {

// One wl_shm buffer of 32-bit pixels over its own memory file, mapped for the
// buffer's life. It is busy from the commit that attaches it until the
// compositor releases it, and must not be written then.
class ShmBuffer {
public:
	enum class Format { xrgb, argb };

	// Null when no memory file could be made.
	static std::unique_ptr<ShmBuffer> create(wl_shm *shm, Size size, Format format);
	~ShmBuffer();
	ShmBuffer(const ShmBuffer &) = delete;
	ShmBuffer &operator=(const ShmBuffer &) = delete;

	wl_buffer *buffer() const { return buffer_.get(); }
	Size size() const { return size_; }
	std::uint32_t *pixels() const { return pixels_; }
	bool busy() const { return busy_; }
	void mark_busy() { busy_ = true; }

	// What of the picture this buffer does not hold yet.
	Damage pending;

private:
	ShmBuffer(Size size, std::uint32_t *pixels, std::size_t bytes) : size_(size), pixels_(pixels),
		bytes_(bytes) {
	}
	static void released(void *data, wl_buffer *) { static_cast<ShmBuffer *>(data)->busy_ = false; }

	Size size_;
	std::uint32_t *pixels_;
	std::size_t bytes_;
	BufferPtr buffer_;
	bool busy_ = false;
};

} // namespace remote::wl
