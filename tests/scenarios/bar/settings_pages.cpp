// A plugin's own pages in the settings window: their tabs after Input in the pages' order, each page
// made with its own plugin's api and again when its tab comes back, the plugins whose page cannot be
// let in or cannot be made, and a row of tabs too wide for the output.
#include "scenarios/bar/world.h"

namespace bar {

namespace {

// The window's tabs with the fixtures in: the eight of the card as it opens (Shortcuts to Input,
// Remote, Plugins) and the fixtures' three pages. The pages follow their `order`, then their global
// name (docs/intents/shell/settings.md): Other (order -1), Fixture (0, canvas.pages/page), Remote
// (0, canvas.remote/remote), Unmade (1), then Plugins.
constexpr int pages_tabs = settings_tabs + 3;
constexpr int pages_other_tab = settings_input_tab + 1;
constexpr int pages_tab = pages_other_tab + 1;
constexpr int pages_unmade_tab = pages_tab + 2;
constexpr int pages_plugins_tab = pages_unmade_tab + 1;
static_assert(pages_plugins_tab == pages_tabs - 1);

// The crowd's pages (order 2, after Unmade) take the row past the room the output leaves the card.
constexpr int crowd_pages = 8;
constexpr int crowd_tabs = pages_tabs + crowd_pages;
static_assert(crowd_tabs * settings_tab_w + 2 * settings_pad > settings_room);

// The Fixture page's two rows, the manifest's name and the colour swatch, and the Other page's
// one tall swatch: their heights differ, so the card follows the page it holds.
constexpr int pages_column = 2 * settings_row + settings_gap;
constexpr int pages_other_column = 2 * settings_row;
constexpr uint32_t pages_swatch = 0xe0af68ff;
constexpr uint32_t pages_other_swatch = 0x9ece6aff;

// The card as it opens on the Shortcuts tab: tall enough to be clamped to the output's top, as
// every settings phase finds it.
constexpr int pages_open_card_y = 8;

// The Fixture plugin's name, so long that no other plugin's (the longest built-in one is fifteen
// characters) draws as wide. The UI's font is monospace, so the first row's ink is as many
// characters wide as the name has, and each is some 7 px.
constexpr std::string_view pages_name = "Pages fixture: a plugin with two settings pages";
constexpr double pages_char_min = 6.0;
constexpr double pages_char_max = 8.5;

int pages_strip_height = 0;        // the toolbar strip's height before the fixtures land
std::string pages_config_before;   // shell.json as the phase found it, restored at the end

// The fixture plugins live in roots of their own that the config names, so one write of shell.json
// makes the shell see them at once.
std::string pages_root() {
	return shot_dir + "/xdg/staged-pages";
}

std::string crowd_root() {
	return shot_dir + "/xdg/staged-crowd";
}

// canvas.pages' own storage directory, which its page reads the swatch from.
std::string pages_storage() {
	return shot_dir + "/xdg/state/wayland-canvas/plugins/canvas.pages";
}

// The page that needs both things its own api gives: the manifest's name and a colour its own
// storage holds. Another plugin's api has neither.
constexpr std::string_view pages_good_qml = R"(import QtQuick
import WaylandCanvas.Ui

Column {
	id: root

	required property var api
	required property real maxHeight

	property string swatch: ""

	// The storage is read when the page is made, never in a binding: a read moves the file the
	// storage's reader points at, and a binding on it would loop. Each making of the page counts
	// itself, so a page made twice for one choosing shows.
	Component.onCompleted: {
		swatch = api.storage.readText("swatch").trim()
		var count = parseInt(api.storage.readText("made")) || 0
		api.storage.writeText("made", String(count + 1))
	}

	spacing: UiTheme.panelSpacing

	PanelText {
		width: parent.width
		height: UiTheme.rowHeight
		verticalAlignment: Text.AlignVCenter
		text: root.api.plugin.manifest.name
	}

	Rectangle {
		width: parent.width
		height: UiTheme.rowHeight
		color: root.swatch !== "" ? root.swatch : "transparent"
	}
}
)";

// A second page of the same plugin: one swatch of its own colour, a different height.
constexpr std::string_view pages_other_qml = R"(import QtQuick
import WaylandCanvas.Ui

Rectangle {
	required property var api
	required property real maxHeight

	implicitHeight: 2 * UiTheme.rowHeight
	color: "#9ece6a"
}
)";

// A page that would show if it were let in: it takes the two properties the window gives.
constexpr std::string_view pages_plain_qml = R"(import QtQuick

Item {
	required property var api
	required property real maxHeight

	implicitHeight: 40
}
)";

// A page that compiles and cannot be made: the window gives it `api` and `maxHeight` and nothing
// else.
constexpr std::string_view pages_unmade_qml = R"(import QtQuick

Item {
	required property var api
	required property real maxHeight
	required property string nobodyGivesThis

	implicitHeight: 40
}
)";

constexpr std::string_view pages_ping_qml = R"(import QtQuick

Item {
	property var api: null

	function run(args) {
	}
}
)";

constexpr std::string_view pages_broken_qml = R"(import QtQuick

Column {
	this is not QML
}
)";

// The pieces a plugin that is skipped whole would also have contributed: its pages' sibling, a
// toolbar button and an action, all valid, so they show only if the plugin was let in.
constexpr std::string_view pages_ghost = R"(
		"toolbarButtons": [
			{"id": "ghost", "icon": "G", "label": "Ghost", "action": "ping", "order": 0}
		],
		"actions": [
			{"id": "ping", "entry": "Ping.qml"}
		])";

// One plugin: its manifest with `contributes` as given, and the files beside it.
void pages_plant(const std::string &root, std::string_view id, std::string_view name,
	std::string_view contributes,
	std::initializer_list<std::pair<std::string_view, std::string_view>> files) {
	std::string dir = root + "/" + std::string(id);
	mkdir_p(dir);
	write_file(dir + "/plugin.json", std::format(R"({{
	"id": "{}",
	"name": "{}",
	"version": "1.0.0",
	"apiVersion": 1,
	"contributes": {{{}
	}}
}}
)", id, name, contributes));
	for (const auto &[file, text] : files) {
		write_file(dir + "/" + std::string(file), text);
	}
}

void pages_plant_fixtures() {
	harness::fresh_dir(pages_root());
	mkdir_p(pages_storage());
	write_file(pages_storage() + "/swatch", "#e0af68\n");
	write_file(pages_storage() + "/made", "0");
	// Two pages, the one with the lower order declared second, so only the order puts it first.
	pages_plant(pages_root(), "canvas.pages", pages_name, R"(
		"settingsPages": [
			{"id": "page", "entry": "Page.qml", "label": "Fixture", "order": 0},
			{"id": "other", "entry": "Other.qml", "label": "Other", "order": -1}
		])", {{"Page.qml", pages_good_qml}, {"Other.qml", pages_other_qml}});
	// A page that does not compile; its sibling page, its toolbar button and its action are all
	// valid and must stay out too.
	pages_plant(pages_root(), "canvas.nopage", "Nopage fixture",
		std::string(R"(
		"settingsPages": [
			{"id": "broken", "entry": "Broken.qml", "label": "Broken", "order": 0},
			{"id": "sibling", "entry": "Plain.qml", "label": "Sibling", "order": 1}
		],)") + std::string(pages_ghost),
		{{"Broken.qml", pages_broken_qml}, {"Plain.qml", pages_plain_qml},
			{"Ping.qml", pages_ping_qml}});
	// A page without a label, after one that has: the plugin is skipped whole, the labelled page
	// with it.
	pages_plant(pages_root(), "canvas.nolabel", "Nolabel fixture",
		std::string(R"(
		"settingsPages": [
			{"id": "labelled", "entry": "Plain.qml", "label": "Labelled", "order": 0},
			{"id": "unlabelled", "entry": "Plain.qml", "order": 1}
		],)") + std::string(pages_ghost),
		{{"Plain.qml", pages_plain_qml}, {"Ping.qml", pages_ping_qml}});
	// A page that compiles and cannot be made: its tab is there and empty.
	pages_plant(pages_root(), "canvas.unmade", "Unmade fixture", R"(
		"settingsPages": [
			{"id": "page", "entry": "Unmade.qml", "label": "Unmade", "order": 1}
		])", {{"Unmade.qml", pages_unmade_qml}});
}

// More page tabs than a row of the output can hold at their full share.
void pages_plant_crowd() {
	harness::fresh_dir(crowd_root());
	std::string pages;
	for (int n = 1; n <= crowd_pages; n++) {
		pages += std::format(R"({}
			{{"id": "p{}", "entry": "Plain.qml", "label": "Crowded page {}", "order": 2}})",
			n > 1 ? "," : "", n, n);
	}
	pages_plant(crowd_root(), "canvas.crowd", "Crowd fixture",
		std::format("\n\t\t\"settingsPages\": [{}\n\t\t]", pages), {{"Plain.qml", pages_plain_qml}});
}

// shell.json as it stands with pluginPaths naming `roots`.
std::string pages_config_naming(const std::string &before, std::initializer_list<std::string> roots) {
	JsonParser *parser = json_parser_new();
	bool kept = !before.empty()
		&& json_parser_load_from_data(parser, before.c_str(), -1, nullptr)
		&& json_node_get_node_type(json_parser_get_root(parser)) == JSON_NODE_OBJECT;
	if (!kept) {
		json_parser_load_from_data(parser, "{}", -1, nullptr);
	}
	JsonArray *paths = json_array_new();
	for (const std::string &root : roots) {
		json_array_add_string_element(paths, root.c_str());
	}
	json_object_set_array_member(
		json_node_get_object(json_parser_get_root(parser)), "pluginPaths", paths);
	JsonGenerator *generator = json_generator_new();
	json_generator_set_root(generator, json_parser_get_root(parser));
	gchar *text = json_generator_to_data(generator, nullptr);
	std::string out = text;
	g_free(text);
	g_object_unref(generator);
	g_object_unref(parser);
	return out;
}

// The card with a page of `column` px chosen: it sits where the gear's level puts it, not at the
// top of the output.
int pages_card_y(int column) {
	return settings_card_top(settings_card_height(column), settings_gear_y);
}

int pages_content_top(int card_y) {
	return card_y + settings_pad + settings_tabs_h + settings_gap;
}

// The label columns of the page's rows: everything left of where a control would sit, in the card
// as wide as its eleven tabs need.
constexpr int pages_label_w = settings_label_width(pages_tabs);

void pages_click_tab(int tab, int tabs, int card_y) {
	auto [tx, ty] = settings_tab_point(tab, card_y, tabs);
	click(tx, ty);
}

// A shot of the card with one page chosen, read once.
struct PageShot {
	int chosen = -1;      // the tab shown chosen
	bool one_row = false; // every label inside its own share
	bool swatch = false;  // the page's swatch, in its colour
	double ink = 0;       // the width of the first row's text
};

// `swatch_y` is the swatch's centre from the content's top.
PageShot pages_read(const char *shot, int tabs, int card_y, int swatch_y, uint32_t colour) {
	PageShot out;
	cairo_surface_t *s = load_png(shot);
	if (s == nullptr) {
		return out;
	}
	int content = pages_content_top(card_y);
	out.chosen = settings_chosen_tab(s, card_y, tabs);
	out.one_row = settings_tab_labels_within_cells(s, card_y, tabs);
	out.swatch = pixel_is(s, settings_card_x + settings_pad + 40, content + swatch_y, colour);
	std::vector<Run> runs = bar_runs(s,
		{settings_card_x + settings_pad, content, pages_label_w, settings_row});
	out.ink = runs.empty() ? 0 : runs.back().x1 - runs.front().x0;
	cairo_surface_destroy(s);
	return out;
}

constexpr int pages_fixture_swatch_y = settings_row + settings_gap + settings_row / 2;
constexpr int pages_other_swatch_y = settings_row;

std::function<bool(cairo_surface_t *)> pages_show(int tab, int card_y, int swatch_y, uint32_t colour) {
	return [=](cairo_surface_t *s) {
		return settings_chosen_tab(s, card_y, pages_tabs) == tab
			&& pixel_is(s, settings_card_x + settings_pad + 40,
				pages_content_top(card_y) + swatch_y, colour);
	};
}

// How many times the Fixture page has been made: its component counts itself in its own storage.
int pages_made() {
	return std::atoi(harness::read_text(pages_storage() + "/made").c_str());
}

// The Fixture page as the card shows it, made `made` times so far: the manifest's name drawn at
// the width of its characters, and the colour its own storage holds.
void pages_check_fixture(const PageShot &shot, std::string_view when, int made) {
	check(pages_made() == made, std::format("{}: the page was made {} time(s), once for each time "
		"its tab was chosen (found {})", when, made, pages_made()));
	check(shot.chosen == pages_tab, std::format("{}: the Fixture tab is the one chosen, in place {}",
		when, pages_tab));
	check(shot.one_row, std::format("{}: the tab row stays one row ({} labels, each inside its "
		"share)", when, pages_tabs));
	check(shot.ink >= pages_char_min * pages_name.size()
			&& shot.ink <= std::min<double>(pages_char_max * pages_name.size(), pages_label_w),
		std::format("{}: the first row draws the manifest's name from its own api: {} characters "
			"across {:.0f} px, where {:.0f} to {:.0f} px are expected and another plugin's name "
			"is at most 15 characters", when, pages_name.size(), shot.ink,
			pages_char_min * pages_name.size(), pages_char_max * pages_name.size()));
	check(shot.swatch, std::format("{}: the swatch is the colour its own storage holds (#e0af68): "
		"the page was made with its own plugin's api", when));
}

} // namespace

std::vector<harness::Step> settings_pages_steps() {
	return {
		overview_open_step("settings_pages_overview_open"),
		{"settings_pages_fixtures_handed_to_the_shell", [] {
			LayerSurface *toolbar = toolbar_layer();
			pages_strip_height = toolbar != nullptr ? toolbar_strip_box(toolbar->geo).height : 0;
			check(pages_strip_height > 0, "the toolbar strip is up before the fixtures land");
			// A world without a shell.json starts from an empty object, which
			// is the same config to the shell.
			pages_config_before = harness::read_text(shell_config);
			if (pages_config_before.empty()) {
				pages_config_before = "{}\n";
			}
			pages_plant_fixtures();
			watch_remember_bar();
			replace_file(shell_config, pages_config_naming(pages_config_before, {pages_root()}));
			return after(300);
		}},
		{"settings_pages_shell_reloaded_with_them", [] {
			if (auto wait = wait_for(shell_reloaded(), {.poll_ms = 300, .budget_ms = 90000})) {
				return *wait;
			}
			return after(500);
		}},
		overview_open_step("settings_pages_overview_after_reload"),
		{"settings_pages_skipped_plugins_said_why", [] {
			// A plugin that loads whole or not at all is skipped with a line naming it and why.
			std::string log = shell_log();
			bool unlabelled = log.find("canvas.nolabel: settings page unlabelled has no label")
				!= std::string::npos;
			bool broken = log.find("canvas.nopage: Broken.qml") != std::string::npos;
			if (auto wait = wait_for(unlabelled && broken, {.poll_ms = 400, .budget_ms = 15000})) {
				return *wait;
			}
			check(unlabelled, "the shell logged that canvas.nolabel was skipped for a page "
				"without a label");
			check(broken, "the shell logged that canvas.nopage was skipped for the page that "
				"did not compile");
			return after(100);
		}},
		{"settings_pages_gear_clicked", [] {
			LayerSurface *toolbar = toolbar_layer();
			int height = toolbar != nullptr ? toolbar_strip_box(toolbar->geo).height : 0;
			// The broken plugin's toolbar button is valid on its own: it is
			// absent only because its plugin was skipped whole, and so is the
			// button of the plugin whose page has no label.
			check(height == pages_strip_height, std::format("the toolbar strip is as tall as it was "
				"({} px, was {}): the plugins whose page did not compile or has no label added "
				"no button", height, pages_strip_height));
			settings_gear_y = toolbar_gear_centre();
			settings_card_x = settings_card_left(false, pages_tabs);
			click(strip_left + toolbar_button / 2.0, settings_gear_y);
			return after(600);
		}},
		{"settings_pages_card_opens_on_shortcuts", [] {
			if (auto wait = wait_for(panel_layer("settings") != nullptr, {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(panel_layer("settings") != nullptr, "the gear opened the settings panel");
			if (auto wait = shot_holds("settings-pages-open", [](cairo_surface_t *s) {
					return settings_chosen_tab(s, pages_open_card_y, pages_tabs) == 0;
				})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("settings-pages-open");
			int chosen = s != nullptr ? settings_chosen_tab(s, pages_open_card_y, pages_tabs) : -1;
			bool one_row = s != nullptr
				&& settings_tab_labels_within_cells(s, pages_open_card_y, pages_tabs);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(chosen == 0, std::format("the card opens on Shortcuts, in a row of {} tabs: "
				"the eight and the fixtures' three, none of the skipped plugins'", pages_tabs));
			check(one_row, std::format("the added tabs share the one row with the rest: every one of "
				"the {} labels stays inside its own {:.0f} px share", pages_tabs,
				settings_tab_share(pages_tabs)));
			pages_click_tab(pages_tab, pages_tabs, pages_open_card_y);
			return after(700);
		}},
		{"settings_pages_page_shows_its_own_api", [] {
			int card_y = pages_card_y(pages_column);
			if (auto wait = shot_holds("settings-pages-page",
					pages_show(pages_tab, card_y, pages_fixture_swatch_y, pages_swatch))) {
				return *wait;
			}
			pages_check_fixture(pages_read("settings-pages-page", pages_tabs, card_y,
				pages_fixture_swatch_y, pages_swatch), "the Fixture tab", 1);
			// The tab before it is the page with the lower order, declared after it.
			pages_click_tab(pages_other_tab, pages_tabs, card_y);
			return after(700);
		}},
		{"settings_pages_other_page_in_its_place", [] {
			int card_y = pages_card_y(pages_other_column);
			if (auto wait = shot_holds("settings-pages-other",
					pages_show(pages_other_tab, card_y, pages_other_swatch_y, pages_other_swatch))) {
				return *wait;
			}
			PageShot shot = pages_read("settings-pages-other", pages_tabs, card_y,
				pages_other_swatch_y, pages_other_swatch);
			check(shot.chosen == pages_other_tab, std::format("the Other tab, whose order -1 puts it "
				"before Fixture's 0 though it is declared after it, is the one chosen in place {}",
				pages_other_tab));
			check(shot.swatch, "the loader that held the Fixture page now holds Other's: its swatch "
				"is the colour of its own (#9ece6a), not Fixture's");
			check(shot.one_row, "the tab row stays one row with Other chosen");
			// Back to the Fixture page: the card follows its height again.
			pages_click_tab(pages_tab, pages_tabs, card_y);
			return after(700);
		}},
		{"settings_pages_fixture_page_again", [] {
			int card_y = pages_card_y(pages_column);
			if (auto wait = shot_holds("settings-pages-page-again",
					pages_show(pages_tab, card_y, pages_fixture_swatch_y, pages_swatch))) {
				return *wait;
			}
			pages_check_fixture(pages_read("settings-pages-page-again", pages_tabs, card_y,
				pages_fixture_swatch_y, pages_swatch), "the Fixture tab chosen again", 2);
			pages_click_tab(pages_unmade_tab, pages_tabs, card_y);
			return after(700);
		}},
		{"settings_pages_unmade_page_empty_and_logged", [] {
			// An empty page leaves the card as tall as the tabs, the separator and the footer.
			int card_y = pages_card_y(0);
			if (auto wait = shot_holds("settings-pages-unmade", [&](cairo_surface_t *s) {
					return settings_chosen_tab(s, card_y, pages_tabs) == pages_unmade_tab;
				})) {
				return *wait;
			}
			bool logged = shell_log().find("[plugins] settings page canvas.unmade/page "
				"did not instantiate") != std::string::npos;
			if (auto wait = wait_for(logged, {.poll_ms = 400, .budget_ms = 15000})) {
				return *wait;
			}
			PageShot shot = pages_read("settings-pages-unmade", pages_tabs, card_y, 0, 0);
			check(shot.chosen == pages_unmade_tab, std::format("the page that cannot be made has "
				"its tab, in place {}, and the card is as tall as an empty page makes it",
				pages_unmade_tab));
			check(shot.one_row, "the tab row stays one row with the empty tab chosen");
			check(logged, "the shell logged that settings page canvas.unmade/page did not "
				"instantiate");
			// The other tabs are not affected: Other still shows.
			pages_click_tab(pages_other_tab, pages_tabs, card_y);
			return after(700);
		}},
		{"settings_pages_other_page_after_the_unmade_one", [] {
			int card_y = pages_card_y(pages_other_column);
			if (auto wait = shot_holds("settings-pages-other-again",
					pages_show(pages_other_tab, card_y, pages_other_swatch_y, pages_other_swatch))) {
				return *wait;
			}
			PageShot shot = pages_read("settings-pages-other-again", pages_tabs, card_y,
				pages_other_swatch_y, pages_other_swatch);
			check(shot.chosen == pages_other_tab && shot.swatch, "a page that was made after the "
				"one that could not be shows its own colour: the empty tab left nothing behind");
			pages_click_tab(pages_plugins_tab, pages_tabs, card_y);
			return after(700);
		}},
		{"settings_pages_plugins_tab_still_after_it", [] {
			int card_y = settings_card_top(settings_card_height(settings_plugins_column()),
				settings_gear_y);
			int first_top = card_y + settings_pad + settings_tabs_h + settings_gap
				+ settings_header + settings_gap;
			// The Popups group's second row: the urgent-popups switch, on by default.
			double switch_y = first_top + settings_choice + settings_gap + settings_choice / 2.0;
			if (auto wait = shot_holds("settings-pages-plugins", [&](cairo_surface_t *s) {
					return settings_chosen_tab(s, card_y, pages_tabs) == pages_plugins_tab
						&& settings_switch_is(s, switch_y, true, pages_tabs);
				})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("settings-pages-plugins");
			int chosen = s != nullptr ? settings_chosen_tab(s, card_y, pages_tabs) : -1;
			bool on = s != nullptr && settings_switch_is(s, switch_y, true, pages_tabs);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(chosen == pages_plugins_tab, std::format("Plugins is the last tab, after the pages' "
				"and Remote's, place {}: the skipped plugins' pages added no tab", pages_plugins_tab));
			check(on, "the Plugins page shows the notification plugin's declared switch");
			tap(KEY_ESC); // the settings panel closes; the overview stays
			return after(600);
		}},
		{"settings_pages_crowd_handed_to_the_shell", [] {
			// Eight more pages than a card beside the strip can hold at full shares.
			pages_plant_crowd();
			watch_remember_bar();
			replace_file(shell_config,
				pages_config_naming(pages_config_before, {pages_root(), crowd_root()}));
			return after(300);
		}},
		{"settings_pages_shell_reloaded_with_the_crowd", [] {
			if (auto wait = wait_for(shell_reloaded(), {.poll_ms = 300, .budget_ms = 90000})) {
				return *wait;
			}
			return after(500);
		}},
		overview_open_step("settings_pages_overview_after_crowd"),
		{"settings_pages_gear_clicked_with_the_crowd", [] {
			settings_gear_y = toolbar_gear_centre();
			settings_card_x = settings_card_left(false, crowd_tabs);
			click(strip_left + toolbar_button / 2.0, settings_gear_y);
			return after(600);
		}},
		{"settings_pages_crowded_card_stays_beside_the_strip", [] {
			if (auto wait = wait_for(panel_layer("settings") != nullptr, {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			if (auto wait = shot_holds("settings-pages-crowd", [](cairo_surface_t *s) {
					return settings_chosen_tab(s, pages_open_card_y, crowd_tabs) == 0;
				})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("settings-pages-crowd");
			int chosen = s != nullptr ? settings_chosen_tab(s, pages_open_card_y, crowd_tabs) : -1;
			bool one_row = s != nullptr
				&& settings_tab_labels_within_cells(s, pages_open_card_y, crowd_tabs);
			auto [left, right] = s != nullptr ? settings_card_span(s, pages_open_card_y)
				: std::pair{-1, -1};
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(chosen == 0, std::format("the card opens on Shortcuts, in a row of {} tabs whose "
				"shares narrowed to {:.0f} px each", crowd_tabs, settings_tab_share(crowd_tabs)));
			check(one_row, std::format("every one of the {} labels, a long one elided, stays inside "
				"its own share of the narrowed row", crowd_tabs));
			check(left >= toolbar_margin && right <= strip_left - beside_gap,
				std::format("the card keeps clear of the toolbar's strip: it spans {} to {} px of "
					"the output, between the margin ({}) and the strip's gap ({})", left, right,
					toolbar_margin, strip_left - beside_gap));
			check(std::abs(left - settings_card_x) <= 1
					&& std::abs(right - settings_card_x - settings_panel_width(crowd_tabs)) <= 1,
				std::format("the card is as wide as the room the output leaves it ({} px), not as "
					"wide as {} tabs at {} px would make it ({} px)", settings_room, crowd_tabs,
					settings_tab_w, crowd_tabs * settings_tab_w + 2 * settings_pad));
			// A narrowed tab still takes its click: the last one is Plugins.
			pages_click_tab(crowd_tabs - 1, crowd_tabs, pages_open_card_y);
			return after(700);
		}},
		{"settings_pages_crowded_plugins_tab_chosen", [] {
			int card_y = settings_card_top(settings_card_height(settings_plugins_column()),
				settings_gear_y);
			int first_top = card_y + settings_pad + settings_tabs_h + settings_gap
				+ settings_header + settings_gap;
			double switch_y = first_top + settings_choice + settings_gap + settings_choice / 2.0;
			if (auto wait = shot_holds("settings-pages-crowd-plugins", [&](cairo_surface_t *s) {
					return settings_chosen_tab(s, card_y, crowd_tabs) == crowd_tabs - 1
						&& settings_switch_is(s, switch_y, true, crowd_tabs);
				})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("settings-pages-crowd-plugins");
			int chosen = s != nullptr ? settings_chosen_tab(s, card_y, crowd_tabs) : -1;
			bool on = s != nullptr && settings_switch_is(s, switch_y, true, crowd_tabs);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(chosen == crowd_tabs - 1, std::format("a click on the last of the {} narrowed tabs "
				"chooses it: Plugins, in place {}", crowd_tabs, crowd_tabs - 1));
			check(on, "the Plugins page in the crowded card shows the notification plugin's declared "
				"switch, its controls at the narrowed card's right edge");
			tap(KEY_ESC); // the settings panel closes; the overview stays
			return after(600);
		}},
		{"settings_pages_config_restored", [] {
			// The world as the phase found it: the config as it was, and a
			// reload without the fixtures.
			watch_remember_bar();
			replace_file(shell_config, pages_config_before);
			return after(300);
		}},
		{"settings_pages_shell_reloaded_without_them", [] {
			if (auto wait = wait_for(shell_reloaded(), {.poll_ms = 300, .budget_ms = 90000})) {
				return *wait;
			}
			check(harness::read_text(shell_config) == pages_config_before,
				"shell.json is as the phase found it");
			std::error_code ignored;
			std::filesystem::remove_all(pages_root(), ignored);
			std::filesystem::remove_all(crowd_root(), ignored);
			std::filesystem::remove_all(pages_storage(), ignored);
			return after(500);
		}},
	};
}

} // namespace bar
