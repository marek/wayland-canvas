#include "remote/mac_popups.h"

#include <algorithm>
#include <chrono>
#include <iterator>

namespace remote {

namespace {

// How long after a press a menu it opened takes its grab: the Mac's window list says a menu is
// open a moment after the press that opened it.
constexpr std::chrono::milliseconds press_window{2000};

} // namespace

MacPopups::MacPopups(wl::Display &display, const WindowCut &cut, const RemotePopupInput &input, Parents parents)
	: display_(display), cut_(cut), input_(input), parents_(std::move(parents)) {
}

void MacPopups::listed(const mac::WindowList &list, const mac::Classification &classes) {
	wanted_ = popup_stacks(list, classes);
	std::erase_if(dismissed_, [this](std::int64_t id) {
		return !std::ranges::any_of(wanted_, [id](const auto &stack) {
			return std::ranges::contains(stack.second, id, &WantedPopup::id);
		});
	});
}

void MacPopups::apply() {
	for (auto stack = open_.begin(); stack != open_.end();) {
		const std::size_t keep = kept(stack->first, stack->second);
		while (stack->second.size() > keep) {
			stack->second.pop_back();
		}
		stack = stack->second.empty() ? open_.erase(stack) : std::next(stack);
	}
	for (const auto &[parent, wanted] : wanted_) {
		open_next(parent, wanted);
	}
}

bool MacPopups::show(const WindowChange &change) {
	RemotePopup *popup = find(change.window);
	if (popup == nullptr) {
		return false;
	}
	if (const WindowImage *image = cut_.image(change.window); image != nullptr) {
		popup->show(*image, change);
	}
	return true;
}

void MacPopups::close_all() {
	for (auto &[parent, stack] : open_) {
		while (!stack.empty()) {
			stack.pop_back();
		}
	}
	open_.clear();
}

// Not inside the call: the compositor's event is the popup's own.
void MacPopups::popup_dismissed(std::int64_t id) {
	dismissed_.insert(id);
	settle();
}

void MacPopups::settle() {
	settling_.after(0, [this] { apply(); });
}

std::optional<PopupPlace> MacPopups::place_of(std::int64_t under, const wl::Layout &layout,
		std::int64_t popup) const {
	const WindowImage *below = cut_.image(under);
	const WindowImage *image = cut_.image(popup);
	if (below == nullptr || image == nullptr || layout.content.width <= 0) {
		return std::nullopt;
	}
	return popup_place(layout, below->area, *image);
}

std::size_t MacPopups::kept(std::int64_t parent, const Stack &stack) const {
	const auto listed = wanted_.find(parent);
	const wl::Window *window = parents_(parent);
	if (listed == wanted_.end() || window == nullptr) {
		return 0;
	}
	const std::vector<WantedPopup> &wanted = listed->second;
	std::size_t count = 0;
	while (count < stack.size() && count < wanted.size()) {
		const RemotePopup &popup = *stack[count];
		const std::int64_t under = count == 0 ? parent : stack[count - 1]->id();
		const wl::Layout &layout = count == 0 ? window->layout() : stack[count - 1]->layout();
		if (popup.id() != wanted[count].id || dismissed_.contains(popup.id())
				|| place_of(under, layout, popup.id()) != popup.place()) {
			break;
		}
		count++;
	}
	return count;
}

void MacPopups::open_next(std::int64_t parent, const std::vector<WantedPopup> &wanted) {
	const wl::Window *window = parents_(parent);
	if (window == nullptr) {
		return;
	}
	const auto found = open_.find(parent);
	const std::size_t count = found == open_.end() ? 0 : found->second.size();
	if (count >= wanted.size() || dismissed_.contains(wanted[count].id)) {
		return;
	}
	const WantedPopup &next = wanted[count];
	const RemotePopup *below = count == 0 ? nullptr : found->second.back().get();
	if (below != nullptr && !below->mapped()) {
		return;
	}
	const std::optional<PopupPlace> place = place_of(below == nullptr ? parent : below->id(),
		below == nullptr ? window->layout() : below->layout(), next.id);
	const WindowImage *image = cut_.image(next.id);
	if (!place || image == nullptr) {
		return;
	}
	const std::uint32_t grab = next.grabs ? display_.recent_press_serial(press_window) : 0;
	const RemotePopupSetup setup{display_, next.id, *place, *image, grab, cut_, input_, *this};
	Stack &stack = open_[parent];
	stack.push_back(below == nullptr ? std::make_unique<RemotePopup>(setup, *window)
		: std::make_unique<RemotePopup>(setup, *stack.back()));
}

RemotePopup *MacPopups::find(std::int64_t id) const {
	for (const auto &[parent, stack] : open_) {
		for (const std::unique_ptr<RemotePopup> &popup : stack) {
			if (popup->id() == id) {
				return popup.get();
			}
		}
	}
	return nullptr;
}

} // namespace remote
