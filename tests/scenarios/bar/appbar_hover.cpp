// The app bar's hover labels.
#include "scenarios/bar/world.h"

namespace bar {

namespace {

// Nothing drawn in the band of `width` px just outside `box`'s right edge:
// what a component draws stays inside it, so a long title is elided rather
// than run past the card (the same read works for a strip or a chip).
bool nothing_right_of(cairo_surface_t *s, const wlr_box &box, int width) {
	if (s == nullptr) {
		return false;
	}
	int x = box.x + box.width + 1;
	int span = std::min(width, screen_w - x);
	if (span <= 0) {
		return true;
	}
	return bar_runs(s, {x, box.y, span, box.height}).empty();
}

// A foot window of the first app whose shell loop sets its title about twenty
// times a second, as a coding agent's spinner does, and a window of another
// app: the strip then holds the foot entry first and the other one below it.
constexpr const char *title_spinner = "foot -T spin sh -c "
	"'n=0; while :; do printf \"\\033]2;spin %s\\007\" \"$n\"; n=$((n+1)); sleep 0.05; done'";
constexpr const char *other_app_window = "foot --app-id=other -T other sh -c 'exec sleep 600'";

constexpr int label_series = 12; // screenshots of the resting pointer's label
constexpr int label_gap_ms = 60; // between one screenshot and the next
constexpr int held_click_ms = 150; // between a click's press and its release

bool churn_spawned = false; // the step that starts the two windows awaits their map
int label_shots = 0; // screenshots of the series taken so far
int label_missing = 0; // of those read, the ones without the label
std::set<std::string> titles_seen; // the spinner's titles at the reads
bool list_unfolded = false; // the held click on the entry opened its window list

View *spinner_view() {
	for (View *v : server->views) {
		const char *title = v->shell_title();
		if (v->mapped && title != nullptr && std::strncmp(title, "spin", 4) == 0) {
			return v;
		}
	}
	return nullptr;
}

// The entry's name drawn beside it: the chip sits one gap right of the strip,
// level with the entry.
bool label_beside(cairo_surface_t *s, const wlr_box &entry) {
	return s != nullptr
		&& !bar_runs(s, {entry.x + toolbar_button, entry.y, app_bar_flyout_width, toolbar_button}).empty();
}

// The foot entry's window list drawn: its card's flat fill, at the top and at
// the bottom of two rows, far enough right that no label chip reaches it, and
// not the canvas behind it.
bool list_card_drawn(cairo_surface_t *s) {
	int x = app_bar_entry.x + app_bar_entry.width + toolbar_margin + app_bar_flyout_width - 40;
	return pixel_is(s, x, app_bar_entry.y + 4, shell_bg_dark)
		&& pixel_is(s, x, app_bar_entry.y + 2 * settings_row + 16, shell_bg_dark);
}

} // namespace

std::vector<harness::Step> appbar_hover_steps() {
	return {
		themed_window_step("appbar_hover_themed_window"),
		app_windows_step("appbar_hover_several_windows_of_one_app", 2),
		overview_open_step("appbar_hover_overview_open"),
		{"appbar_hover_strip_back_on_the_left", [] {
			LayerSurface *apps = app_bar_layer();
			if (auto wait = wait_for(!((apps == nullptr || !overview_settled(true))), {.poll_ms = 400, .budget_ms = 60000})) {
				return *wait;
			}
			wlr_box strip = apps != nullptr ? app_bar_strip_box(apps->geo) : wlr_box{};
			check(apps != nullptr && strip.x == toolbar_margin,
				std::format("the app bar is back on the left edge (strip {},{} {}x{})",
					strip.x, strip.y, strip.width, strip.height));
			move_to(strip.x + toolbar_button / 2.0, strip.y + toolbar_button / 2.0);
			return after(500);
		}},
		{"appbar_hover_hover_drawn", [] {
			shot("app-bar-hover");
			return after(600);
		}},
		{"appbar_hover_hovered_apps_name_on_a", [] {
			LayerSurface *apps = app_bar_layer();
			wlr_box strip = apps != nullptr ? app_bar_strip_box(apps->geo) : wlr_box{};
			cairo_surface_t *s = load_png("app-bar-hover");
			// The chip sits one gap right of the strip, level with the entry.
			std::vector<Run> runs = s != nullptr ? bar_runs(s,
				{strip.x + toolbar_button, strip.y, app_bar_flyout_width, toolbar_button})
				: std::vector<Run>{};
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			if (auto wait = wait_for(!runs.empty(), {.poll_ms = 600, .budget_ms = 15000})) {
				shot("app-bar-hover");
				return *wait;
			}
			check(!runs.empty(), std::format("hovering an entry shows the app's "
				"name beside it, toward the screen's centre ({} runs)", runs.size()));
			app_bar_target = first_mapped_toplevel();
			app_bar_entry = {strip.x, strip.y, toolbar_button, toolbar_button};
			click(strip.x + toolbar_button / 2.0, strip.y + toolbar_button / 2.0);
			return after(700);
		}},
		{"appbar_hover_several_windows", [] {
			if (app_bar_windows_of(app_bar_target) <= 1) {
				return after(300); // one window: the click already went there
			}
			LayerSurface *flyout = app_bar_flyout_layer();
			if (auto wait = wait_for(flyout != nullptr, {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(flyout != nullptr,
				"the left-edge entry unfolded its windows beside it");
			shot("app-bar-flyout");
			return after(700);
		}},
		{"appbar_hover_nothing_of_the_rows_is", [] {
			auto [x, y] = app_bar_flyout_row(app_bar_entry, app_bar_target);
			wlr_box card{int(x - app_bar_flyout_width / 2), app_bar_entry.y, app_bar_flyout_width,
				std::min(settings_row, screen_h - app_bar_entry.y)};
			cairo_surface_t *s = load_png("app-bar-flyout");
			bool inside = nothing_right_of(s, card, 80);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			if (auto wait = wait_for(inside, {.poll_ms = 700, .budget_ms = 15000})) {
				shot("app-bar-flyout");
				return *wait;
			}
			check(inside, "a window's title is elided inside the card: nothing of "
				"it is drawn past its right edge");
			click(x, y);
			return after(900);
		}},
		{"appbar_hover_click_took_the_view_to", [] {
			Output *output = server->outputs.front().get();
			bool landed = !output->overview.active() && !output->camera.panning()
				&& !output->camera.zooming() && app_bar_target != nullptr
				&& app_bar_target->frame_rect().intersects(output->viewport());
			if (auto wait = wait_for(landed, {.poll_ms = 400, .budget_ms = 60000})) {
				return *wait;
			}
			check(landed, "a click on the left-edge app bar took the view to the "
				"window");
			return after(0);
		}},
		{"appbar_hover_title_changing_window", [] {
			if (!churn_spawned) {
				::spawn(title_spinner); // the compositor's double-forked spawn
				::spawn(other_app_window);
				churn_spawned = true;
			}
			if (auto wait = wait_for(spinner_view() != nullptr && titled("other") != nullptr,
					{.poll_ms = 300, .budget_ms = 30000})) {
				return *wait;
			}
			churn_spawned = false;
			return after(300);
		}},
		{"appbar_hover_sibling_window_closed", [] {
			// The foot entry is left with two windows, one of them the spinner.
			if (auto wait = act_when(titled("sibling") != nullptr, [] { titled("sibling")->close(); })) {
				return *wait;
			}
			if (auto wait = wait_for(titled("sibling") == nullptr, {.poll_ms = 300, .budget_ms = 15000})) {
				return *wait;
			}
			return after(300);
		}},
		overview_open_step("appbar_hover_overview_open_again"),
		{"appbar_hover_pointer_rests_on_an_entry", [] {
			LayerSurface *apps = app_bar_layer();
			wlr_box strip = apps != nullptr ? app_bar_strip_box(apps->geo) : wlr_box{};
			// The foot entry first, the other app's below it.
			bool ready = apps != nullptr && overview_settled(true)
				&& strip.x == toolbar_margin && strip.height == 2 * toolbar_button;
			if (auto wait = wait_for(ready, {.poll_ms = 400, .budget_ms = 60000})) {
				return *wait;
			}
			app_bar_entry = {strip.x, strip.y, toolbar_button, toolbar_button};
			move_to(strip.x + toolbar_button / 2.0, strip.y + toolbar_button / 2.0);
			return after(500);
		}},
		{"appbar_hover_label_beside_the_resting_pointer", [] {
			wlr_box entry = app_bar_entry;
			if (auto wait = shot_holds("app-bar-hover-series",
					[entry](cairo_surface_t *s) { return label_beside(s, entry); },
					{.poll_ms = 400, .budget_ms = 10000})) {
				return *wait;
			}
			return after(0);
		}},
		{"appbar_hover_label_stays_while_titles_change", [] {
			if (label_shots > 0) { // the shot of the last visit has landed
				cairo_surface_t *s = load_png("app-bar-hover-series");
				if (!label_beside(s, app_bar_entry)) {
					label_missing++;
				}
				if (s != nullptr) {
					cairo_surface_destroy(s);
				}
				View *spinner = spinner_view();
				if (spinner != nullptr && spinner->shell_title() != nullptr) {
					titles_seen.insert(spinner->shell_title());
				}
			}
			if (label_shots < label_series) {
				shot("app-bar-hover-series");
				label_shots++;
				return again(label_gap_ms);
			}
			check(titles_seen.size() > label_series / 2, std::format("the window's "
				"title changed during the series ({} different titles read in {} "
				"screenshots)", titles_seen.size(), label_series));
			check(label_missing == 0, std::format("the pointer rests on an entry while a "
				"window's title changes twenty times a second: its name stays beside "
				"it in every screenshot ({} of {} without)", label_missing, label_series));
			return after(0);
		}},
		{"appbar_hover_press_held_on_an_entry", [] {
			button(BTN_LEFT, true);
			return after(held_click_ms);
		}},
		{"appbar_hover_release_after_the_titles_changed", [] {
			button(BTN_LEFT, false);
			return after(0);
		}},
		{"appbar_hover_held_click_unfolded_the_windows", [] {
			if (auto wait = shot_holds("app-bar-held-click", list_card_drawn,
					{.poll_ms = 400, .budget_ms = 4000})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("app-bar-held-click");
			list_unfolded = list_card_drawn(s);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(list_unfolded, "a click on an entry with two windows, its press and "
				"release 150 ms apart while a title changes twenty times a second, "
				"unfolded the list of its windows");
			return after(0);
		}},
		{"appbar_hover_window_list_open_for_a_row", [] {
			if (!list_unfolded) { // so the next step tests the rows alone
				click(app_bar_entry.x + toolbar_button / 2.0,
					app_bar_entry.y + toolbar_button / 2.0);
			}
			return after(700);
		}},
		{"appbar_hover_press_held_on_a_row", [] {
			auto [x, y] = app_bar_flyout_row(app_bar_entry, titled("themed"));
			move_to(x, y);
			button(BTN_LEFT, true);
			return after(held_click_ms);
		}},
		{"appbar_hover_release_on_the_row", [] {
			button(BTN_LEFT, false);
			return after(0);
		}},
		{"appbar_hover_held_click_went_to_the_window", [] {
			Output *output = server->outputs.front().get();
			View *themed = titled("themed");
			bool landed = !output->overview.active() && themed != nullptr
				&& server->focus.focused_view() == themed;
			if (auto wait = wait_for(landed, {.poll_ms = 400, .budget_ms = 8000})) {
				return *wait;
			}
			check(landed, "a click on a row of the window list, its press and release "
				"150 ms apart while a title changes twenty times a second, went to "
				"that window");
			return after(0);
		}},
	};
}

} // namespace bar
