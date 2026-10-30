#include "remote/wayland/shm_buffer.h"
#include <sys/mman.h>
#include <unistd.h>

namespace remote::wl {

std::unique_ptr<ShmBuffer> ShmBuffer::create(wl_shm *shm, Size size, Format format) {
	if (size.width <= 0 || size.height <= 0) {
		return nullptr;
	}
	std::size_t stride = static_cast<std::size_t>(size.width) * sizeof(std::uint32_t);
	std::size_t bytes = stride * static_cast<std::size_t>(size.height);
	int fd = memfd_create("remote-wayland", MFD_CLOEXEC);
	if (fd < 0) {
		return nullptr;
	}
	if (ftruncate(fd, static_cast<off_t>(bytes)) < 0) {
		close(fd);
		return nullptr;
	}
	void *mapped = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (mapped == MAP_FAILED) {
		close(fd);
		return nullptr;
	}
	std::unique_ptr<ShmBuffer> buffer(new ShmBuffer(size, static_cast<std::uint32_t *>(mapped), bytes));
	wl_shm_pool *pool = wl_shm_create_pool(shm, fd, static_cast<int32_t>(bytes));
	close(fd);
	buffer->buffer_.reset(wl_shm_pool_create_buffer(pool, 0, size.width, size.height,
		static_cast<int32_t>(stride),
		format == Format::xrgb ? WL_SHM_FORMAT_XRGB8888 : WL_SHM_FORMAT_ARGB8888));
	wl_shm_pool_destroy(pool);
	static const wl_buffer_listener listener = {.release = released};
	wl_buffer_add_listener(buffer->buffer_.get(), &listener, buffer.get());
	buffer->pending.add_all(size);
	return buffer;
}

ShmBuffer::~ShmBuffer() {
	buffer_.reset();
	munmap(pixels_, bytes_);
}

} // namespace remote::wl
