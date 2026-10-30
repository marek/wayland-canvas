#include "windows/icon_file.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <optional>

#include "core/config.h"
#include "core/fs.h"
#include "core/wlr.h"
#include "platform/ipc_server.h"

namespace {

constexpr mode_t icon_folder_mode = 0700; // the icons are the owner's alone

cairo_status_t append_to(void *text, const unsigned char *data, unsigned int length) {
	static_cast<std::string *>(text)->append(reinterpret_cast<const char *>(data), length);
	return CAIRO_STATUS_SUCCESS;
}

// The pixels of `icon`, an image surface, in a surface of their own; null when it cannot be made.
CairoSurfacePtr copy_of(cairo_surface_t *icon) {
	cairo_surface_flush(icon);
	const unsigned char *from = cairo_image_surface_get_data(icon);
	CairoSurfacePtr copy{cairo_image_surface_create(cairo_image_surface_get_format(icon),
		cairo_image_surface_get_width(icon), cairo_image_surface_get_height(icon))};
	if (from == nullptr || cairo_surface_status(copy.get()) != CAIRO_STATUS_SUCCESS) {
		return nullptr;
	}
	cairo_surface_flush(copy.get());
	unsigned char *to = cairo_image_surface_get_data(copy.get());
	auto from_stride = static_cast<std::size_t>(cairo_image_surface_get_stride(icon));
	auto to_stride = static_cast<std::size_t>(cairo_image_surface_get_stride(copy.get()));
	std::size_t row = std::min(from_stride, to_stride);
	for (int y = 0; y < cairo_image_surface_get_height(icon); y++) {
		std::memcpy(to + y * to_stride, from + y * from_stride, row);
	}
	cairo_surface_mark_dirty(copy.get());
	return copy;
}

} // namespace

void IconFile::remove() {
	if (!path_.empty()) {
		unlink(path_.c_str());
		path_.clear();
	}
}

IconWrite::IconWrite(std::string path, cairo_surface_t *icon, Done done)
	: path_(std::move(path)), icon_(copy_of(icon)), done_(std::move(done)) {
}

IconWrite::~IconWrite() {
	source_.reset(); // off the loop before the fd it watched is closed
	if (worker_.joinable()) {
		worker_.join();
	}
	if (written_) {
		unlink(path_.c_str()); // no one took the file
	}
	for (int fd : woken_) {
		if (fd >= 0) {
			close(fd);
		}
	}
}

bool IconWrite::start(wl_event_loop &loop) {
	if (icon_ == nullptr || pipe2(woken_, O_CLOEXEC | O_NONBLOCK) != 0) {
		woken_[0] = woken_[1] = -1;
		wlr_log(WLR_ERROR, "icon: cannot start writing %s", path_.c_str());
		return false;
	}
	source_.reset(wl_event_loop_add_fd(&loop, woken_[0], WL_EVENT_READABLE,
		[](int, std::uint32_t, void *data) {
			static_cast<IconWrite *>(data)->finish();
			return 0;
		}, this));
	if (source_ == nullptr) {
		wlr_log(WLR_ERROR, "icon: cannot watch the write of %s", path_.c_str());
		return false;
	}
	worker_ = std::thread([this] { encode(); });
	return true;
}

// The worker: nothing here reaches anything but this object's own members.
void IconWrite::encode() {
	std::string png;
	written_ = cairo_surface_write_to_png_stream(icon_.get(), append_to, &png)
			== CAIRO_STATUS_SUCCESS
		&& fs::write_text_atomic(path_, png);
	char byte = 1;
	ssize_t sent = write(woken_[1], &byte, 1);
	(void)sent; // a full pipe cannot happen: one byte, once
}

void IconWrite::finish() {
	char byte = 0;
	ssize_t received = read(woken_[0], &byte, 1);
	(void)received; // drained, so the loop is not woken again
	worker_.join();
	if (!written_) {
		wlr_log(WLR_ERROR, "icon: cannot write %s", path_.c_str());
	}
	IconFile file = written_ ? IconFile{path_} : IconFile{};
	written_ = false;
	// `done` may destroy this: it is moved out first and nothing here follows it
	Done done = std::move(done_);
	done(std::move(file));
}

IconFolder::~IconFolder() {
	clear();
}

void IconFolder::clear() {
	if (path_.empty()) {
		return;
	}
	std::error_code ignored;
	std::filesystem::remove_all(path_, ignored);
}

void IconFolder::start(const char *runtime_dir, const char *display) {
	std::optional<DisplayPlace> place = display_place(runtime_dir, display);
	if (!place.has_value()) {
		return;
	}
	path_ = std::format("{}/{}/{}", place->dir, config::icon_files_dir, place->name);
	clear();
	// the folders above are shared with other runs: only the one holding the icons is private
	if (!fs::mkdir_p(std::filesystem::path(path_).parent_path().string())
			|| mkdir(path_.c_str(), icon_folder_mode) != 0) {
		wlr_log_errno(WLR_ERROR, "icon: cannot make %s", path_.c_str());
		path_.clear();
	}
}

std::unique_ptr<IconWrite> IconFolder::write(wl_event_loop &loop, uint64_t window,
		uint32_t serial, cairo_surface_t *icon, IconWrite::Done done) {
	if (path_.empty()) {
		return nullptr;
	}
	auto pending = std::make_unique<IconWrite>(
		std::format("{}/{}-{}.png", path_, window, serial), icon, std::move(done));
	if (!pending->start(loop)) {
		return nullptr;
	}
	return pending;
}
