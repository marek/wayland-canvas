// The power panel's session rows: Restart, Power off and Log out ask before they act (the row
// turns into the question with Cancel and a confirming button), a cancelled one runs nothing, and
// a systemctl that fails says why under its row (docs/intents/shell/bar.md). The stand-in
// systemctl logs every call, so a click that ran too early shows in its log. The Log out
// question carries a switch, "Reopen these windows next time": on when the restore choice
// reopens at logout, read when the question opens, and what the confirmed Log out sends as
// `logout`'s `reopen`; the phase ends the run through that log out.
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <unistd.h>

#include "core/fs.h"
#include "restore/saved_session.h"
#include "restore/session_store.h"
#include "scenarios/bar/world.h"

namespace bar {

namespace {

constexpr int power_panel = 310;

// The switch's centre from the card's right edge: the card's padding, the row's inset, half the
// switch.
constexpr int power_row_inset = 8;

// The window that never answers the close the log out asks of it, so the compositor stays up
// while the log out waits and the file it wrote can be read.
constexpr const char *holder_title = "logout-holder";
constexpr const char *holder_size = "30x8"; // in cells

// What the compositor is given to end the run once the log out has been read.
constexpr int logout_end_budget_ms = 5000;

constexpr int label_lit = 20; // the bright pixels a short label has at least

// The rows of the Session section, the last four rows of the card: Suspend, Restart, Power off,
// Log out. The lit bands above them (hero, profiles) vary with the machine.
struct SessionRows {
	Band suspend, restart, poweroff, logout;
	bool ok = false;
};

wlr_box card() {
	return card_box(indicator_x("power"), power_panel);
}

SessionRows session_rows(cairo_surface_t *s) {
	std::vector<Band> rows;
	for (const Band &b : text_bands(s, card())) {
		if (b.lit >= 60) {
			rows.push_back(b);
		}
	}
	SessionRows out;
	if (rows.size() >= 6) {
		std::size_t n = rows.size();
		out = {rows[n - 4], rows[n - 3], rows[n - 2], rows[n - 1], true};
	}
	return out;
}

int systemctl_calls(const char *what) {
	return standin_calls(read_file(shot_dir + "/tool-standin.log"), std::string{"systemctl "} + what);
}

// The accent pixels inside a row of the card: the confirming button when the row asks.
struct Accent {
	int count = 0;
	int left = 0;
	int right = 0;
};

Accent accent_in(cairo_surface_t *s, const Band &row) {
	Accent out;
	wlr_box c = card();
	out.left = c.x + c.width;
	for (int y = row.top; y < row.bottom; y++) {
		for (int x = c.x; x < c.x + c.width; x++) {
			if (pixel_is(s, x, y, accent_dark)) {
				out.count++;
				out.left = std::min(out.left, x);
				out.right = std::max(out.right, x);
			}
		}
	}
	return out;
}

SessionRows rows_now;      // where the rows were when the card was last read
Accent asked;              // the confirming button of the row being asked
int baseline_attention = 0; // attention-coloured pixels in the card with nothing asked or failed
pid_t holder_pid = 0;       // the client of the holder window, stopped

double switch_centre() {
	return card().x + card().width - settings_pad - power_row_inset - settings_switch_w / 2.0;
}

// The Log out question as a shot shows it: the row with the confirming button, and the switch's
// row under it. They are read off the shot, since a failure left under another row moves both.
struct Question {
	Band row, reopen;
	bool ok = false;
};

Question question_in(cairo_surface_t *s) {
	std::vector<Band> bands = text_bands(s, card());
	for (std::size_t i = 0; i + 1 < bands.size(); i++) {
		if (bands[i].lit >= 60 && accent_in(s, bands[i]).count > 100) {
			return {bands[i], bands[i + 1], true};
		}
	}
	return {};
}

// The lit pixels of the switch's label, where the question's switch is named.
int switch_label_lit(cairo_surface_t *s, const Question &question) {
	return bright_count(s, {card().x + settings_pad, int(question.reopen.centre()) - 8,
		card().width / 2, 16});
}

// A shot of the card with the Log out question open.
bool question_open(cairo_surface_t *s) {
	return question_in(s).ok;
}

// The last row of the card, the Log out row at rest.
Band last_row(cairo_surface_t *s) {
	std::vector<Band> rows;
	for (const Band &b : text_bands(s, card())) {
		if (b.lit >= 60) {
			rows.push_back(b);
		}
	}
	return rows.size() >= 8 ? rows.back() : Band{0, 0, 0};
}

// A shot of the card in which the row `pick` picks shows (or hides) the confirming button.
template <typename Pick>
std::function<bool(cairo_surface_t *)> asks(Pick pick, bool shown) {
	return [=](cairo_surface_t *s) {
		SessionRows rows = session_rows(s);
		return rows.ok && (accent_in(s, pick(rows)).count > 100) == shown;
	};
}

// The reopen switch the compositor kept when the log out came, once it has: what session.json
// holds of the answer.
std::optional<bool> logout_answer() {
	std::optional<std::string> text = fs::read_text_file(
		std::format("{}/{}", restore::state_directory(), config::session_file));
	if (!text.has_value()) {
		return std::nullopt;
	}
	std::expected<restore::SavedSession, std::string> state = restore::from_json(*text);
	return state.has_value() ? state->reopen : std::nullopt;
}

} // namespace

std::vector<harness::Step> power_steps() {
	return {
		{"power_open", [] {
			click(indicator_x("power"), bar_mid_y());
			return after(700);
		}},
		{"power_rows", [] {
			if (auto wait = wait_for(panel_layer("power") != nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(panel_layer("power") != nullptr, "the power panel is open");
			if (auto wait = shot_holds("power-rest", [](cairo_surface_t *s) {
					return session_rows(s).ok; })) {
				return *wait;
			}
			cairo_surface_t *s = load_png("power-rest");
			rows_now = session_rows(s);
			baseline_attention = colour_count(s,
				wlr_box{card().x, card().y, card().width, screen_h - card().y}, attention_dark);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(rows_now.ok, "the panel lists the session rows");
			check(systemctl_calls("") == 0, "no systemctl has run yet");
			click(card().x + 60, rows_now.restart.centre());
			return after(600);
		}},
		// Restart: the click asks, the confirming button runs.
		{"power_restart_asks", [] {
			if (auto wait = shot_holds("power-restart-asks", asks([](const SessionRows &r) {
					return r.restart; }, true))) {
				return *wait;
			}
			cairo_surface_t *s = load_png("power-restart-asks");
			asked = accent_in(s, rows_now.restart);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(asked.count > 100, std::format("the Restart row turned into a question with a "
				"confirming button ({} accent px)", asked.count));
			check(systemctl_calls("reboot") == 0, "and nothing was restarted by the first click");
			click((asked.left + asked.right) / 2.0, rows_now.restart.centre());
			return after(600);
		}},
		{"power_restart_confirmed", [] {
			if (auto wait = wait_for(systemctl_calls("reboot") == 1,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(systemctl_calls("reboot") == 1, "the confirming button ran systemctl reboot");
			return go_to("power_restart_is_a_label_again");
		}},
		{"power_restart_is_a_label_again", [] {
			if (auto wait = shot_holds("power-restart-done", asks([](const SessionRows &r) {
					return r.restart; }, false))) {
				return *wait;
			}
			check(true, "and the row went back to its label");
			// Power off: asked, then cancelled.
			click(card().x + 60, rows_now.poweroff.centre());
			return after(600);
		}},
		{"power_poweroff_asks", [] {
			if (auto wait = shot_holds("power-poweroff-asks", asks([](const SessionRows &r) {
					return r.poweroff; }, true))) {
				return *wait;
			}
			cairo_surface_t *s = load_png("power-poweroff-asks");
			asked = accent_in(s, rows_now.poweroff);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(asked.count > 100, "the Power off row asks too");
			// Cancel sits just left of the confirming button.
			click(asked.left - 6 - 20, rows_now.poweroff.centre());
			return after(600);
		}},
		{"power_poweroff_cancelled", [] {
			if (auto wait = shot_holds("power-poweroff-cancelled", asks([](const SessionRows &r) {
					return r.poweroff; }, false))) {
				return *wait;
			}
			check(systemctl_calls("poweroff") == 0, "Cancel ran nothing and the row is its label again");
			// Log out asks as well; it is never confirmed here (it ends the session).
			click(card().x + 60, rows_now.logout.centre());
			return after(600);
		}},
		{"power_logout_asks", [] {
			if (auto wait = shot_holds("power-logout-asks", question_open)) {
				return *wait;
			}
			cairo_surface_t *s = load_png("power-logout-asks");
			Question question = question_in(s);
			asked = accent_in(s, question.row);
			bool on = switch_is(s, switch_centre(), question.reopen.centre(), true);
			int label = switch_label_lit(s, question);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(asked.count > 100, "the Log out row asks before it ends the session");
			check(label > label_lit, "and a switch row under the question names the next login");
			check(on, "its switch is on: the restore choice is the default, reopen at logout");
			click(asked.left - 6 - 20, question.row.centre());
			return after(600);
		}},
		// A systemctl that fails says why in its row.
		{"power_failing_poweroff", [] {
			if (auto wait = shot_holds("power-logout-cancelled", asks([](const SessionRows &r) {
					return r.logout; }, false))) {
				return *wait;
			}
			write_file(shot_dir + "/systemctl-fail", "1");
			click(card().x + 60, rows_now.poweroff.centre());
			return after(600);
		}},
		{"power_failing_confirm", [] {
			if (auto wait = shot_holds("power-fail-asks", asks([](const SessionRows &r) {
					return r.poweroff; }, true))) {
				return *wait;
			}
			cairo_surface_t *s = load_png("power-fail-asks");
			asked = accent_in(s, rows_now.poweroff);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			click((asked.left + asked.right) / 2.0, rows_now.poweroff.centre());
			return after(600);
		}},
		{"power_failure_shown", [] {
			if (auto wait = wait_for(systemctl_calls("poweroff") == 1,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(systemctl_calls("poweroff") == 1, "the confirmed Power off ran systemctl poweroff");
			return go_to("power_failure_is_shown");
		}},
		{"power_failure_is_shown", [] {
			int base = baseline_attention;
			wlr_box box{card().x, card().y, card().width, screen_h - card().y};
			if (auto wait = shot_holds("power-failed", [=](cairo_surface_t *s) {
					return colour_count(s, box, attention_dark) > base + 40; })) {
				return *wait;
			}
			check(true, "the failed systemctl said so under its row (attention text appeared)");
			unlink((shot_dir + "/systemctl-fail").c_str());
			click_outside_cards();
			return after(500);
		}},
		// The restore choice off: the question opens with the switch off, the switch turned
		// on is what Log out sends, and the log out ends the run.
		{"power_restore_off", [] {
			if (auto wait = wait_for(panel_layers() <= 0, {.poll_ms = 100, .budget_ms = 15000})) {
				return *wait;
			}
			run_msg("settings.set", R"({"restore":"off"})", "restore-off");
			// A small window, so its border stays out of the card's column in the shots.
			::spawn(std::format("foot -W {} -T {} sh -c 'exec sleep 600'", holder_size, holder_title)
				.c_str());
			return after(800);
		}},
		{"power_holder_stops", [] {
			if (auto wait = wait_for(msg_done("restore-off") && titled(holder_title) != nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			check(msg_code("restore-off") == 0
					&& server->conf.resolved.restore == settings::RestoreChoice::off,
				"the restore choice is off");
			holder_pid = titled(holder_title)->client_pid();
			check(holder_pid > 0 && kill(holder_pid, SIGSTOP) == 0,
				"the holder window's client is stopped: it will never answer a close");
			click(indicator_x("power"), bar_mid_y());
			return after(700);
		}},
		{"power_reopened_asks_again", [] {
			if (auto wait = wait_for(panel_layer("power") != nullptr,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			// The failure under Power off is still there and has moved the rows: the Log out row is
			// the last one of this shot.
			Band logout{0, 0, 0};
			if (auto wait = shot_holds("power-reopened", [&](cairo_surface_t *s) {
					logout = last_row(s);
					return logout.lit > 0; })) {
				return *wait;
			}
			click(card().x + 60, logout.centre());
			return after(600);
		}},
		{"power_switch_is_off", [] {
			if (auto wait = shot_holds("power-logout-off", question_open,
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("power-logout-off");
			Question question = question_in(s);
			bool off = switch_is(s, switch_centre(), question.reopen.centre(), false);
			int label = switch_label_lit(s, question);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(label > label_lit && off,
				"with the restore choice off the question opens with its switch off");
			click(switch_centre(), question.reopen.centre());
			return after(300);
		}},
		{"power_switch_is_on", [] {
			if (auto wait = shot_holds("power-logout-on", [](cairo_surface_t *s) {
					Question question = question_in(s);
					return question.ok
						&& switch_is(s, switch_centre(), question.reopen.centre(), true); },
					{.poll_ms = 200, .budget_ms = 15000})) {
				return *wait;
			}
			cairo_surface_t *s = load_png("power-logout-on");
			Question question = question_in(s);
			asked = accent_in(s, question.row);
			bool on = question.ok && switch_is(s, switch_centre(), question.reopen.centre(), true);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(on && asked.count > 100, "a click on the switch turned it on, the question "
				"still asking");
			check(!logout_answer().has_value(), "nothing was logged out by the switch");
			click((asked.left + asked.right) / 2.0, question.row.centre());
			return after(600);
		}},
		{"power_logout_sent_the_switch", [] {
			if (auto wait = wait_for(logout_answer().has_value(),
					{.poll_ms = 300, .budget_ms = 15000})) {
				return *wait;
			}
			check(logout_answer() == std::optional<bool>{true},
				"Log out sent reopen = true: the switch decides, the restore choice being off");
			check(titled(holder_title) != nullptr,
				"the windows were asked to close: the one that never answers is still open");
			return go_to("power_logout_ends_the_session");
		}},
		{"power_logout_ends_the_session", [] {
			act_when(true, [] {
				harness::sequencer().end_is_coming();
				kill(holder_pid, SIGKILL);
			});
			if (auto wait = wait_for(false, {.budget_ms = logout_end_budget_ms})) {
				return *wait;
			}
			check(false, "the compositor ended the run when the last window of the log out was gone");
			return finish();
		}},
	};
}

} // namespace bar
