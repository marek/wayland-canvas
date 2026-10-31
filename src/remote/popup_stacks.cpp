#include "remote/popup_stacks.h"

#include <ranges>

namespace remote {

PopupStacks popup_stacks(const mac::WindowList &list, const mac::Classification &classes) {
	PopupStacks stacks;
	for (const mac::Popup &popup : classes.popups | std::views::reverse) {
		if (popup.window >= list.windows.size()) {
			continue;
		}
		const mac::Window &window = list.windows[popup.window];
		std::vector<WantedPopup> &stack = stacks[popup.parent];
		if (stack.size() < max_popup_depth) {
			stack.push_back({window.id, window.layer != mac::layer::tooltip});
		}
	}
	return stacks;
}

} // namespace remote
