#include "remote/wayland/layout.h"
#include <algorithm>
#include <cmath>

namespace remote::wl {

namespace {

int ceil_div(int value, int divisor) {
	return (value + divisor - 1) / divisor;
}

} // namespace

Point Layout::to_picture(Point at) const {
	if (content.width <= 0 || content.height <= 0) {
		return {};
	}
	double px = (at.x - x) * picture.width / content.width;
	double py = (at.y - y) * picture.height / content.height;
	return {std::clamp(px, 0.0, picture.width - 1.0), std::clamp(py, 0.0, picture.height - 1.0)};
}

Point Layout::to_window(Point at) const {
	if (picture.width <= 0 || picture.height <= 0) {
		return {};
	}
	return {x + at.x * content.width / picture.width, y + at.y * content.height / picture.height};
}

Layout fit_picture(Size picture, int scale, Size configured) {
	scale = std::max(scale, 1);
	bool has_choice = configured.width > 0 && configured.height > 0;
	Layout layout{.picture = picture};
	if (picture.width <= 0 || picture.height <= 0) {
		layout.window = has_choice ? configured : Size{};
		return layout;
	}
	Size natural{ceil_div(picture.width, scale), ceil_div(picture.height, scale)};
	layout.window = has_choice ? configured : natural;
	layout.content = natural;
	if (layout.window != natural) {
		double factor = std::min(static_cast<double>(layout.window.width) / natural.width,
			static_cast<double>(layout.window.height) / natural.height);
		layout.content = {
			std::clamp(static_cast<int>(std::lround(natural.width * factor)), 1, layout.window.width),
			std::clamp(static_cast<int>(std::lround(natural.height * factor)), 1, layout.window.height),
		};
	}
	layout.x = (layout.window.width - layout.content.width) / 2;
	layout.y = (layout.window.height - layout.content.height) / 2;
	return layout;
}

} // namespace remote::wl
