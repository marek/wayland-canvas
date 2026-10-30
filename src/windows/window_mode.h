#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

// What a window is showing as; one at a time. `normal` is the window's own
// box, any other fills an area the compositor picks (windows/placement.cpp).
enum class WindowMode {
	normal,
	maximized, // the output's usable area, the title bar kept
	fullscreen, // the whole output, no decorations
};

// Each mode's name, as a saved session spells it, in the enum's order. A
// mode without a name stops the build; `fullscreen` is the last mode.
inline constexpr std::array<std::string_view, 3> window_mode_names = {
	"normal", "maximized", "fullscreen"};
static_assert(window_mode_names.size() == static_cast<std::size_t>(WindowMode::fullscreen) + 1);

constexpr std::string_view window_mode_name(WindowMode mode) {
	return window_mode_names[static_cast<std::size_t>(mode)];
}

// The mode `name` spells; nothing for any other text.
constexpr std::optional<WindowMode> window_mode_named(std::string_view name) {
	for (std::size_t i = 0; i < window_mode_names.size(); i++) {
		if (window_mode_names[i] == name) {
			return static_cast<WindowMode>(i);
		}
	}
	return std::nullopt;
}

// The names as part of a sentence: "normal, maximized or fullscreen".
inline std::string window_mode_choices() {
	std::string choices;
	for (std::size_t i = 0; i < window_mode_names.size(); i++) {
		if (i > 0) {
			choices += i + 1 == window_mode_names.size() ? " or " : ", ";
		}
		choices += window_mode_names[i];
	}
	return choices;
}
