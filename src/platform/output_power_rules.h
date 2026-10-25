#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// The decisions behind an output being on or off, free of wlroots so they
// are unit-tested on their own (docs/intents/platform/outputs.md).
namespace output_power {

// Why an output is off. It is on while no reason holds it off; each reason
// has one owner that sets and clears it, so none overrides another.
enum class Reason : std::uint8_t {
	client, // wlr-output-power-management: a client turned it off
	idle,   // the idle policy turned every screen off
	lid,    // the lid is closed over the built-in panel
	config, // wlr-output-management: a client's configuration disabled it
};

constexpr std::uint8_t bit(Reason reason) {
	return static_cast<std::uint8_t>(1U << static_cast<unsigned>(reason));
}

// Whether an output held off for these reasons is out of the layout: the
// closed lid's panel and an output a configuration disabled leave it, so the
// pointer cannot reach them; an output only dark for the idle policy or a
// client stays where it is.
constexpr bool leaves_layout(std::uint8_t reasons) {
	return (reasons & (bit(Reason::lid) | bit(Reason::config))) != 0;
}

// What a configuration's head does to the power of the output it names. An
// enabled head is a wake-up (it ends the configuration's and the idle
// policy's off). A disabled head turns off an output that is on; one already
// off, for any reason, stays as it is, so a client that sends back the state
// it was told changes nothing.
enum class HeadPower : std::uint8_t { keep, config_off, wake };

constexpr HeadPower head_power(bool head_enabled, bool output_off) {
	if (head_enabled) {
		return HeadPower::wake;
	}
	return output_off ? HeadPower::keep : HeadPower::config_off;
}

// Whether the configuration leaves at least one screen: `on_after` has one
// entry per output, true for each that is not out of the layout once the
// configuration is applied. Without one the canvas would have no screen.
constexpr bool leaves_a_screen(std::span<const bool> on_after) {
	return std::ranges::any_of(on_after, [](bool on) { return on; });
}

// Whether the connector is a laptop's own panel: eDP, LVDS and DSI, which
// DRM numbers eDP-1, LVDS-1, DSI-1.
constexpr bool is_built_in_panel(std::string_view connector) {
	for (std::string_view type : {"eDP", "LVDS", "DSI"}) {
		if (connector.starts_with(type)
				&& (connector.size() == type.size() || connector[type.size()] == '-')) {
			return true;
		}
	}
	return false;
}

// Which of the connected screens the closed lid takes out of the layout:
// the built-in panels, and only while some other screen is there to show
// the canvas. With no other screen nothing is parked: logind suspends the
// machine per HandleLidSwitch, and a machine whose only screen was parked
// would have no screen at all. One answer per connector, in order.
inline std::vector<bool> lid_parks(bool lid_closed, std::span<const std::string_view> connectors) {
	std::vector<bool> parks(connectors.size(), false);
	bool other_screen = std::ranges::any_of(connectors, [](std::string_view connector) {
		return !is_built_in_panel(connector);
	});
	if (lid_closed && other_screen) {
		std::ranges::transform(connectors, parks.begin(), is_built_in_panel);
	}
	return parks;
}

// How long the idle policy waits after the last input before the screens go
// off: `minutes` of canvas.conf's screen-off-idle (0 is never), or `locked_ms`
// while the session is locked. 0: never.
constexpr int idle_delay_ms(int minutes, bool locked, int locked_ms) {
	if (minutes <= 0) {
		return 0;
	}
	return locked ? locked_ms : minutes * 60 * 1000;
}

// How much of the `delay_ms` countdown is left `elapsed_ms` after the last
// input: at least 1, so a countdown already past runs out on the loop's next
// turn rather than inside the call that re-armed it.
constexpr int idle_remaining_ms(int delay_ms, long long elapsed_ms) {
	return static_cast<int>(std::clamp<long long>(delay_ms - elapsed_ms, 1, delay_ms));
}

} // namespace output_power
