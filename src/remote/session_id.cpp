#include "remote/session_id.h"

#include <algorithm>
#include <format>

#include "core/fs.h"
#include "remote/account.h"

namespace remote {

namespace {

constexpr std::size_t max_id_bytes = 255;

bool usable(std::string_view id) {
	return !id.empty() && id.size() <= max_id_bytes
		&& std::ranges::none_of(id, [](unsigned char c) { return c < 0x20 || c == 0x7f; });
}

} // namespace

std::string session_id_path(std::string_view account_id) {
	const std::string base = state_home();
	if (base.empty() || !valid_id(account_id)) {
		return {};
	}
	return std::format("{}/wayland-canvas-remote/{}.session", base, account_id);
}

std::string read_session_id(std::string_view account_id) {
	const std::string path = session_id_path(account_id);
	if (path.empty()) {
		return {};
	}
	std::optional<std::string> text = fs::read_text_file(path, max_id_bytes + 2);
	if (!text) {
		return {};
	}
	std::string_view id = *text;
	if (id.ends_with('\n')) {
		id.remove_suffix(1);
	}
	return usable(id) ? std::string(id) : std::string{};
}

bool write_session_id(std::string_view account_id, std::string_view id) {
	const std::string path = session_id_path(account_id);
	if (path.empty() || !usable(id)) {
		return false;
	}
	const std::size_t slash = path.rfind('/');
	if (!fs::mkdir_p(path.substr(0, slash))) {
		return false;
	}
	return fs::write_text_atomic(path, std::format("{}\n", id));
}

} // namespace remote
