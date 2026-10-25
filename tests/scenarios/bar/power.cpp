// The power panel's session rows: Restart, Power off and Log out ask before they act (the row
// turns into the question with Cancel and a confirming button), a cancelled one runs nothing, and
// a systemctl that fails says why under its row (docs/intents/shell/bar.md). The stand-in
// systemctl logs every call, so a click that ran too early shows in its log.
#include <algorithm>
#include <cstdio>
#include <unistd.h>

#include "scenarios/bar/world.h"

namespace bar {

namespace {

constexpr int power_panel = 260;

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

// A shot of the card in which the row `pick` picks shows (or hides) the confirming button.
template <typename Pick>
std::function<bool(cairo_surface_t *)> asks(Pick pick, bool shown) {
	return [=](cairo_surface_t *s) {
		SessionRows rows = session_rows(s);
		return rows.ok && (accent_in(s, pick(rows)).count > 100) == shown;
	};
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
			if (auto wait = shot_holds("power-logout-asks", asks([](const SessionRows &r) {
					return r.logout; }, true))) {
				return *wait;
			}
			cairo_surface_t *s = load_png("power-logout-asks");
			asked = accent_in(s, rows_now.logout);
			if (s != nullptr) {
				cairo_surface_destroy(s);
			}
			check(asked.count > 100, "the Log out row asks before it ends the session");
			click(asked.left - 6 - 20, rows_now.logout.centre());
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
	};
}

} // namespace bar
