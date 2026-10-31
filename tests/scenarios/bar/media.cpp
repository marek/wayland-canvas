// The media keys: volume, mute, the microphone, brightness and the music player's transport,
// each a key the compositor turns into a plugin action, with the stand-in PipeWire daemon, the
// backlight tool and the MPRIS player showing the effect, and the level card the shell draws
// for a moment on the screen under the cursor (docs/intents/shell/bar.md).
#include "scenarios/bar/world.h"

namespace bar {

namespace {

constexpr const char *level_namespace = "wayland-canvas-level";

// UiTheme.muted, dark: the bar and the glyph of a level that is off.
constexpr uint32_t muted_dark = 0x565f89ff;

// The level card, where its own layer surface is (the surface is as large as the card, low and
// centred on the output): read when the card first maps.
wlr_box level_card{};

double volume_before = 0;
wlr_box panel_box{};  // the brightness panel, where the outside changes are read
int panel_fill_low = 0; // its accent pixels with the backlight at 20 %
int backlight_before = 0;

double sink_volume() {
	int id = 0;
	double volume = -1;
	return pw_sink(id, volume) ? volume : -1;
}

bool volume_is(double want) {
	return std::abs(sink_volume() - want) <= 0.005;
}

// How many times the player's log has `call` as a line of its own (read_file drops the last
// newline, so the lines are counted here).
int mpris_calls(std::string_view call) {
	std::string log = read_file(shot_dir + "/mpris.log");
	int count = 0;
	std::size_t at = 0;
	while (at <= log.size()) {
		std::size_t end = std::min(log.find('\n', at), log.size());
		count += std::string_view{log}.substr(at, end - at) == call ? 1 : 0;
		at = end + 1;
	}
	return count;
}

// A level card on the screen with `colour` filling at least `least` of its pixels' worth.
std::function<bool(cairo_surface_t *)> card_shows(uint32_t colour, int least) {
	return [=](cairo_surface_t *s) { return colour_count(s, level_card, colour) > least; };
}

} // namespace

std::vector<harness::Step> media_steps() {
	return {
		{"media_volume_up", [] {
			volume_before = sink_volume();
			check(volume_before >= 0 && volume_before <= 0.9,
				std::format("the stand-in sink is at {:.2f}, with room to go up", volume_before));
			check(named_layer(level_namespace) == nullptr, "no level card is up before a key");
			tap(KEY_VOLUMEUP);
			return after(600);
		}},
		{"media_volume_up_raised_the_sink", [] {
			if (auto wait = wait_for(volume_is(volume_before + 0.05),
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(volume_is(volume_before + 0.05),
				std::format("the volume-up key raised the default sink one step ({:.2f} to {:.3f})",
					volume_before, sink_volume()));
			return after(0);
		}},
		{"media_volume_level_card", [] {
			if (auto wait = wait_for(named_layer(level_namespace) != nullptr,
					{.poll_ms = 100, .budget_ms = 10000})) {
				return *wait;
			}
			LayerSurface *level = named_layer(level_namespace);
			check(level != nullptr, "the shell drew the level card");
			if (level != nullptr) {
				level_card = level->geo;
			}
			if (auto wait = shot_holds("level-volume", card_shows(accent_dark, 150))) {
				return *wait;
			}
			cairo_surface_t *s = load_png("level-volume");
			int bar = colour_count(s, level_card, accent_dark);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(bar > 150, std::format("the card shows the volume as an accent bar "
				"({} px)", bar));
			return after(0);
		}},
		{"media_level_card_goes", [] {
			if (auto wait = wait_for(named_layer(level_namespace) == nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(named_layer(level_namespace) == nullptr, "the level card went after a moment");
			tap(KEY_VOLUMEDOWN);
			return after(600);
		}},
		{"media_volume_down_lowered_the_sink", [] {
			if (auto wait = wait_for(volume_is(volume_before), {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(volume_is(volume_before), std::format("the volume-down key lowered it a step "
				"({:.3f})", sink_volume()));
			tap(KEY_MUTE);
			return after(600);
		}},
		{"media_mute_muted_the_sink", [] {
			if (auto wait = wait_for(pw_sink_muted(), {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(pw_sink_muted(), "the mute key muted the default sink");
			check(volume_is(volume_before), "and left its volume alone");
			// The card of a muted sink greys its bar.
			if (auto wait = shot_holds("level-muted", [](cairo_surface_t *s) {
					return colour_count(s, level_card, muted_dark) > 150;
				})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("level-muted");
			int grey = colour_count(s, level_card, muted_dark);
			int accent = colour_count(s, level_card, accent_dark);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(grey > 150 && accent == 0, std::format("the card greys its bar for a muted sink "
				"({} grey px, {} accent px)", grey, accent));
			tap(KEY_MUTE);
			return after(600);
		}},
		{"media_mute_again_unmuted", [] {
			if (auto wait = wait_for(!pw_sink_muted(), {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(!pw_sink_muted(), "the mute key again unmuted the sink");
			check(!pw_source_muted(), "the microphone is on before its key");
			tap(KEY_MICMUTE);
			return after(600);
		}},
		{"media_mic_mute_muted_the_source", [] {
			if (auto wait = wait_for(pw_source_muted(), {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(pw_source_muted(), "the microphone key muted the default source");
			check(!pw_sink_muted(), "and left the speakers on");
			tap(KEY_MICMUTE);
			return after(600);
		}},
		{"media_mic_mute_again_unmuted", [] {
			if (auto wait = wait_for(!pw_source_muted(), {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(!pw_source_muted(), "the microphone key again turned the microphone on");
			backlight_before = backlight_percent();
			tap(KEY_BRIGHTNESSUP);
			return after(600);
		}},
		{"media_brightness_up_stepped_the_backlight", [] {
			if (auto wait = wait_for(backlight_percent() == backlight_before + 5,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(backlight_percent() == backlight_before + 5,
				std::format("the brightness-up key raised the backlight 5 % ({} % to {} %)",
					backlight_before, backlight_percent()));
			if (auto wait = shot_holds("level-brightness", card_shows(accent_dark, 150))) {
				return *wait;
			}
			tap(KEY_BRIGHTNESSDOWN);
			return after(600);
		}},
		{"media_brightness_down_stepped_back", [] {
			if (auto wait = wait_for(backlight_percent() == backlight_before,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(backlight_percent() == backlight_before,
				std::format("the brightness-down key lowered it again ({} %)", backlight_percent()));
			return after(0);
		}},
		{"media_play_pause", [] {
			tap(KEY_PLAYPAUSE);
			return after(600);
		}},
		{"media_play_pause_reached_the_player", [] {
			if (auto wait = wait_for(mpris_calls("Play") == 1, {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(mpris_calls("Play") == 1,
				"the play/pause key told the paused MPRIS player to play");
			tap(KEY_NEXTSONG);
			return after(600);
		}},
		{"media_next_reached_the_player", [] {
			if (auto wait = wait_for(mpris_calls("Next") == 1, {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(mpris_calls("Next") == 1, "the next-track key reached the MPRIS player");
			tap(KEY_PREVIOUSSONG);
			return after(600);
		}},
		{"media_previous_reached_the_player", [] {
			if (auto wait = wait_for(mpris_calls("Previous") == 1, {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(mpris_calls("Previous") == 1, "the previous-track key reached the MPRIS player");
			return after(0);
		}},
		// The keys reach everywhere: with the overview up, and with a panel holding the keyboard.
		{"media_overview_open", [] {
			key(KEY_LEFTMETA, true);
			key(KEY_TAB, true);
			key(KEY_TAB, false);
			key(KEY_LEFTMETA, false);
			return after(600);
		}},
		{"media_volume_in_the_overview", [] {
			check(server->outputs.front()->overview.active(), "the overview is up");
			volume_before = sink_volume();
			tap(KEY_VOLUMEUP);
			return after(600);
		}},
		{"media_overview_volume_stepped", [] {
			if (auto wait = wait_for(volume_is(volume_before + 0.05),
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(volume_is(volume_before + 0.05),
				std::format("the volume key works with the overview up ({:.2f} to {:.3f})",
					volume_before, sink_volume()));
			key(KEY_LEFTMETA, true);
			key(KEY_TAB, true);
			key(KEY_TAB, false);
			key(KEY_LEFTMETA, false);
			return after(600);
		}},
		{"media_panel_open", [] {
			check(!server->outputs.front()->overview.active(), "the overview is left");
			click(indicator_x("brightness"), bar_mid_y());
			return after(700);
		}},
		{"media_brightness_in_a_panel", [] {
			if (auto wait = wait_for(panel_layer("brightness") != nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(panel_layer("brightness") != nullptr, "the brightness panel is open");
			backlight_before = backlight_percent();
			tap(KEY_BRIGHTNESSUP);
			return after(600);
		}},
		{"media_panel_brightness_stepped", [] {
			if (auto wait = wait_for(backlight_percent() == backlight_before + 5,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(backlight_percent() == backlight_before + 5,
				std::format("the brightness key works while a panel holds the keyboard "
					"({} % to {} %)", backlight_before, backlight_percent()));
			click_outside_cards();
			return after(500);
		}},
		// A wheel step on the bar shows the level as a key does.
		{"media_wheel_on_the_bar", [] {
			if (auto wait = wait_for(named_layer(level_namespace) == nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			wheel_over_bar(indicator_x("audio"), 120);
			return after(600);
		}},
		{"media_wheel_showed_the_level", [] {
			if (auto wait = wait_for(named_layer(level_namespace) != nullptr,
					{.poll_ms = 100, .budget_ms = 10000})) {
				return *wait;
			}
			check(named_layer(level_namespace) != nullptr,
				"a wheel step on the bar's audio widget shows the level card too");
			return after(0);
		}},
		// A backlight changed outside the shell shows in its panel: the state file is what the
		// stand-in's brightnessctl keeps, written here as another tool would.
		{"media_outside_low", [] {
			if (auto wait = wait_for(named_layer(level_namespace) == nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			write_file(shot_dir + "/brightness-state", "20");
			click(indicator_x("brightness"), bar_mid_y());
			return after(700);
		}},
		{"media_outside_low_panel", [] {
			if (auto wait = wait_for(panel_layer("brightness") != nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(panel_layer("brightness") != nullptr, "the brightness panel opens");
			panel_box = panel_layer("brightness")->geo;
			wlr_box box = panel_box;
			if (auto wait = shot_holds("brightness-outside-low", [=](cairo_surface_t *s) {
					return colour_count(s, box, accent_dark) > 20; })) {
				return *wait;
			}
			cairo_surface_t *s = load_png("brightness-outside-low");
			panel_fill_low = colour_count(s, panel_box, accent_dark);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(panel_fill_low > 20, std::format("the panel draws the slider at 20 % "
				"({} accent px)", panel_fill_low));
			write_file(shot_dir + "/brightness-state", "90");
			return after(500);
		}},
		{"media_outside_high_panel", [] {
			wlr_box box = panel_box;
			int low = panel_fill_low;
			if (auto wait = shot_holds("brightness-outside-high", [=](cairo_surface_t *s) {
					return colour_count(s, box, accent_dark) > low * 2; },
					{.poll_ms = 600, .budget_ms = 20000})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("brightness-outside-high");
			int high = colour_count(s, panel_box, accent_dark);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(high > panel_fill_low * 2, std::format("a backlight changed outside shows in "
				"the open panel ({} accent px at 20 %, {} at 90 %)", panel_fill_low, high));
			click_outside_cards();
			return after(500);
		}},
		// A change made while the panel is shut shows as it opens.
		{"media_outside_low_again", [] {
			write_file(shot_dir + "/brightness-state", "20");
			click(indicator_x("brightness"), bar_mid_y());
			return after(700);
		}},
		{"media_outside_low_again_panel", [] {
			if (auto wait = wait_for(panel_layer("brightness") != nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			wlr_box box = panel_box;
			int high_half = panel_fill_low * 2;
			if (auto wait = shot_holds("brightness-outside-low-again", [=](cairo_surface_t *s) {
					return colour_count(s, box, accent_dark) < high_half; },
					{.poll_ms = 600, .budget_ms = 20000})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("brightness-outside-low-again");
			int again = colour_count(s, panel_box, accent_dark);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(again < panel_fill_low * 2, std::format("a panel opened after an outside change "
				"shows it ({} accent px)", again));
			click_outside_cards();
			return after(300);
		}},
	};
}

} // namespace bar
