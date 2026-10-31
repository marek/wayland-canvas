// The settings action (Super+I): it opens the settings window in the normal view and in the
// overview, hanging from the top of the screen, and a second press closes it; with a second
// output of scale 2 it opens on the output the pointer is on (docs/intents/shell/settings.md).
#include "scenarios/bar/world.h"

namespace bar {

namespace {

// The second output: its pixels are twice its logical size, a different one from the first
// output's so a card centred on the wrong output's width is told apart.
constexpr int second_width = 1000, second_height = 600;
// Hanging from the top centre the card has the output's width between the two margins.
static_assert(second_width - 2 * toolbar_margin >= settings_panel,
	"the card is the width world.h's rule gives it on the second output too");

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

Output &second_output() {
	return *server->outputs.back();
}

bool on_output(const Output &output, const LayerSurface *layer) {
	return std::ranges::any_of(output.layers, [&](const auto &stack) {
		return std::ranges::any_of(stack, [&](const std::unique_ptr<LayerSurface> &each) {
			return each.get() == layer;
		});
	});
}

// A shot's pixels per layout pixel: grim draws a layout holding an output of scale 2 at that scale.
double shot_scale(cairo_surface_t *shot) {
	int right = 0;
	for (const std::unique_ptr<Output> &output : server->outputs) {
		right = std::max(right, output->lx + output->width);
	}
	return double(cairo_image_surface_get_width(shot)) / right;
}

// Whether the pixel at the layout point is the card's fill.
bool card_at(cairo_surface_t *shot, int x, int y) {
	double scale = shot_scale(shot);
	return pixel_is(shot, int(x * scale), int(y * scale), shell_bg_dark);
}

// Whether the card spans `half` either side of `centre`, to the margin of error the edges are
// read with.
bool card_centred_on(cairo_surface_t *shot, int centre, int y, int half) {
	return card_at(shot, centre - half + 3, y) && !card_at(shot, centre - half - 3, y)
		&& card_at(shot, centre + half - 3, y) && !card_at(shot, centre + half + 3, y);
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
			int half = settings_panel / 2;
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
		{"settings_key_second_output", [] {
			check(harness::add_output(2 * second_width, 2 * second_height) != nullptr,
				"a second output was added");
			return after(800);
		}},
		{"settings_key_second_output_scaled", [] {
			if (auto wait = wait_for(server->outputs.size() >= 2, {.poll_ms = 100, .budget_ms = 15000})) {
				return *wait;
			}
			harness::set_output_scale(second_output(), 2);
			return after(800);
		}},
		{"settings_key_second_output_barred", [] {
			if (auto wait = wait_for(bar_layer_count() >= 2, {.poll_ms = 200, .budget_ms = 30000})) {
				return *wait;
			}
			Output &second = second_output();
			check(second.width == second_width && second.height == second_height,
				"scale 2 halves the second output's size in the layout");
			// The pointer is on the second output when the key is pressed.
			move_to(second.lx + second.width / 2.0, second.ly + 300);
			return after(1500); // its settings anchor is made and told to the shell
		}},
		{"settings_key_second_press", [] {
			check(panel_layer("settings") == nullptr, "the settings window is shut before the key");
			super_i();
			return after(700);
		}},
		{"settings_key_second_opened", [] {
			if (auto wait = wait_for(panel_layer("settings") != nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			LayerSurface *panel = panel_layer("settings");
			check(panel != nullptr && on_output(second_output(), panel),
				"Super+I opened the settings window on the output the pointer is on");
			Output &second = second_output();
			int centre = second.lx + second.width / 2;
			if (auto wait = shot_holds("settings-key-second", [&](cairo_surface_t *shot) {
					return card_at(shot, centre, second.ly + 80);
				})) {
				return *wait;
			}
			cairo_surface_t *shot = load_png("settings-key-second");
			check(shot != nullptr && card_centred_on(shot, centre, second.ly + 80, settings_panel / 2),
				"the card hangs centred on the second output, at its scale and place in the layout");
			// Off the canvas grid's lines, which are near the card's fill.
			check(shot != nullptr && !card_at(shot, screen_w / 2 + 50, 80)
					&& !card_at(shot, screen_w / 2 + 100, 80),
				"and not under the first output's centre");
			cairo_surface_destroy(shot);
			super_i();
			return after(700);
		}},
		{"settings_key_second_closed", [] {
			if (auto wait = wait_for(panel_layer("settings") == nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(panel_layer("settings") == nullptr, "a second Super+I closed it on the second output");
			wlr_output_destroy(second_output().wlr);
			return after(800);
		}},
		{"settings_key_second_output_gone", [] {
			if (auto wait = wait_for(server->outputs.size() == 1 && bar_layer_count() == 1,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(server->outputs.size() == 1, "the second output is gone");
			return after(0);
		}},
	};
}

} // namespace bar
