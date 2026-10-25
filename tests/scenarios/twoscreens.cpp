// End-to-end scenario for two outputs side by side, in the real compositor.
// First two outputs of scale 1 and 2 with an xdg popup opening across them
// (tests/clients/popup-client.c): the popup is placed where its positioner
// says, told the sharper scale and that it is on both outputs, and drawn on
// both. Then an output unplugged while a gesture is forwarded to a client on
// it (tests/clients/gesture-client.c on the output that goes): a pinch, a
// swipe and a hold each reach that client as a gesture that ends cancelled,
// before its surface goes, and the rest of the gesture changes nothing on the
// output left.
#include <csignal>
#include <cstdlib>
#include <deque>
#include <format>
#include <string>
#include "core/server.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/image.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "input/gesture.h"
#include "input/input.h"
#include "platform/output.h"
#include "windows/popup.h"
#include "windows/view.h"

using namespace harness;

namespace {

Child host;

// Where the popup client's window puts its surface, on the canvas: the popup
// hangs 200 right and 60 below it, 160 x 100, so it spans the edge between the
// outputs (the second starts at 1280). Canvas and layout coordinates are the
// same while the cameras are where an output starts.
constexpr double host_x = 1000, host_y = 60;
constexpr double popup_x = host_x + 200, popup_y = host_y + 60;
constexpr double popup_w = 160, popup_h = 100;
constexpr uint32_t popup_colour = 0xffcc3333, host_colour = 0xff3366cc;
constexpr double layout_w = 1280 + 320;

// Commits `scale` on the output, the way a monitor's scale is changed, and
// puts its camera where the canvas lines up with the layout again.
void set_scale(Output &out, float scale) {
	wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_scale(&state, scale);
	wlr_output_commit_state(out.wlr, &state);
	wlr_output_state_finish(&state);
	out.camera.jump(Camera{.cx = out.lx + out.width / 2.0, .cy = out.ly + out.height / 2.0,
		.zoom = 1});
}

Output *second_output() {
	return server->outputs.size() == 2 ? server->outputs.back().get() : nullptr;
}

Result devices() {
	attach_pointer();
	attach_keyboard();
	return after(300);
}

Result a_second_screen() {
	check(add_output(640, 480) != nullptr, "a second output was added");
	return after(500);
}

Result screens_at_scales_1_and_2() {
	if (auto wait = wait_for(server->outputs.size() == 2, {.budget_ms = 5000})) {
		return *wait;
	}
	Output *second = second_output();
	set_scale(*second, 2);
	check(output().wlr->scale == 1 && second->wlr->scale == 2,
		"two outputs, at scales 1 and 2");
	check(second->lx == output().width && second->width == 320 && second->height == 240,
		std::format("the second lies right of the first, 320 x 240 logical ({},{} {}x{})",
			second->lx, second->ly, second->width, second->height));
	return after(400);
}

Result popup_host_starts() {
	check(host.start_client("CANVAS_POPUP_CLIENT"), "the popup client started");
	return after(500);
}

// The window across the edge, its centre on the first output.
Result window_across_the_edge() {
	if (auto wait = wait_for(host.said_line("MAPPED") && titled("popup-host") != nullptr
			&& settled())) {
		return *wait;
	}
	View *view = titled("popup-host");
	check(view != nullptr, "the popup client's window mapped");
	if (view == nullptr) {
		return finish();
	}
	Point origin = view->surface_origin();
	view->translate(static_cast<int>(host_x - origin.x), static_cast<int>(host_y - origin.y));
	origin = view->surface_origin();
	check(origin.x == host_x && origin.y == host_y,
		std::format("the window's surface is at {:.0f},{:.0f}", origin.x, origin.y));
	return after(400);
}

Result popup_opens() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	host.signal(SIGUSR1);
	return after(500);
}

// The last preferred scale a client was told for its popup; 0 when none.
int told_scale(Child &client) {
	std::string_view said = client.said();
	std::size_t at = said.rfind("POPUP SCALE ");
	return at == std::string_view::npos ? 0 : std::atoi(said.data() + at + 12);
}

// Whether the pixel under layout point (x, y) is `argb`, in a picture of the
// whole layout.
bool colour_at(const Image &screen, double x, double y, uint32_t argb) {
	double k = screen.width() / layout_w;
	return (screen.pixel(static_cast<int>(x * k), static_cast<int>(y * k)) & 0xffffff)
		== (argb & 0xffffff);
}

// The points inside the popup on each side of the edge, and the window beside it.
constexpr double on_first[][2] = {{1210, 130}, {1240, 170}, {1270, 210}};
constexpr double on_second[][2] = {{1290, 130}, {1320, 170}, {1350, 210}};

bool popup_drawn(const Image &screen, const double (*points)[2]) {
	for (int i = 0; i < 3; i++) {
		if (!colour_at(screen, points[i][0], points[i][1], popup_colour)) {
			return false;
		}
	}
	return true;
}

Result popup_across_both() {
	if (auto wait = wait_for(host.said_line("POPUP CONFIGURE 200 60 160 100"))) {
		return *wait;
	}
	if (auto wait = shot_until("popup-across", [](const Image &screen) {
			return popup_drawn(screen, on_first) && popup_drawn(screen, on_second);
		})) {
		return *wait;
	}
	Output *second = second_output();
	check(host.said_line("POPUP CONFIGURE 200 60 160 100"),
		std::format("the popup was placed where its positioner said ({})", host.since(0)));
	check(!host.said_line("POPUP DONE"), "and not dismissed");
	check(second != nullptr, "both outputs are still there");
	if (second == nullptr) {
		return finish();
	}
	check(host.said_line(std::format("POPUP ENTER {}", output().wlr->name))
			&& host.said_line(std::format("POPUP ENTER {}", second->wlr->name)),
		std::format("the popup was told it is on both outputs ({})", host.since(0)));
	check(told_scale(host) == 2,
		std::format("and told the sharper scale, 2 (last told {})", told_scale(host)));
	std::optional<Image> screen = read_shot("popup-across");
	check(screen.has_value(), "the screen was shot");
	if (!screen.has_value()) {
		return finish();
	}
	check(popup_drawn(*screen, on_first), "the popup is drawn on the first output");
	check(popup_drawn(*screen, on_second), "and on the second");
	check(colour_at(*screen, popup_x - 100, popup_y + 40, host_colour)
			&& colour_at(*screen, popup_x + popup_w + 30, popup_y + 40, host_colour),
		"the window is drawn under it on both outputs");
	// Nothing of the popup outside its rectangle.
	check(!colour_at(*screen, popup_x - 8, popup_y + popup_h / 2, popup_colour)
			&& !colour_at(*screen, popup_x + popup_w + 8, popup_y + popup_h / 2, popup_colour)
			&& !colour_at(*screen, popup_x + popup_w / 2, popup_y + popup_h + 8, popup_colour),
		"and no larger than it is");
	check(server->popups.size() == 1, "the compositor holds one popup");
	return after(300);
}

Result popup_closes() {
	host.signal(SIGUSR1);
	return after(500);
}

Result popup_gone() {
	if (auto wait = wait_for(host.said_line("POPUP CLOSED") && server->popups.empty())) {
		return *wait;
	}
	check(server->popups.empty(), "the popup went with its client's close");
	host.stop();
	return after(300);
}

// A gesture client on the output that goes, one gesture kind at a time: the
// output is plugged in with a client of its own, the gesture begins on that
// client's surface, the output is destroyed, and the rest of the gesture goes
// on without it.
struct Kind {
	const char *name;   // for the steps' names
	const char *word;   // what the client prints before BEGIN, UPDATE, END
	int fingers;
	void (*begin)();
	void (*update)();   // nothing for a hold
	void (*end)();
	std::size_t said;   // what the client had said when the gesture began
	Child client;
};

Kind kinds[] = {
	{"pinch", "PINCH", 2, [] { touchpad_pinch_begin(2); },
		[] { touchpad_pinch_update(2, 1.3); }, [] { touchpad_pinch_end(false); }},
	{"swipe", "SWIPE", 5, [] { touchpad_swipe_begin(5); },
		[] { touchpad_swipe_update(5, 6, 0); }, [] { touchpad_swipe_end(false); }},
	{"hold", "HOLD", 2, [] { touchpad_hold_begin(2); }, nullptr,
		[] { touchpad_hold_end(false); }},
};

// An output of scale 2 beside the first and a gesture client on it. The
// popup's two outputs are still there for the first kind.
Result plugged_in(Kind &kind) {
	if (server->outputs.size() < 2) {
		check(add_output(640, 480) != nullptr,
			std::format("an output was plugged in for the {}", kind.name));
	}
	return after(500);
}

Result client_on_it(Kind &kind) {
	if (auto wait = wait_for(server->outputs.size() == 2 && settled(), {.budget_ms = 5000})) {
		return *wait;
	}
	Output *second = second_output();
	set_scale(*second, 2);
	// A layer surface with no output of its own opens on the pointer's.
	wlr_cursor_warp(server->cursor, nullptr, second->lx + second->width / 2.0,
		second->ly + second->height / 2.0);
	check(server->outputs.under_cursor() == second, "the pointer is on the new output");
	check(kind.client.start_client("CANVAS_GESTURE_CLIENT"),
		std::format("the gesture client for the {} started", kind.name));
	return after(500);
}

Result begun(Kind &kind) {
	Output *second = second_output();
	check(second != nullptr, "the new output is there");
	if (second == nullptr) {
		return finish();
	}
	if (auto wait = wait_for(kind.client.said_line("MAPPED") && settled())) {
		return *wait;
	}
	check(!second->layers[ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY].empty(),
		"the client's surface is on the new output");
	move_to(second->lx + 4, second->ly + 4);
	return after(300);
}

Result forwarded(Kind &kind) {
	if (auto wait = wait_for(kind.client.said_line("POINTER ENTER"))) {
		return *wait;
	}
	kind.said = kind.client.said().size();
	kind.begin();
	if (kind.update != nullptr) {
		for (int i = 0; i < 3; i++) {
			kind.update();
		}
	}
	return after(400);
}

Result unplugged(Kind &kind) {
	if (auto wait = wait_for(kind.client.said_line(
			std::format("{} BEGIN {}", kind.word, kind.fingers), kind.said))) {
		return *wait;
	}
	Output *second = second_output();
	check(second != nullptr, "the output with the client is there");
	if (second == nullptr) {
		return finish();
	}
	check(kind.client.said_line(std::format("{} BEGIN {}", kind.word, kind.fingers), kind.said),
		std::format("the client was sent the {}", kind.name));
	// A hold keeps no state of its own.
	if (kind.update != nullptr) {
		check(std::holds_alternative<Gestures::Forwarded>(server->gestures.state()),
			std::format("the {} is being forwarded", kind.name));
	}
	Camera before = output().camera.current();
	wlr_output_destroy(second->wlr);
	check(server->outputs.size() == 1, "the output is gone");
	if (kind.update != nullptr) {
		check(!std::holds_alternative<Gestures::Forwarded>(server->gestures.state()),
			std::format("the {} ended with the output it was on", kind.name));
	}
	// The rest of the gesture.
	if (kind.update != nullptr) {
		for (int i = 0; i < 3; i++) {
			kind.update();
		}
	}
	kind.end();
	check(std::holds_alternative<Gestures::Idle>(server->gestures.state())
			|| std::holds_alternative<Gestures::Ignored>(server->gestures.state()),
		"the gesture's end left nothing in progress");
	check(output().camera.current() == before && !output().overview.active(),
		"and changed nothing on the output left");
	return after(400);
}

Result client_told(Kind &kind) {
	if (auto wait = wait_for(kind.client.said_line(std::format("{} END 1", kind.word),
			kind.said))) {
		return *wait;
	}
	check(kind.client.count(std::format("{} END", kind.word)) == 1,
		std::format("the client was told the {} ended once ({})", kind.name,
			kind.client.since(kind.said)));
	check(kind.client.said_line(std::format("{} END 1", kind.word), kind.said),
		std::format("and that it was cancelled ({})", kind.client.since(kind.said)));
	check(kind.client.since(kind.said).ends_with(std::format("{} END 1|", kind.word)),
		"and none of the rest of the gesture reached it afterwards");
	kind.client.stop();
	return after(300);
}

} // namespace

int main() {
	if (!begin("twoscreens", {"CANVAS_POPUP_CLIENT", "CANVAS_GESTURE_CLIENT"})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	std::vector<Step> steps = {
		{"devices", devices, true},
		{"a second screen", a_second_screen},
		{"screens at scales 1 and 2", screens_at_scales_1_and_2},
		{"popup host starts", popup_host_starts},
		{"window across the edge", window_across_the_edge},
		{"popup opens", popup_opens},
		{"popup across both", popup_across_both},
		{"popup closes", popup_closes},
		{"popup gone", popup_gone},
	};
	// The output with the client is plugged in and unplugged for each kind of
	// gesture; the first kind finds the popup's second output still there.
	static std::deque<std::string> names;
	for (Kind &kind : kinds) {
		auto named = [&](const char *what) -> std::string_view {
			return names.emplace_back(std::format("{} {}", kind.name, what));
		};
		steps.push_back({named("screen plugged in"), [&kind] { return plugged_in(kind); }});
		steps.push_back({named("client on it"), [&kind] { return client_on_it(kind); }});
		steps.push_back({named("begun"), [&kind] { return begun(kind); }});
		steps.push_back({named("forwarded"), [&kind] { return forwarded(kind); }});
		steps.push_back({named("screen unplugged"), [&kind] { return unplugged(kind); }});
		steps.push_back({named("client told"), [&kind] { return client_told(kind); }});
	}
	return run(options, std::move(steps));
}
