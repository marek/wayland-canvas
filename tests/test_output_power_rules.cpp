// Unit tests for src/platform/output_power_rules.h: which connectors are a
// laptop's own panel, which screens the closed lid parks, and the idle
// countdown's arithmetic. Run via `meson test` (test 'output-power-rules').

#include <string_view>
#include <vector>

#include "check.h"
#include "platform/output_power_rules.h"

namespace {

using unit::check;
using namespace output_power;

std::vector<bool> parks(bool closed, std::vector<std::string_view> connectors) {
	return lid_parks(closed, connectors);
}

void built_in_panels_are_named_by_connector_type() {
	for (std::string_view name : {"eDP-1", "eDP-2", "LVDS-1", "DSI-1", "eDP"}) {
		check(is_built_in_panel(name), std::string(name) + " is a built-in panel");
	}
	for (std::string_view name : {"DP-1", "HDMI-A-1", "HEADLESS-1", "VGA-1", "eDPX-1", "WL-1",
			"DVI-D-1", "Virtual-1", "DSIX-1", ""}) {
		check(!is_built_in_panel(name), std::string(name) + " is not a built-in panel");
	}
}

void an_open_lid_parks_nothing() {
	check(parks(false, {"eDP-1", "HDMI-A-1"}) == std::vector<bool>({false, false}),
		"an open lid leaves both screens");
	check(parks(false, {"eDP-1"}) == std::vector<bool>({false}), "and a lone panel");
}

void a_closed_lid_parks_the_panel_when_another_screen_shows() {
	check(parks(true, {"eDP-1", "HDMI-A-1"}) == std::vector<bool>({true, false}),
		"the panel goes, the monitor stays");
	check(parks(true, {"DP-1", "eDP-1"}) == std::vector<bool>({false, true}),
		"wherever the panel is in the list");
	check(parks(true, {"eDP-1", "DP-1", "HDMI-A-1"}) == std::vector<bool>({true, false, false}),
		"with two monitors");
}

void a_closed_lid_over_the_only_screen_parks_nothing() {
	check(parks(true, {"eDP-1"}) == std::vector<bool>({false}),
		"logind suspends; the lone panel is not parked");
	check(parks(true, {"eDP-1", "LVDS-1"}) == std::vector<bool>({false, false}),
		"two panels and no monitor: no other screen to show the canvas");
	check(parks(true, {}).empty(), "no screens, no answers");
}

void a_closed_lid_parks_every_panel_beside_a_monitor() {
	check(parks(true, {"eDP-1", "eDP-2", "DP-1"}) == std::vector<bool>({true, true, false}),
		"every built-in panel goes");
}

void the_idle_delay_follows_the_setting_and_the_lock() {
	constexpr int locked = 60 * 1000;
	check(idle_delay_ms(10, false, locked) == 10 * 60 * 1000, "minutes, unlocked");
	check(idle_delay_ms(10, true, locked) == locked, "the locked delay while locked");
	check(idle_delay_ms(1, true, locked) == locked, "whatever the minutes while locked");
	check(idle_delay_ms(0, false, locked) == 0, "off is never");
	check(idle_delay_ms(0, true, locked) == 0, "off is never, locked too");
}

void the_countdown_keeps_what_is_left() {
	check(idle_remaining_ms(10000, 0) == 10000, "none gone");
	check(idle_remaining_ms(10000, 4000) == 6000, "4 s gone");
	check(idle_remaining_ms(10000, 10000) == 1, "all gone: the next turn of the loop");
	check(idle_remaining_ms(10000, 99999) == 1, "past: the next turn of the loop");
	check(idle_remaining_ms(10000, -500) == 10000, "a clock that stepped back: the whole delay");
}

void reasons_are_separate_bits() {
	check(bit(Reason::client) != bit(Reason::idle), "client and idle differ");
	check(bit(Reason::idle) != bit(Reason::lid), "idle and lid differ");
	check(bit(Reason::client) != bit(Reason::lid), "client and lid differ");
	check((bit(Reason::client) & bit(Reason::idle) & bit(Reason::lid)) == 0, "none shared");
}

void the_layout_is_left_by_lid_and_configuration() {
	check(leaves_layout(bit(Reason::lid)), "the closed lid takes the panel out of the layout");
	check(leaves_layout(bit(Reason::config)), "a disabled output is out of the layout");
	check(leaves_layout(bit(Reason::lid) | bit(Reason::idle)), "idle beside the lid still is");
	check(!leaves_layout(bit(Reason::idle) | bit(Reason::client)),
		"a dark but plugged-in output stays in the layout");
	check(!leaves_layout(0), "an output that is on is in the layout");
}

void a_head_changes_power_only_when_it_must() {
	check(head_power(true, true) == HeadPower::wake, "an enabled head wakes an output that is off");
	check(head_power(true, false) == HeadPower::wake, "an enabled head is a wake-up of an output on");
	check(head_power(false, false) == HeadPower::config_off, "a disabled head turns an output off");
	check(head_power(false, true) == HeadPower::keep,
		"a disabled head for an output already off changes nothing");
}

void a_configuration_must_leave_a_screen() {
	constexpr bool none[] = {false, false};
	constexpr bool one[] = {false, true};
	check(!leaves_a_screen(none), "no screen left is refused");
	check(leaves_a_screen(one), "one screen left is enough");
	check(!leaves_a_screen({}), "no output at all leaves none");
}

} // namespace

int main() {
	built_in_panels_are_named_by_connector_type();
	an_open_lid_parks_nothing();
	a_closed_lid_parks_the_panel_when_another_screen_shows();
	a_closed_lid_over_the_only_screen_parks_nothing();
	a_closed_lid_parks_every_panel_beside_a_monitor();
	the_idle_delay_follows_the_setting_and_the_lock();
	the_countdown_keeps_what_is_left();
	reasons_are_separate_bits();
	the_layout_is_left_by_lid_and_configuration();
	a_head_changes_power_only_when_it_must();
	a_configuration_must_leave_a_screen();
	return unit::summary();
}
