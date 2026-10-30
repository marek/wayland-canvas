// The Remote page of the settings window (docs/intents/apps/remote-desktops.md): an account added
// by pointer and keys, edited, changed by hand in the file, shown in each state of its session,
// connected through a recording wayland-canvas-remote, removed, and refused by a locked keyring.
// The passwords live in the Secret Service stand-in on the run's private session bus.
#include "scenarios/bar/world.h"

#include <map>

namespace bar {
namespace {

// The page's own metrics, from plugins/canvas.remote/RemotePage.qml on the UI kit's: the card is
// as tall as the page, so each step aims by the height the page has in its state.
constexpr int remote_head = settings_row;   // the header row and its Add button
constexpr int remote_notice = 16;           // a one-line notice
constexpr int remote_empty = settings_row;  // "No remote desktops yet."
constexpr int remote_row = 44;              // an account: two lines
constexpr int remote_row_ended = 59;        // an ended one with a one-line reason
constexpr int remote_form = 281;            // the separator to the end of the buttons
constexpr int remote_max = 603;             // what the card leaves a page

constexpr uint32_t remote_text = 0xa9b1d6ff;

constexpr const char *mac_id = "scenario-mac";
constexpr const char *office_id = "scenario-office";
constexpr const char *remote_password = "hunter2";

// Where the form's separator is, from the page's top: with no account the empty sentence
// stands in the column, and the list's own empty column still takes its gap.
int form_top(int rows_h, bool notice) {
	return remote_head + settings_gap + (notice ? remote_notice + settings_gap : 0)
		+ (rows_h == 0 ? remote_empty + settings_gap : rows_h) + settings_gap;
}

int page_height(int rows_h, bool notice, bool form) {
	int top = form_top(rows_h, notice);
	return std::min(form ? top + remote_form : top - settings_gap, remote_max);
}

// The first form row (Name), from the page's top.
int first_row(int rows_h, bool notice) {
	return form_top(rows_h, notice) + 7;
}

int card_y(int height) {
	return settings_card_top(settings_card_height(height), settings_gear_y);
}

int page_y(int height) {
	return card_y(height) + settings_pad + settings_tabs_h + settings_gap;
}

int page_x() {
	return settings_card_x + settings_pad;
}

// The card's top, found off the shot: the page grows with a check's lines, and the card
// that is centred on the gear moves with it. -1 when no tab row with Remote chosen shows.
int card_top_in(cairo_surface_t *s) {
	for (int y = 8; y < screen_h - 100; y++) {
		if (settings_chosen_tab(s, y, settings_tabs) == settings_remote_tab) {
			return y;
		}
	}
	return -1;
}

// A shot where the card sits as it does for a page of this height, with Remote chosen: that
// proves the height, and so the state, the page is in.
std::function<bool(cairo_surface_t *)> remote_shows(int height) {
	return [height](cairo_surface_t *s) {
		return settings_chosen_tab(s, card_y(height), settings_tabs) == settings_remote_tab;
	};
}

void click_page(int height, double x, double y) {
	click(page_x() + x, page_y(height) + y);
}

int page_colour(cairo_surface_t *s, int height, wlr_box rect, uint32_t colour) {
	rect.x += page_x();
	rect.y += page_y(height);
	return colour_count(s, rect, colour);
}

int page_bright(cairo_surface_t *s, int height, wlr_box rect) {
	rect.x += page_x();
	rect.y += page_y(height);
	return bright_count(s, rect);
}

std::string accounts_path() {
	return shot_dir + "/xdg/state/wayland-canvas/plugins/canvas.remote/accounts.json";
}

std::string shim_log() {
	return shot_dir + "/remote-shim.log";
}

std::string state_dir() {
	const char *runtime = std::getenv("XDG_RUNTIME_DIR");
	return std::string(runtime != nullptr ? runtime : "") + "/wayland-canvas-remote";
}

using Entry = std::map<std::string, std::string>;

// accounts.json's accounts, each member as text ("true" and "false" for flags).
std::vector<Entry> accounts_on_disk() {
	std::vector<Entry> out;
	JsonParser *parser = json_parser_new();
	if (json_parser_load_from_file(parser, accounts_path().c_str(), nullptr)) {
		JsonNode *root = json_parser_get_root(parser);
		JsonObject *top = root != nullptr && JSON_NODE_HOLDS_OBJECT(root)
			? json_node_get_object(root) : nullptr;
		JsonArray *list = top != nullptr && json_object_has_member(top, "accounts")
				&& JSON_NODE_HOLDS_ARRAY(json_object_get_member(top, "accounts"))
			? json_object_get_array_member(top, "accounts") : nullptr;
		for (guint i = 0; list != nullptr && i < json_array_get_length(list); i++) {
			JsonObject *object = json_array_get_object_element(list, i);
			if (object == nullptr) {
				continue;
			}
			Entry entry;
			GList *members = json_object_get_members(object);
			for (GList *m = members; m != nullptr; m = m->next) {
				JsonNode *node = json_object_get_member(object, static_cast<const char *>(m->data));
				if (JSON_NODE_HOLDS_VALUE(node) && json_node_get_value_type(node) == G_TYPE_BOOLEAN) {
					entry[static_cast<const char *>(m->data)] = json_node_get_boolean(node) ? "true" : "false";
				} else if (JSON_NODE_HOLDS_VALUE(node)) {
					const char *text = json_node_get_string(node);
					entry[static_cast<const char *>(m->data)] = text != nullptr ? text : "";
				}
			}
			g_list_free(members);
			out.push_back(entry);
		}
	}
	g_object_unref(parser);
	return out;
}

const Entry *entry_of(const std::vector<Entry> &accounts, std::string_view id) {
	for (const Entry &entry : accounts) {
		auto at = entry.find("id");
		if (at != entry.end() && at->second == id) {
			return &entry;
		}
	}
	return nullptr;
}

std::string member(const Entry *entry, const char *name) {
	if (entry == nullptr) {
		return "(no such account)";
	}
	auto at = entry->find(name);
	return at != entry->end() ? at->second : "(absent)";
}

// What `secret-tool lookup` finds for the account on the private bus: nothing when it has none.
std::string keyring_secret(const char *id) {
	const char *const argv[] = {"secret-tool", "lookup", "application", "wayland-canvas-remote",
		"account", id, static_cast<const char *>(nullptr)};
	Spawned child = spawn(argv);
	return child_output(child, 10);
}

Spawned keyring;
std::string keyring_said;
bool keyring_wanted = false;

void start_keyring(bool locked) {
	const char *python = std::getenv("CANVAS_BAR_STANDIN_PY");
	const char *standins = std::getenv("CANVAS_BAR_STANDINS");
	if (python == nullptr || standins == nullptr) {
		return;
	}
	std::string script = (std::filesystem::path(standins).parent_path()
		/ "remote-standins/secret_service.py").string();
	std::vector<const char *> argv{python, script.c_str()};
	if (locked) {
		argv.push_back("--locked");
	}
	argv.push_back(nullptr);
	keyring = spawn(argv.data());
	keyring_said.clear();
}

bool keyring_ready() {
	if (keyring.out >= 0) {
		pollfd p{.fd = keyring.out, .events = POLLIN};
		char buf[256];
		if (poll(&p, 1, 0) > 0 && (p.revents & POLLIN) != 0) {
			ssize_t n = read(keyring.out, buf, sizeof buf);
			if (n > 0) {
				keyring_said.append(buf, static_cast<std::size_t>(n));
			}
		}
	}
	return keyring_said.find("READY") != std::string::npos;
}

void stop_keyring() {
	if (keyring.pid > 0) {
		kill(keyring.pid, SIGTERM);
		reap(keyring.pid);
	}
	if (keyring.out >= 0) {
		close(keyring.out);
	}
	keyring = {};
}

// A process that reads as a session: its argv[0] is wayland-canvas-remote.
Spawned live;
Spawned foreign; // alive, and not a session
pid_t dead_pid = 0;

void write_state(const char *id, const char *state, const char *reason, pid_t pid) {
	mkdir_p(state_dir());
	replace_file(std::format("{}/{}.json", state_dir(), id),
		std::format(R"({{"state": "{}", "reason": "{}", "pid": {}, "since": "2026-10-30T15:04:05Z"}})",
			state, reason, pid));
}

void remove_states() {
	for (const char *id : {mac_id, office_id}) {
		unlink(std::format("{}/{}.json", state_dir(), id).c_str());
	}
	rmdir(state_dir().c_str());
}

void stop_session_processes() {
	for (Spawned *child : {&live, &foreign}) {
		if (child->pid > 0) {
			kill(child->pid, SIGKILL);
			waitpid(child->pid, nullptr, 0);
		}
		if (child->out >= 0) {
			close(child->out);
		}
		*child = {};
	}
}

// One state of the first row, seen on the page: its label's colour in the label's own place.
struct RowState {
	const char *state;
	const char *reason;
	int row_h; // the row's height in that state
	int label_x, label_w;
	uint32_t colour;
};

constexpr RowState connecting_row{"connecting", "", remote_row, 450, 78, remote_text};
constexpr RowState connected_row{"connected", "", remote_row, 450, 78, accent_dark};
constexpr RowState ended_row{"ended", "192.0.2.118 cannot be reached: no route to host",
	remote_row_ended, 504, 44, attention_dark};
constexpr RowState stopped_row{"connected", "", remote_row_ended, 504, 44, attention_dark};

// With the account's form open under two rows and the "Saved." notice above them.
int rows_page_height(const RowState &row) {
	return page_height(row.row_h + remote_row, true, true);
}

int label_colour_count(cairo_surface_t *s, const RowState &row) {
	int top = remote_head + settings_gap + remote_notice + settings_gap
		+ (row.row_h - 16) / 2 - 2;
	return page_colour(s, rows_page_height(row), {row.label_x, top, row.label_w, 20}, row.colour);
}

// Writes the state for the pid `pid_of` names, and waits for the row to say it.
harness::Step state_step(std::string_view name, const RowState &row, pid_t *pid_of, const char *what) {
	return {name, [&row, pid_of, what] {
		write_state(mac_id, row.state, row.reason, *pid_of);
		if (auto wait = shot_holds(what, [&row](cairo_surface_t *s) {
				return remote_shows(rows_page_height(row))(s) && label_colour_count(s, row) >= 8;
			})) {
			return *wait;
		}
		cairo_surface_t *s = load_png(what);
		check(s != nullptr && remote_shows(rows_page_height(row))(s),
			std::format("the card is where a page with the row {} puts it", row.state));
		int count = s != nullptr ? label_colour_count(s, row) : 0;
		check(count >= 8, std::format("the row's state is drawn in its colour for {} "
			"({} pixels)", row.state, count));
		if (s != nullptr) {
			cairo_surface_destroy(s);
		}
		return after(300);
	}};
}

// The one-line notice at the top of a page of `height`, read off the shot: how far its text
// reaches and how much of it is in the attention colour, the colour of a refusal.
struct Notice {
	double ink = 0;
	int attention = 0;
};

Notice notice_on(cairo_surface_t *s, int height) {
	Notice out;
	if (s == nullptr) {
		return out;
	}
	wlr_box rect{0, remote_head + settings_gap, 600, remote_notice};
	out.attention = page_colour(s, height, rect, attention_dark);
	std::vector<Run> runs = bar_runs(s,
		{page_x(), page_y(height) + rect.y, rect.width, rect.height});
	out.ink = runs.empty() ? 0 : runs.back().x1 - runs.front().x0;
	return out;
}

// What Apple's login cannot carry: sixty-four bytes of the user or of the password, one over.
// The notice is one line of monospace text, so its ink is some 6 to 8.5 px for each character
// of its sentence, and no other notice of the page is as long as either.
constexpr std::string_view user_sentence =
	"The user is 64 bytes in UTF-8: Apple's login carries at most 63.";
constexpr std::string_view password_sentence =
	"The password is 64 bytes in UTF-8: Apple's login carries at most 63.";
const std::string too_long(64, 'x');

// A refusal on the page: the notice is in the attention colour and as long as the sentence, and
// nothing was written to the accounts file or the keyring.
void check_refused(const char *shot, std::string_view sentence, const char *what) {
	cairo_surface_t *s = load_png(shot);
	Notice notice = notice_on(s, page_height(0, true, true));
	if (s != nullptr) {
		cairo_surface_destroy(s);
	}
	check(notice.attention >= 8, std::format("a {} over 63 bytes is refused on the page, in the "
		"attention colour ({} pixels)", what, notice.attention));
	check(notice.ink >= 6.0 * sentence.size() && notice.ink <= 8.5 * sentence.size(),
		std::format("the page's sentence for the {} is the one that names its {} bytes: {:.0f} px "
			"wide, where {:.0f} to {:.0f} px are expected", what, too_long.size(), notice.ink,
			6.0 * sentence.size(), 8.5 * sentence.size()));
	check(accounts_on_disk().empty(), std::format("a refused {} writes nothing to accounts.json",
		what));
	check(keyring_secret(mac_id).empty(), std::format("a refused {} leaves the keyring without "
		"a password for the account", what));
}

pid_t live_pid = 0, foreign_pid = 0;

int status_of_live = 0;
bool live_reaped = false;

} // namespace

std::vector<harness::Step> remote_page_steps() {
	return {
		{"remote_page_keyring_started", [] {
			if (!keyring_wanted) {
				keyring_wanted = true;
				remove_states();
				start_keyring(false);
				check(keyring.pid > 0, "the Secret Service stand-in started");
			}
			if (auto wait = wait_for(keyring_ready(), {.poll_ms = 200, .budget_ms = 20000})) {
				return *wait;
			}
			check(accounts_on_disk().empty(), "no accounts file yet");
			check(keyring_secret(mac_id).empty(), "the keyring holds no password yet");
			return after(100);
		}},
		overview_open_step("remote_page_overview_open"),
		{"remote_page_gear_clicked", [] {
			settings_gear_y = toolbar_gear_centre();
			settings_card_x = settings_card_left(false, settings_tabs);
			click(strip_left + toolbar_button / 2.0, settings_gear_y);
			return after(600);
		}},
		{"remote_page_remote_tab_clicked", [] {
			if (auto wait = wait_for(panel_layer("settings") != nullptr, {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			if (auto wait = shot_holds("remote-page-open", [](cairo_surface_t *s) {
					return settings_chosen_tab(s, 8, settings_tabs) == 0;
				})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("remote-page-open");
			bool one_row = s != nullptr && settings_tab_labels_within_cells(s, 8, settings_tabs);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(one_row, "the Remote tab's label shares the one row with the rest");
			auto [tx, ty] = settings_tab_point(settings_remote_tab, 8);
			click(tx, ty);
			return after(700);
		}},
		{"remote_page_empty_page_then_add", [] {
			int height = page_height(0, false, false);
			if (auto wait = shot_holds("remote-page-empty", remote_shows(height))) {
				return *wait;
			}
			cairo_surface_t *s = load_png("remote-page-empty");
			std::vector<Band> text = bands_in(s, {page_x(), page_y(height) + remote_head + settings_gap,
				400, remote_empty});
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(!text.empty() && text.front().lit >= 40,
				"the empty page says there are no remote desktops yet");
			click_page(height, 596, remote_head / 2.0); // Add
			return after(500);
		}},
		{"remote_page_name_field_clicked", [] {
			int height = page_height(0, false, true);
			if (auto wait = shot_holds("remote-page-form", remote_shows(height))) {
				return *wait;
			}
			click_page(height, 194, first_row(0, false) + 16); // Name
			return after(500);
		}},
		{"remote_page_form_typed_by_keys", [] {
			// Tab moves along Name, Address, User and Password
			type_text("Scenario Mac");
			tap(KEY_TAB);
			type_text("192.0.2.118");
			tap(KEY_TAB);
			type_text("marek");
			tap(KEY_TAB);
			type_text(remote_password);
			return after(500);
		}},
		{"remote_page_keys_pill_clicked_then_enter", [] {
			int height = page_height(0, false, true);
			int n = first_row(0, false);
			if (auto wait = shot_holds("remote-page-typed", [&](cairo_surface_t *s) {
					return page_bright(s, height, {84, n + 4, 220, 24}) > 20
						&& page_bright(s, height, {84, n + 42, 220, 24}) > 20
						&& page_bright(s, height, {396, n + 42, 220, 24}) > 20
						&& page_bright(s, height, {84, n + 80, 220, 24}) > 20;
				})) {
				return *wait;
			}
			click_page(height, 288, n + 168); // Ctrl is Command
			return after(300);
		}},
		// Apple's login carries at most 63 bytes of the user and of the password: a form over it
		// is refused with a sentence, and nothing is written until it fits.
		{"remote_page_user_field_clicked_for_a_long_user", [] {
			click_page(page_height(0, false, true), 500, first_row(0, false) + 54); // User
			return after(500);
		}},
		{"remote_page_long_user_entered", [] {
			chord(KEY_A, mods::ctrl);
			type_text(too_long);
			tap(KEY_ENTER);
			return after(500);
		}},
		{"remote_page_long_user_refused", [] {
			int height = page_height(0, true, true);
			if (auto wait = shot_holds("remote-page-long-user", remote_shows(height))) {
				return *wait;
			}
			check_refused("remote-page-long-user", user_sentence, "user");
			click_page(height, 500, first_row(0, true) + 54); // User
			return after(500);
		}},
		{"remote_page_user_restored_and_long_password_entered", [] {
			int n = first_row(0, true);
			chord(KEY_A, mods::ctrl);
			type_text("marek");
			click_page(page_height(0, true, true), 194, n + 92); // Password
			return after(500);
		}},
		{"remote_page_long_password_entered", [] {
			chord(KEY_A, mods::ctrl);
			type_text(too_long);
			tap(KEY_ENTER);
			return after(500);
		}},
		{"remote_page_long_password_refused", [] {
			int height = page_height(0, true, true);
			if (auto wait = shot_holds("remote-page-long-password", remote_shows(height))) {
				return *wait;
			}
			check_refused("remote-page-long-password", password_sentence, "password");
			chord(KEY_A, mods::ctrl);
			type_text(remote_password);
			return after(300);
		}},
		{"remote_page_saved_by_enter", [] {
			tap(KEY_ENTER);
			return after(800);
		}},
		{"remote_page_saved_to_file_and_keyring", [] {
			int height = page_height(remote_row, true, true);
			if (auto wait = wait_for(!accounts_on_disk().empty(), {.poll_ms = 300, .budget_ms = 15000})) {
				return *wait;
			}
			if (auto wait = shot_holds("remote-page-saved", remote_shows(height))) {
				return *wait;
			}
			std::vector<Entry> accounts = accounts_on_disk();
			const Entry *mac = entry_of(accounts, mac_id);
			check(accounts.size() == 1 && mac != nullptr, "accounts.json holds the one account, "
				"its id made from the name");
			check(member(mac, "name") == "Scenario Mac" && member(mac, "system") == "macos"
				&& member(mac, "address") == "192.0.2.118" && member(mac, "user") == "marek",
				"the file holds the name, system, address and user typed");
			check(member(mac, "windows") == "one-by-one" && member(mac, "connection") == "ssh"
				&& member(mac, "keys") == "ctrl-command" && member(mac, "clipboard") == "true"
				&& member(mac, "sudo") == "false",
				"the file holds the defaults and the Ctrl is Command pill that was clicked");
			check(harness::read_text(accounts_path()).find(remote_password) == std::string::npos
				&& harness::read_text(accounts_path()).find("password") == std::string::npos,
				"the password is not in the file");
			check(keyring_secret(mac_id) == remote_password,
				"secret-tool lookup on the private bus gives the password");
			cairo_surface_t *s = load_png("remote-page-saved");
			int said = s != nullptr ? page_colour(s, height,
				{8, remote_head + settings_gap, 600, remote_notice}, accent_dark) : 0;
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(said >= 8, std::format("the page says it saved ({} accent pixels)", said));
			// Test: the shim answers with the lines the phase wrote for it
			write_file(shot_dir + "/remote-check.jsonl",
				"{\"part\": \"address\", \"label\": \"Address\", \"ok\": true, "
				"\"detail\": \"192.0.2.118 answers on 5900\"}\n"
				"{\"part\": \"login\", \"label\": \"Login\", \"ok\": true, \"detail\": \"marek\"}\n"
				"{\"part\": \"remote-login\", \"label\": \"Remote Login\", \"ok\": false, "
				"\"detail\": \"ssh refused the connection\", "
				"\"fix\": \"Turn on Remote Login in System Settings, General, Sharing\"}\n"
				"{\"part\": \"windows\", \"label\": \"Window list\", \"ok\": false, "
				"\"skipped\": true, \"detail\": \"needs Remote Login\"}\n");
			click_page(height, 475, first_row(remote_row, true) + 258); // Test
			return after(500);
		}},
		{"remote_page_test_ran_and_showed_its_lines", [] {
			if (auto wait = wait_for(harness::count_of(read_file(shim_log()), "check scenario-mac") == 1,
					{.poll_ms = 300, .budget_ms = 15000})) {
				return *wait;
			}
			check(harness::count_of(read_file(shim_log()), "check scenario-mac") == 1,
				"Test ran `wayland-canvas-remote check scenario-mac`, once");
			if (auto wait = shot_holds("remote-page-test", [](cairo_surface_t *s) {
					int top = card_top_in(s);
					return top >= 0 && colour_count(s, {page_x(), top, 620, screen_h - top},
						attention_dark) >= 20;
				})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("remote-page-test");
			int top = s != nullptr ? card_top_in(s) : -1;
			// The lines sit under the form: its Test row ends at n + 282 on the page
			int below = top + settings_pad + settings_tabs_h + settings_gap
				+ first_row(remote_row, true) + 282;
			int failed = top >= 0 ? colour_count(s, {page_x() + 8, below, 12, 140}, attention_dark) : 0;
			int passed = top >= 0 ? colour_count(s, {page_x() + 8, below, 12, 140}, accent_dark) : 0;
			std::vector<Band> lines = top >= 0 ? bands_in(s, {page_x() + 20, below, 600, 160})
				: std::vector<Band>{};
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(top >= 0 && failed >= 30 && passed >= 60, std::format("each line of the check is "
				"a row with its dot: the failed one in the attention colour ({} px), the passed in "
				"the accent ({} px)", failed, passed));
			check(lines.size() >= 5, std::format("the failing part shows what to change on the "
				"machine under it ({} text lines)", lines.size()));
			if (top >= 0) {
				click(page_x() + 26, top + settings_pad + settings_tabs_h + settings_gap
					+ first_row(remote_row, true) + 258); // Close
			}
			return after(500);
		}},
		{"remote_page_row_clicked_to_edit", [] {
			int height = page_height(remote_row, false, false);
			if (auto wait = shot_holds("remote-page-closed", remote_shows(height))) {
				return *wait;
			}
			click_page(height, 200, remote_head + settings_gap + remote_row / 2.0);
			return after(500);
		}},
		{"remote_page_address_field_clicked", [] {
			int height = page_height(remote_row, false, true);
			if (auto wait = shot_holds("remote-page-edit", remote_shows(height))) {
				return *wait;
			}
			click_page(height, 194, first_row(remote_row, false) + 54); // Address
			return after(500);
		}},
		{"remote_page_edited_and_saved", [] {
			int height = page_height(remote_row, false, true);
			int n = first_row(remote_row, false);
			chord(KEY_A, mods::ctrl);
			type_text("mini.local");
			click_page(height, 250.5, n + 130); // One screen
			click_page(height, 593, n + 258);   // Save
			return after(500);
		}},
		{"remote_page_edit_saved", [] {
			if (auto wait = wait_for(member(entry_of(accounts_on_disk(), mac_id), "address") == "mini.local",
					{.poll_ms = 300, .budget_ms = 15000})) {
				return *wait;
			}
			std::vector<Entry> accounts = accounts_on_disk();
			const Entry *mac = entry_of(accounts, mac_id);
			check(accounts.size() == 1 && member(mac, "windows") == "one-screen"
				&& member(mac, "keys") == "ctrl-command",
				"the edit is in the file: the address and One screen, the rest as it was");
			check(keyring_secret(mac_id) == remote_password,
				"saving with no password typed keeps the keyring's");
			// A hand edit: a second account, with a member the page does not know
			replace_file(accounts_path(),
				R"({"version": 1, "accounts": [
	{"id": "scenario-mac", "name": "Scenario Mac", "system": "macos", "address": "mini.local",
	 "user": "marek", "windows": "one-screen", "connection": "ssh", "keys": "ctrl-command",
	 "clipboard": true, "sudo": false},
	{"id": "scenario-office", "name": "Scenario Office", "system": "macos",
	 "address": "office.local", "user": "marek", "note": "written by hand"}
]}
)");
			return after(800);
		}},
		{"remote_page_hand_edit_shows", [] {
			int height = page_height(2 * remote_row, true, true);
			if (auto wait = shot_holds("remote-page-hand-edit", remote_shows(height))) {
				return *wait;
			}
			cairo_surface_t *s = load_png("remote-page-hand-edit");
			std::vector<Band> rows = bands_in(s, {page_x() + 8, page_y(height) + 60, 400, 2 * remote_row});
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(rows.size() == 4, std::format("the page lists both accounts, two lines each, "
				"while it is open ({} lines)", rows.size()));
			const char *const sleeper[] = {"bash", "-c", "exec -a wayland-canvas-remote sleep 600",
				static_cast<const char *>(nullptr)};
			live = spawn(sleeper);
			live_pid = live.pid;
			const char *const other[] = {"sleep", "600", static_cast<const char *>(nullptr)};
			foreign = spawn(other);
			foreign_pid = foreign.pid;
			const char *const quick[] = {"true", static_cast<const char *>(nullptr)};
			Spawned done = spawn(quick);
			dead_pid = done.pid;
			waitpid(done.pid, nullptr, 0);
			if (done.out >= 0) {
				close(done.out);
			}
			check(live_pid > 0 && foreign_pid > 0 && dead_pid > 0, "the session stand-in processes started");
			return after(300);
		}},
		state_step("remote_page_row_connecting", connecting_row, &live_pid, "remote-page-connecting"),
		state_step("remote_page_row_connected", connected_row, &live_pid, "remote-page-connected"),
		state_step("remote_page_row_ended_with_its_reason", ended_row, &live_pid, "remote-page-ended"),
		state_step("remote_page_row_dead_pid_is_ended", stopped_row, &dead_pid, "remote-page-dead-pid"),
		state_step("remote_page_row_foreign_pid_is_ended", stopped_row, &foreign_pid, "remote-page-foreign-pid"),
		state_step("remote_page_row_connected_again", connected_row, &live_pid, "remote-page-connected-again"),
		{"remote_page_connect_action_ignored_while_connected", [] {
			check(harness::count_of(read_file(shim_log()), "connect ") == 0,
				"the session program has not been asked to connect yet");
			run_msg("action.run", R"({"name":"canvas.remote/connect","args":{"id":"scenario-mac"}})",
				"remote-connect-mac");
			return after(2000);
		}},
		{"remote_page_connect_pressed_on_the_idle_row", [] {
			check(harness::count_of(read_file(shim_log()), "connect ") == 0,
				"connect for a connected account started nothing");
			// The second row's Connect: the first row is one row of 44 under the notice
			int height = rows_page_height(connected_row);
			click_page(height, 583, remote_head + settings_gap + remote_notice + settings_gap
				+ remote_row + remote_row / 2.0);
			return after(500);
		}},
		{"remote_page_connect_ran_the_program", [] {
			if (auto wait = wait_for(harness::count_of(read_file(shim_log()), "connect scenario-office") == 1,
					{.poll_ms = 300, .budget_ms = 15000})) {
				return *wait;
			}
			check(harness::count_of(read_file(shim_log()), "connect scenario-office") == 1
				&& harness::count_of(read_file(shim_log()), "connect scenario-mac") == 0,
				"Connect ran `wayland-canvas-remote connect scenario-office`, once");
			run_msg("action.run", R"({"name":"canvas.remote/connect","args":{"id":"scenario-office"}})",
				"remote-connect-office");
			return after(500);
		}},
		{"remote_page_connect_action_ran_the_program", [] {
			if (auto wait = wait_for(harness::count_of(read_file(shim_log()), "connect scenario-office") == 2,
					{.poll_ms = 300, .budget_ms = 15000})) {
				return *wait;
			}
			check(harness::count_of(read_file(shim_log()), "connect ") == 2,
				"the connect action ran the program for the account it was given, and no other");
			// Disconnect on the first row, the one with a session process behind it
			int height = rows_page_height(connected_row);
			click_page(height, 573, remote_head + settings_gap + remote_notice + settings_gap
				+ remote_row / 2.0);
			return after(500);
		}},
		{"remote_page_disconnect_ended_the_session", [] {
			if (!live_reaped) {
				live_reaped = waitpid(live_pid, &status_of_live, WNOHANG) == live_pid;
			}
			if (auto wait = wait_for(live_reaped, {.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(WIFSIGNALED(status_of_live) && WTERMSIG(status_of_live) == SIGTERM,
				"Disconnect sent SIGTERM to the state file's pid");
			live.pid = -1;
			check(kill(foreign_pid, 0) == 0, "no other process was signalled");
			return after(300);
		}},
		{"remote_page_row_says_the_session_stopped", [] {
			int height = rows_page_height(stopped_row);
			if (auto wait = shot_holds("remote-page-disconnected", [&](cairo_surface_t *s) {
					return remote_shows(height)(s) && label_colour_count(s, stopped_row) >= 8;
				})) {
				return *wait;
			}
			// Remove, from the open form of the first account
			int n = first_row(stopped_row.row_h + remote_row, true);
			click_page(height, 534, n + 258);
			return after(800);
		}},
		{"remote_page_removed_from_file_and_keyring", [] {
			if (auto wait = wait_for(accounts_on_disk().size() == 1, {.poll_ms = 300, .budget_ms = 15000})) {
				return *wait;
			}
			int height = page_height(remote_row, true, false);
			if (auto wait = shot_holds("remote-page-removed", remote_shows(height))) {
				return *wait;
			}
			std::vector<Entry> accounts = accounts_on_disk();
			check(entry_of(accounts, mac_id) == nullptr && entry_of(accounts, office_id) != nullptr,
				"Remove took the account from the file and left the other");
			check(member(entry_of(accounts, office_id), "note") == "written by hand",
				"the other entry stayed as it was written");
			check(keyring_secret(mac_id).empty(), "Remove cleared the password from the keyring");
			// A locked keyring: the stand-in again, locked
			stop_keyring();
			start_keyring(true);
			return after(300);
		}},
		{"remote_page_locked_keyring_stand_in", [] {
			if (auto wait = wait_for(keyring_ready(), {.poll_ms = 200, .budget_ms = 20000})) {
				return *wait;
			}
			int height = page_height(remote_row, true, false);
			click_page(height, 596, remote_head / 2.0); // Add
			return after(500);
		}},
		{"remote_page_locked_name_field_clicked", [] {
			int height = page_height(remote_row, false, true);
			if (auto wait = shot_holds("remote-page-locked-form", remote_shows(height))) {
				return *wait;
			}
			click_page(height, 194, first_row(remote_row, false) + 16); // Name
			return after(500);
		}},
		{"remote_page_locked_form_saved_by_enter", [] {
			type_text("Locked Mac");
			tap(KEY_TAB);
			type_text("10.0.0.5");
			tap(KEY_TAB);
			type_text("marek");
			tap(KEY_TAB);
			type_text("secret2");
			tap(KEY_ENTER);
			return after(1200);
		}},
		{"remote_page_locked_keyring_said_on_the_page", [] {
			int height = page_height(remote_row, true, true);
			if (auto wait = shot_holds("remote-page-locked", [&](cairo_surface_t *s) {
					return remote_shows(height)(s) && page_colour(s, height,
						{8, remote_head + settings_gap, 600, remote_notice}, attention_dark) >= 8;
				})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("remote-page-locked");
			int said = s != nullptr ? page_colour(s, height,
				{8, remote_head + settings_gap, 600, remote_notice}, attention_dark) : 0;
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(said >= 8, std::format("the page says the keyring refused, in the attention "
				"colour ({} pixels)", said));
			std::vector<Entry> accounts = accounts_on_disk();
			check(accounts.size() == 1 && entry_of(accounts, "locked-mac") == nullptr,
				"the refused account was not written to the file");
			check(keyring_secret("locked-mac").empty()
				&& harness::read_text(accounts_path()).find("secret2") == std::string::npos,
				"no password was kept anywhere");
			tap(KEY_ESC); // the settings panel closes; the overview stays
			return after(500);
		}},
		{"remote_page_scratch_world_restored", [] {
			stop_keyring();
			stop_session_processes();
			remove_states();
			unlink(shim_log().c_str());
			return after(300);
		}},
	};
}

} // namespace bar
