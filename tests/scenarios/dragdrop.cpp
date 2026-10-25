// End-to-end scenario for a drag and drop between two clients, in the real
// compositor: one client starts a drag with the serial of the press it was
// sent (tests/clients/drag-source-client.c), another takes the drop and
// writes down what it received (tests/clients/drop-target-client.c). Proves
// the offer reaches the window under the pointer in its own coordinates, the
// text crosses on the drop and the source is told the drop finished; a drop
// on empty canvas cancels the drag; and a drag started with a serial the
// compositor never issued is refused.
#include <format>
#include <linux/input-event-codes.h>
#include <string>
#include "core/server.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "input/input.h"
#include "platform/output.h"
#include "windows/view.h"

using namespace harness;

namespace {

Child source, target, stale_source;
std::size_t target_said = 0; // what the target had said before the drag in hand

// Where in the target's window the drops land, surface-local.
constexpr int drop_x = 120, drop_y = 80;

Result clients_start() {
	attach_pointer();
	attach_keyboard();
	check(target.start_client("CANVAS_DROP_TARGET_CLIENT"), "the drop target started");
	check(source.start_client("CANVAS_DRAG_SOURCE_CLIENT"), "the drag source started");
	return after(500);
}

Result windows_apart() {
	if (auto wait = wait_for(target.said_line("MAPPED") && source.said_line("MAPPED")
			&& titled("drop-target") != nullptr && titled("drag-source") != nullptr)) {
		return *wait;
	}
	View *from = titled("drag-source"), *to = titled("drop-target");
	check(from != nullptr && to != nullptr, "both windows mapped");
	if (from == nullptr || to == nullptr) {
		return finish();
	}
	// Side by side, clear of each other and of the screen's edges.
	from->translate(static_cast<int>(output().viewport().cx() - from->x - 380 - 240 / 2.0), 0);
	to->translate(static_cast<int>(output().viewport().cx() - to->x + 140 - 240 / 2.0), 0);
	Rect a = from->frame_rect(), b = to->frame_rect();
	check(a.x + a.w < b.x, std::format("the windows stand apart ({:.0f} .. {:.0f})", a.x + a.w, b.x));
	return after(500);
}

Result press_on_the_source() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	Point press = on_screen(*titled("drag-source"), 100, 70);
	target_said = target.said().size();
	move_to(press.x, press.y);
	button(BTN_LEFT, true);
	return after(300);
}

// The source starts the drag with the press's serial; the pointer carries it across.
Result drag_to_the_target() {
	if (auto wait = wait_for(source.said_line("DRAG STARTED"))) {
		return *wait;
	}
	Point press = on_screen(*titled("drag-source"), 100, 70);
	Point drop = on_screen(*titled("drop-target"), drop_x, drop_y);
	for (int i = 1; i <= 10; i++) {
		move_to(press.x + (drop.x - press.x) * i / 10, press.y + (drop.y - press.y) * i / 10);
	}
	return after(300);
}

Result dropped() {
	if (auto wait = wait_for(target.said_line("MOTION 120,80", target_said))) {
		return *wait;
	}
	check(source.said_line("DRAG STARTED"),
		"the source started a drag with the serial of the press it was sent");
	check(target.said_line("OFFERED text/plain", target_said),
		"the offer reached the window under the pointer");
	check(target.said_line(std::format("MOTION {},{}", drop_x, drop_y), target_said),
		std::format("the drag moved over it in its own coordinates ({})",
			target.since(target_said)));
	check(source.said_line("TARGET text/plain"), "the source was told the target accepts text/plain");
	button(BTN_LEFT, false);
	return after(400);
}

Result the_text_crossed() {
	if (auto wait = wait_for(source.said_line("FINISHED"))) {
		return *wait;
	}
	check(target.said_line("DROP", target_said), "the target was told the drag dropped");
	check(target.said_line("DROPPED dropped-payload", target_said),
		std::format("the text crossed from one client to the other ({})",
			target.since(target_said)));
	check(source.said_line("SENT text/plain") && source.said_line("DROP PERFORMED"),
		std::format("the source was asked for the text and told the drop was performed ({})",
			source.since(0)));
	check(source.said_line("FINISHED") && !source.said_line("CANCELLED"),
		"and that the drop finished, not that the drag was cancelled");
	check(!server->input.dnd.icon().has_value(), "no drag is left in the compositor");
	return after(300);
}

// A second drag, let go on empty canvas: cancelled.
Result drag_onto_nothing() {
	source.stop();
	check(source.start_client("CANVAS_DRAG_SOURCE_CLIENT"), "a second drag source started");
	return after(500);
}

Result second_source_mapped() {
	if (auto wait = wait_for(source.said_line("MAPPED") && titled("drag-source") != nullptr)) {
		return *wait;
	}
	View *from = titled("drag-source");
	// Opened beside the other windows by the placement; moved to open ground.
	from->translate(0, static_cast<int>(output().viewport().y + 60 - from->frame_rect().y));
	target_said = target.said().size();
	return after(500);
}

Result press_on_the_second() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	Point press = on_screen(*titled("drag-source"), 100, 70);
	move_to(press.x, press.y);
	button(BTN_LEFT, true);
	return after(300);
}

Result let_go_on_nothing() {
	if (auto wait = wait_for(source.said_line("DRAG STARTED"))) {
		return *wait;
	}
	Point press = on_screen(*titled("drag-source"), 100, 70);
	move_to(press.x + 5, press.y + 5);
	move_to(screen_w - 20, screen_h - 20);
	button(BTN_LEFT, false);
	return after(300);
}

Result nothing_took_it() {
	if (auto wait = wait_for(source.said_line("CANCELLED"))) {
		return *wait;
	}
	check(source.said_line("CANCELLED") && !source.said_line("FINISHED"),
		"a drop on empty canvas cancelled the drag");
	check(!target.said_line("DROPPED", target_said), "and the target received nothing");
	source.stop();
	check(stale_source.start_client("CANVAS_DRAG_SOURCE_CLIENT", {"--stale"}),
		"a source that asks with a serial never issued started");
	return after(500);
}

// A drag started with a serial that was never issued is refused.
Result stale_source_mapped() {
	if (auto wait = wait_for(stale_source.said_line("MAPPED") && titled("drag-source") != nullptr)) {
		return *wait;
	}
	View *from = titled("drag-source");
	from->translate(0, static_cast<int>(output().viewport().y + 60 - from->frame_rect().y));
	target_said = target.said().size();
	return after(500);
}

Result press_on_the_stale() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	View *from = titled("drag-source");
	Point press = on_screen(*from, 100, 70);
	move_to(press.x, press.y);
	button(BTN_LEFT, true);
	button(BTN_LEFT, false);
	return after(400);
}

Result stale_refused() {
	if (auto wait = wait_for(stale_source.said_line("CANCELLED"))) {
		return *wait;
	}
	check(stale_source.said_line("DRAG STARTED") && stale_source.said_line("CANCELLED"),
		"a drag started with a serial the compositor never issued was cancelled");
	check(!target.said_line("ENTER", target_said), "and no window was offered it");
	check(!server->input.dnd.icon().has_value(), "the compositor holds no drag");
	return finish();
}

} // namespace

int main() {
	if (!begin("dragdrop", {"CANVAS_DRAG_SOURCE_CLIENT", "CANVAS_DROP_TARGET_CLIENT"})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	return run(options, {
		{"clients start", clients_start, true},
		{"windows apart", windows_apart, true},
		{"press on the source", press_on_the_source},
		{"drag to the target", drag_to_the_target},
		{"dropped", dropped},
		{"the text crossed", the_text_crossed},
		{"drag onto nothing", drag_onto_nothing},
		{"second source mapped", second_source_mapped},
		{"press on the second", press_on_the_second},
		{"let go on nothing", let_go_on_nothing},
		{"nothing took it", nothing_took_it},
		{"stale source mapped", stale_source_mapped},
		{"press on the stale", press_on_the_stale},
		{"stale refused", stale_refused},
	});
}
