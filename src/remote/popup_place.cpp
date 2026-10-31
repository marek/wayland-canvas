#include "remote/popup_place.h"

#include <cmath>

namespace remote {

PopupPlace popup_place(const wl::Layout &layout, const PixelArea &parent, const WindowImage &popup) {
	const wl::Point corner = layout.to_window({static_cast<double>(popup.area.x - parent.x),
		static_cast<double>(popup.area.y - parent.y)});
	return {{std::round(corner.x), std::round(corner.y)}, {popup.area.width, popup.area.height}, popup.scale};
}

} // namespace remote
