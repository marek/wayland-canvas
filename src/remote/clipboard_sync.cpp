#include "remote/clipboard_sync.h"

namespace remote {

std::optional<ClipboardSync::Decision> ClipboardSync::keyboard_entered(
		std::optional<std::string_view> local_text) {
	keyboard_in_ = true;
	if (!shared_ || !local_text || local_text->empty() || local_text == synced_) {
		return std::nullopt;
	}
	synced_ = std::string(*local_text);
	return Push{*synced_};
}

std::optional<ClipboardSync::Decision> ClipboardSync::keyboard_left() {
	if (!keyboard_in_) {
		return std::nullopt;
	}
	keyboard_in_ = false;
	if (!shared_) {
		return std::nullopt;
	}
	return Pull{};
}

std::optional<ClipboardSync::Decision> ClipboardSync::remote_changed() {
	if (!shared_ || !keyboard_in_) {
		return std::nullopt;
	}
	return Pull{};
}

std::optional<ClipboardSync::Decision> ClipboardSync::remote_text(std::string_view text) {
	if (!shared_ || text.empty() || text == synced_) {
		return std::nullopt;
	}
	synced_ = std::string(text);
	return Own{*synced_};
}

} // namespace remote
