#include "windows/window_icon.h"

void WindowIcon::ask(std::optional<ToplevelIcon> icon) {
	asked_ = std::move(icon);
	asking_ = true;
}

bool WindowIcon::apply(IconFolder &folder, wl_event_loop &loop, uint64_t window,
		std::function<void()> written) {
	if (!asking_) {
		return false;
	}
	asking_ = false;
	current_ = std::move(asked_);
	asked_.reset();
	write_.reset(); // the write for the icon that went out of force
	if (!current_.has_value() || !current_->has_buffers()) {
		file_ = {};
		return true;
	}
	write_ = folder.write(loop, window, ++serial_, current_->largest(),
		[this, written = std::move(written)](IconFile file) {
			write_.reset();
			file_ = std::move(file); // the old file goes once the new one is there
			written();
		});
	if (write_ == nullptr) {
		file_ = {};
	}
	return true;
}

bool WindowIcon::drop() {
	bool had = current_.has_value();
	current_.reset();
	asked_.reset();
	asking_ = false;
	write_.reset();
	file_ = {};
	return had;
}
