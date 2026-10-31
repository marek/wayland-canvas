#include "remote/window_identity.h"

#include <algorithm>
#include <format>
#include <utility>

#include "core/text.h"

namespace remote {

namespace {

constexpr std::string_view prefix = "wayland-canvas-remote";
constexpr std::string_view screen_name = "screen";
constexpr std::string_view menu_bar_name = "menubar";
constexpr std::string_view untitled = "Window";
constexpr std::string_view nameless_app = "app";

std::string account_app_id(std::string_view account_id) {
	return std::format("{}.{}", prefix, account_id);
}

std::string slug(std::string_view name) {
	std::string slugged;
	bool dash = false;
	for (const char letter : name) {
		const bool lower = letter >= 'a' && letter <= 'z';
		const bool upper = letter >= 'A' && letter <= 'Z';
		const bool digit = letter >= '0' && letter <= '9';
		if (!lower && !upper && !digit) {
			dash = !slugged.empty();
			continue;
		}
		if (dash) {
			slugged += '-';
			dash = false;
		}
		slugged += upper ? static_cast<char>(letter - 'A' + 'a') : letter;
	}
	// the cut can leave a dash at the end
	slugged.resize(std::min(slugged.size(), max_app_bytes));
	while (slugged.ends_with('-')) {
		slugged.pop_back();
	}
	return slugged.empty() ? std::string(nameless_app) : slugged;
}

} // namespace

WindowIdentity screen_identity(std::string_view account_id, std::string_view account_name) {
	return {.app_id = account_app_id(account_id),
		.title = std::string(text::truncate_utf8(account_name, max_title_bytes)),
		.name = std::string(screen_name)};
}

WindowIdentity window_identity(std::string_view account_id, const mac::Window &window) {
	const std::string app = window.bundle.empty() ? slug(window.app)
		: std::string(text::truncate_utf8(window.bundle, max_app_bytes));
	const std::string_view named = !window.title.empty() ? window.title : window.app;
	return {
		.app_id = std::format("{}.{}", account_app_id(account_id), app),
		.title = named.empty() ? std::string(untitled)
			: std::string(text::truncate_utf8(named, max_title_bytes)),
		.name = std::format("{}:{}", app, window.id),
	};
}

WindowIdentity menu_bar_identity(std::string_view account_id) {
	return {.app_id = std::format("{}.menubar", account_app_id(account_id)), .title = "Menu bar",
		.name = std::string(menu_bar_name)};
}

} // namespace remote
