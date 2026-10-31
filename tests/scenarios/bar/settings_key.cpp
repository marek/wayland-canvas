// The settings action (Super+I): it opens the settings window in the normal view and in the
// overview, hanging from the top of the screen, and a second press closes it
// (docs/intents/shell/settings.md).
#include "scenarios/bar/world.h"

namespace bar {

namespace {

void super_i() {
	key(KEY_LEFTMETA, true);
	key(KEY_I, true);
	key(KEY_I, false);
	key(KEY_LEFTMETA, false);
}

void super_tab() {
	key(KEY_LEFTMETA, true);
	key(KEY_TAB, true);
	key(KEY_TAB, false);
	key(KEY_LEFTMETA, false);
}

} // namespace

std::vector<harness::Step> settings_key_steps() {
	return {
		{"settings_key_press", [] {
			check(panel_layer("settings") == nullptr, "the settings window is shut before the key");
			super_i();
			return after(700);
		}},
		{"settings_key_opened", [] {
			if (auto wait = wait_for(panel_layer("settings") != nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			LayerSurface *panel = panel_layer("settings");
			check(panel != nullptr, "Super+I opened the settings window in the normal view");
			check(!server->outputs.front()->overview.active(), "and the overview is not up");
			// The card is the shell's background under the bar's centre, where the canvas is not.
			if (auto wait = shot_holds("settings-key", pixel_shows(screen_w / 2, 80, shell_bg_dark))) {
				return *wait;
			}
			check(shot_pixel_is("settings-key", screen_w / 2, 80, shell_bg_dark),
				"the window is drawn under the top edge, at its centre");
			// The card is as wide as its tabs need, and the same distance from both sides.
			int half = (settings_tabs * settings_tab_w + 2 * settings_pad) / 2;
			check(shot_pixel_is("settings-key", screen_w / 2 - half + 3, 80, shell_bg_dark)
					&& !shot_pixel_is("settings-key", screen_w / 2 - half - 3, 80, shell_bg_dark),
				"its left edge is half its width left of the output's centre");
			check(shot_pixel_is("settings-key", screen_w / 2 + half - 3, 80, shell_bg_dark)
					&& !shot_pixel_is("settings-key", screen_w / 2 + half + 3, 80, shell_bg_dark),
				"and its right edge half its width right of it");
			super_i();
			return after(700);
		}},
		{"settings_key_closed", [] {
			if (auto wait = wait_for(panel_layer("settings") == nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(panel_layer("settings") == nullptr, "a second Super+I closed it");
			super_tab();
			return after(700);
		}},
		{"settings_key_overview", [] {
			if (auto wait = wait_for(overview_settled(true), {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(server->outputs.front()->overview.active(), "the overview is up");
			super_i();
			return after(700);
		}},
		{"settings_key_overview_opened", [] {
			if (auto wait = wait_for(panel_layer("settings") != nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(panel_layer("settings") != nullptr, "Super+I opened the settings window in the overview");
			super_i();
			return after(700);
		}},
		{"settings_key_overview_closed", [] {
			if (auto wait = wait_for(panel_layer("settings") == nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(panel_layer("settings") == nullptr, "and a second Super+I closed it there too");
			super_tab();
			return after(700);
		}},
		{"settings_key_overview_left", [] {
			if (auto wait = wait_for(overview_settled(false), {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(!server->outputs.front()->overview.active(), "the overview is left");
			return after(0);
		}},
	};
}

} // namespace bar
