// The app bar in the overview: its strip, its entries, a flyout of an app's windows, and
// the icon a window set for itself on its entry.
#include "core/config.h"
#include "harness/child.h"
#include "scenarios/bar/world.h"

namespace bar {

namespace {

constexpr uint32_t own_icon = 0xffe0a020; // the icon-client window's buffer, 0xAARRGGBB

harness::Child icon_window; // a window that sets its own icon (tests/clients/icon-client.c)

// Whether two pixels differ by no more than a channel's rounding.
bool same_colour(uint32_t a, uint32_t b) {
	for (int shift : {0, 8, 16}) {
		if (std::abs(static_cast<int>((a >> shift) & 0xff) - static_cast<int>((b >> shift) & 0xff)) > 2) {
			return false;
		}
	}
	return true;
}

// The row of `target`'s app in the app bar: one entry per app, in the order its first window
// opened, and a window with no app id on its own; -1 when it is not there.
int app_row_of(const View *target) {
	std::vector<std::string> keys;
	for (const std::unique_ptr<View> &view : server->toplevels) {
		if (!view->mapped) {
			continue;
		}
		const char *app_id = view->shell_app_id();
		std::string key = app_id != nullptr && *app_id != '\0' ? std::string(app_id)
			: std::format("window {}", static_cast<const void *>(view.get()));
		auto at = std::ranges::find(keys, key);
		if (at == keys.end()) {
			keys.push_back(key);
			at = keys.end() - 1;
		}
		if (view.get() == target) {
			return static_cast<int>(at - keys.begin());
		}
	}
	return -1;
}

} // namespace

std::vector<harness::Step> appbar_steps() {
	return {
		themed_window_step("appbar_themed_window"),
		{"appbar_window_with_its_own_icon", [] {
			act_when(true, [] {
				check(icon_window.start_client("CANVAS_ICON_CLIENT", {"--app-id=iconapp",
					"--icon-buffer=32:1:e0a020"}), "a window that sets its own icon started");
			});
			if (auto wait = wait_for(titled("icon-window") != nullptr,
					{.poll_ms = 300, .budget_ms = 30000})) {
				return *wait;
			}
			return after(300);
		}},
		{"appbar_both_strips_on_one_edge", [] {
			// both strips on the right edge, so they make one
			// (docs/intents/shell/app-bar.md)
			check(set_toolbar_position("right") && set_app_bar_position("right"),
				"the toolbar and the app bar put on one edge in shell.json");
			return after(900); // the reload the edits trigger takes its time
		}},
		{"appbar_into_the_overview_where_both", [] {
			chord(KEY_TAB, mods::super);
			return after(600);
		}},
		{"appbar_one_strip", [] {
			LayerSurface *toolbar = toolbar_layer();
			LayerSurface *apps = app_bar_layer();
			bool ready = overview_settled(true) && toolbar != nullptr && apps != nullptr
				&& toolbar_on_edge("right");
			if (auto wait = wait_for(ready, {.poll_ms = 400, .budget_ms = 60000})) {
				return *wait;
			}
			wlr_box strip = toolbar != nullptr ? toolbar_strip_box(toolbar->geo) : wlr_box{};
			wlr_box app_strip = apps != nullptr ? app_bar_strip_box(apps->geo) : wlr_box{};
			check(toolbar != nullptr && apps != nullptr,
				"both strips mapped on the shared edge");
			check(app_strip.x == strip.x,
				std::format("the apps sit in the same column as the buttons"
					" ({} and {})", app_strip.x, strip.x));
			check(app_strip.y == strip.y + strip.height + strip_separator,
				std::format("the apps come last, a separator's gap after the"
					" buttons ({} after {}+{})", app_strip.y, strip.y, strip.height));
			check(toolbar_centred(strip), "the pair is centred along the edge as one");
			shot("app-bar-shared-edge");
			return after(500);
		}},
		{"appbar_entry_shows_the_windows_own_icon", [] {
			LayerSurface *apps = app_bar_layer();
			int row = app_row_of(titled("icon-window"));
			wlr_box app_strip = apps != nullptr ? app_bar_strip_box(apps->geo) : wlr_box{};
			int x = app_strip.x + toolbar_button / 2;
			int y = app_strip.y + row * toolbar_button + toolbar_button / 2;
			bool placed = apps != nullptr && row >= 0;
			if (auto wait = harness::shot_until("app-bar-icon", [placed, x, y](const harness::Image &screen) {
					return placed && x < screen.width() && y < screen.height()
						&& same_colour(screen.pixel(x, y), own_icon); },
					{.poll_ms = 400, .budget_ms = 30000})) {
				return *wait;
			}
			std::optional<harness::Image> screen = harness::read_shot("app-bar-icon");
			check(placed && screen.has_value() && x < screen->width() && y < screen->height()
					&& same_colour(screen->pixel(x, y), own_icon),
				"the app's entry shows the icon its window set for itself");
			bool shown = placed && screen.has_value() && x < screen->width() && y < screen->height();
			int wide = shown ? screen->run_through(x, y, own_icon, true) : 0;
			int high = shown ? screen->run_through(x, y, own_icon, false) : 0;
			check(wide >= config::app_bar_icon - 2 && wide <= config::app_bar_icon
					&& high >= config::app_bar_icon - 2 && high <= config::app_bar_icon,
				std::format("at the app bar's icon size the compositor advertises, {} px ({} x {})",
					config::app_bar_icon, wide, high));
			icon_window.stop();
			return after(500);
		}},
		{"appbar_click_on_an_apps_entry", [] {
			LayerSurface *apps = app_bar_layer();
			wlr_box app_strip = apps != nullptr ? app_bar_strip_box(apps->geo) : wlr_box{};
			app_bar_target = nullptr;
			for (const std::unique_ptr<View> &view : server->toplevels) {
				if (view->mapped) {
					app_bar_target = view.get(); // the first app's entry, the topmost row
					break;
				}
			}
			check(apps != nullptr && app_bar_target != nullptr,
				"an app bar entry to click, and the window it stands for");
			if (apps != nullptr) {
				app_bar_entry = {app_strip.x, app_strip.y, toolbar_button,
					toolbar_button};
				click(app_strip.x + toolbar_button / 2.0,
					app_strip.y + toolbar_button / 2.0);
			}
			return after(700);
		}},
		{"appbar_app_with_several_windows_unfolds", [] {
			int windows = app_bar_windows_of(app_bar_target);
			if (windows <= 1) {
				return after(100); // one window: the click already went there
			}
			LayerSurface *flyout = app_bar_flyout_layer();
			if (auto wait = wait_for(flyout != nullptr, {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(flyout != nullptr, std::format("an app with {} windows unfolded "
				"them beside its entry", windows));
			auto [x, y] = app_bar_flyout_row(app_bar_entry, app_bar_target);
			click(x, y);
			return after(900);
		}},
		{"appbar_overview_left_the_view_on", [] {
			Output *output = server->outputs.front().get();
			bool landed = !output->overview.active() && !output->camera.panning()
				&& !output->camera.zooming() && app_bar_target != nullptr
				&& app_bar_target->frame_rect().intersects(output->viewport());
			if (auto wait = wait_for(landed, {.poll_ms = 400, .budget_ms = 60000})) {
				return *wait;
			}
			check(landed, "clicking an app left the overview and put its window "
				"on the screen");
			check(server->focus.focused_view() == app_bar_target,
				"and focused it");
			check(set_app_bar_enabled(false), "appbar.enabled: false written");
			return after(900);
		}},
		{"appbar_back_to_the_overview_with", [] {
			chord(KEY_TAB, mods::super);
			return after(600);
		}},
		{"appbar_toolbar_alone_centred_again", [] {
			LayerSurface *toolbar = toolbar_layer();
			bool ready = overview_settled(true) && toolbar != nullptr
				&& app_bar_layer() == nullptr;
			if (auto wait = wait_for(ready, {.poll_ms = 400, .budget_ms = 60000})) {
				return *wait;
			}
			wlr_box strip = toolbar != nullptr ? toolbar_strip_box(toolbar->geo) : wlr_box{};
			check(app_bar_layer() == nullptr,
				"switched off, the app bar shows on no screen");
			check(toolbar != nullptr && toolbar_centred(strip),
				"the toolbar is centred on its own again");
			return after(0);
		}},
	};
}

} // namespace bar
