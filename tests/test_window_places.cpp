// Unit tests for src/restore/window_places.cpp: how the saved windows are
// grouped into apps and their launches counted by distinct process, the
// matching of a window to its place by the app's own name for it, then by the
// launch trace, then by the app id, a matching title first, each place taken
// once, a failed app's places dropped, the end dropping the rest, when the
// places left no longer hold a restore, and which apps still wait for a
// window. Run via `meson test` (test 'window-places').

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "restore/saved_session.h"
#include "restore/window_places.h"

namespace {

using unit::check;
using restore::Place;
using restore::SavedWindow;
using restore::WindowPlaces;

SavedWindow window(std::string app_id, std::string title, int x = 0, std::size_t process = 0) {
	SavedWindow saved;
	saved.app_id = std::move(app_id);
	saved.title = std::move(title);
	saved.box = {x, 0, 100, 100};
	saved.process = process;
	return saved;
}

// The entry rule's part the matching needs: two app ids naming one entry are
// one key. "Navigator" and "firefox" name the one entry; the rest name none.
std::string key_of(std::string_view app_id) {
	if (app_id == "Navigator" || app_id == "firefox") {
		return "firefox";
	}
	return std::string{app_id};
}

// Topmost first: firefox "mail", a foot "build", Navigator "docs", foot "logs",
// foot "build" again, a window of an app with no app id: no place of its own,
// which nothing could match.
std::vector<SavedWindow> saved() {
	return {
		window("firefox", "mail", 0),
		window("foot", "build", 1),
		window("Navigator", "docs", 2),
		window("foot", "logs", 3),
		window("foot", "build", 4),
		window("", "untitled", 5),
	};
}

// The protocol's names hold no place's state, unless a test says one does.
bool none_named(std::string_view, const SavedWindow &) {
	return false;
}

int x_of(const std::optional<Place> &place) {
	return place.has_value() ? place->window.box.x : -1;
}

void test_apps() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of, none_named);
	check(places.size() == 5, "every saved window with an app id has a place");
	const std::vector<restore::SavedApp> &apps = places.apps();
	check(apps.size() == 2, "the apps are the keys: firefox and foot; no window of no app id");
	if (apps.size() != 2) {
		return;
	}
	check(apps[0].key == "firefox" && apps[1].key == "foot",
		"they follow the order the apps first appear in");
	check(apps[0].token == 0 && apps[1].token == 1,
		"each app's token is its number in that order");
	check(apps[0].app_id == "firefox",
		"the app id a relaunch names is the first saved of the entry's app ids");

	WindowPlaces nobody;
	check(nobody.empty() && nobody.apps().empty(), "no windows, no apps, no places");
}

void test_launches_count_distinct_processes() {
	// foot: two windows of the one process a `--count=2` launch opens, one
	// launch to relaunch both. firefox: two windows of two separate processes,
	// each a terminal's own launch.
	std::vector<SavedWindow> windows = {
		window("foot", "build", 0, 11),
		window("foot", "logs", 1, 11),
		window("firefox", "one", 2, 21),
		window("firefox", "two", 3, 22),
	};
	WindowPlaces places(windows, key_of, none_named);
	const std::vector<restore::SavedApp> &apps = places.apps();
	check(apps.size() == 2, "the two app ids are the two apps");
	if (apps.size() != 2) {
		return;
	}
	check(apps[0].key == "foot" && apps[0].launches == 1,
		"two windows of the one process relaunch once");
	check(apps[1].key == "firefox" && apps[1].launches == 2,
		"two windows of two processes relaunch once each");
}

void test_trace_first() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of, none_named);
	const std::size_t foot = places.apps()[1].token;
	// A traced window takes its app's place whatever its own app id is.
	std::optional<Place> place = places.take_traced(foot, "something else");
	check(x_of(place) == 1, "a traced window takes its app's next place when no title matches");
	check(place.has_value() && place->stack == 1, "with the place it stood at in the stack");
	check(places.size() == 4, "and the place is gone");
	place = places.take_traced(foot, "build");
	check(x_of(place) == 4, "the place whose title equals the window's comes first");
	place = places.take_traced(foot, "build");
	check(x_of(place) == 3, "each place is taken once: the build already given is not given again");
	place = places.take_traced(foot, "build");
	check(!place.has_value(), "an app with no place left gives none");
	check(places.size() == 2, "the other apps' places stay");
}

void test_by_app_id() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of, none_named);
	std::optional<Place> place = places.take_by_key("foot", "logs");
	check(x_of(place) == 3, "a window of a waiting app id takes the place with its title");
	place = places.take_by_key("foot", "no such title");
	check(x_of(place) == 1, "else the app's next place");
	place = places.take_by_key(key_of("Navigator"), "mail");
	check(x_of(place) == 0, "an app id naming the entry of another takes that app's places");
	place = places.take_by_key("firefox", "docs");
	check(x_of(place) == 2, "and so does the other one, with its title first");
	check(!places.take_by_key("firefox", "docs").has_value(), "each place once");
	check(!places.take_by_key("unknown", "x").has_value(), "an app id with no place takes none");
	check(!places.take_by_key("", "untitled").has_value(),
		"an empty app id is no app's name: the window is not matched by it");
	check(places.size() == 1, "what nobody took stays");
}

void test_trace_does_not_take_other_apps() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of, none_named);
	const std::size_t firefox = places.apps()[0].token;
	check(x_of(places.take_traced(firefox, "build")) == 0,
		"a title that only another app saved gives nothing of that app");
	check(places.size() == 4, "and the place is taken");
	check(x_of(places.take_traced(firefox, "x")) == 2, "the app's other windows are its own places");
}

void test_drop_and_end() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of, none_named);
	places.drop(places.apps()[1].token);
	check(places.size() == 2, "a failed app's places are dropped");
	check(!places.take_by_key("foot", "build").has_value(),
		"and a window of it takes none");
	check(x_of(places.take_by_key("firefox", "mail")) == 0, "the other apps come back");
	places.clear();
	check(places.empty() && places.size() == 0, "the end drops every place left");
	check(!places.take_by_key("firefox", "docs").has_value(), "a window after it is a new one");
	check(!places.take_traced(0, "docs").has_value(), "traced or not");
}

// The app's own name for a window gives back the state of exactly one place of
// its app, whatever its title: the box, mode, minimized and slice decide.
void test_by_name() {
	std::vector<SavedWindow> windows = saved();
	windows[4].mode = WindowMode::maximized;
	WindowPlaces places(windows, key_of, none_named);
	SavedWindow named = window("foot", "other title", 4);
	check(!places.take_named("foot", named).has_value(),
		"a state no place of the app holds takes none (mode differs)");
	named.mode = WindowMode::maximized;
	check(!places.take_named("firefox", named).has_value(),
		"nor does another app's place answer to it");
	check(!places.take_named("", named).has_value(), "an empty key is no app's");
	check(x_of(places.take_named("foot", named)) == 4,
		"the place whose state is the name's is taken, whatever its title");
	check(places.size() == 4, "and only that one");
	check(!places.take_named("foot", named).has_value(), "a place is taken once");

	SavedWindow seated = window("foot", "build", 1);
	seated.seat = restore::SavedSeat{.desktop = 2, .slice = {0, 0, 0.5, 1}};
	check(!places.take_named("foot", seated).has_value(),
		"a slice the place did not hold is not its state");
	check(x_of(places.take_named("foot", window("foot", "", 1))) == 1,
		"the next place of the app by its own state");
}

// firefox and foot reopened, gimp with no entry, calc autostarted: none of the
// windows of the last two came from a launch.
std::vector<SavedWindow> saved_with_unreopened() {
	return {
		window("firefox", "mail", 0),
		window("gimp", "image", 1),
		window("foot", "build", 2),
		window("calc", "sum", 3),
		window("", "untitled", 4),
	};
}

void test_settled() {
	std::vector<SavedWindow> windows = saved_with_unreopened();
	WindowPlaces nothing_reopened(windows, key_of, none_named);
	check(nothing_reopened.size() == 4, "the window with no app id has no place");
	check(!nothing_reopened.settled(), "with no app reopened every place left holds the restore");
	nothing_reopened.take_by_key("calc", "sum");
	nothing_reopened.take_by_key("gimp", "image");
	nothing_reopened.take_by_key("firefox", "mail");
	check(!nothing_reopened.settled(), "to the last one");
	nothing_reopened.take_by_key("foot", "build");
	check(nothing_reopened.settled(), "none left, none holds it");

	WindowPlaces places(windows, key_of, none_named);
	for (const restore::SavedApp &app : places.apps()) {
		if (app.key == "firefox" || app.key == "foot") {
			places.mark_reopened(app.token);
		}
	}
	const std::size_t firefox = places.apps()[0].token;
	const std::size_t foot = places.apps()[2].token;
	check(!places.settled(), "the places of the reopened apps hold the restore");
	check(x_of(places.take_traced(firefox, "mail")) == 0, "firefox's window comes");
	check(!places.settled(), "foot's is not back");
	check(x_of(places.take_traced(foot, "build")) == 2, "foot's window comes");
	check(places.settled(), "every reopened app has its windows back");
	check(places.size() == 2 && !places.empty(),
		"the places of gimp and the autostarted app are still there until the restore ends");
	check(x_of(places.take_by_key("gimp", "image")) == 1, "and still taken by a window");

	WindowPlaces failed(windows, key_of, none_named);
	failed.drop(failed.apps()[0].token);
	check(!failed.settled(), "an app that failed to start is not reopened: the others' places hold");
}

// A place whose state a name of the protocol holds keeps the restore waiting
// though its app was not reopened: the app asks for the window back.
void test_named_places_hold_the_restore() {
	std::vector<SavedWindow> windows = saved_with_unreopened();
	auto gimp_named = [](std::string_view key, const SavedWindow &window) {
		return key == "gimp" && window.box.x == 1;
	};
	WindowPlaces places(windows, key_of, gimp_named);
	for (const restore::SavedApp &app : places.apps()) {
		if (app.key == "firefox" || app.key == "foot") {
			places.mark_reopened(app.token);
		}
	}
	places.take_by_key("firefox", "mail");
	places.take_by_key("foot", "build");
	check(!places.settled(), "gimp's window is asked back by name: it holds the restore");
	check(x_of(places.take_named("gimp", window("gimp", "", 1))) == 1, "and comes by that name");
	check(places.settled(), "then every place that held the restore is taken");

	WindowPlaces nothing_reopened(windows, key_of, gimp_named);
	nothing_reopened.take_by_key("firefox", "mail");
	nothing_reopened.take_by_key("foot", "build");
	nothing_reopened.take_by_key("calc", "sum");
	check(!nothing_reopened.settled(), "with no app reopened every place left holds it, a named one too");
}

// The apps with a place left, in the order they were saved: what a client that
// starts an app of its own reads to know whether a window of it is expected.
void test_waiting() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of, none_named);
	check((places.waiting() == std::vector<std::string>{"firefox", "foot"}),
		"every app with a place, in the order the apps were saved");
	places.take_by_key("foot", "build");
	check((places.waiting() == std::vector<std::string>{"firefox", "foot"}), "an app with places left still waits");
	places.take_by_key("foot", "build");
	places.take_by_key("foot", "logs");
	check((places.waiting() == std::vector<std::string>{"firefox"}), "an app with its last place taken waits no more");
	places.drop(places.apps()[0].token);
	check(places.waiting().empty(), "a failed app's dropped places wait for nothing");
	WindowPlaces nobody;
	check(nobody.waiting().empty(), "no places, nothing waited for");
	WindowPlaces ended(windows, key_of, none_named);
	ended.clear();
	check(ended.waiting().empty(), "the end drops every place");
}

// The names' app ids are keyed once, as the states are made, however many
// places then ask: a key is a search of the desktop entries.
void test_named_states_key_each_name_once() {
	std::vector<restore::AppSession> sessions = {
		{.id = "a", .toplevels = {{.name = "one", .window = window("Navigator", "", 1)},
			{.name = "two", .window = window("foot", "", 2)}}},
		{.id = "b", .toplevels = {{.name = "three", .window = window("gimp", "", 3)}}},
	};
	int keyed = 0;
	auto counting = [&keyed](std::string_view app_id) {
		keyed++;
		return key_of(app_id);
	};
	restore::NamedStates named(restore::AppSessions(sessions), counting);
	check(keyed == 3, "every name's app id is keyed once, as the states are made");

	std::vector<SavedWindow> windows = saved();
	auto asks = [&named](std::string_view key, const SavedWindow &window) {
		return named.holds(key, window);
	};
	WindowPlaces places(windows, key_of, asks);
	for (int i = 0; i < 20; i++) {
		named.holds("foot", window("foot", "", i));
	}
	check(keyed == 3, "and no more however many places ask");

	check(named.holds("firefox", window("firefox", "", 1)),
		"a name of Navigator holds the state of a place of firefox: one key");
	check(!named.holds("firefox", window("firefox", "", 2)), "not another state");
	check(named.holds("foot", window("foot", "", 2)), "foot's name holds foot's state");
	check(!named.holds("foot", window("foot", "", 1)), "not the state of another app's name");
	check(named.holds("gimp", window("gimp", "other title", 3)), "the title is no name's");
	check(!restore::NamedStates().holds("foot", window("foot", "", 2)), "no names, none held");
}

} // namespace

int main() {
	test_apps();
	test_launches_count_distinct_processes();
	test_trace_first();
	test_by_app_id();
	test_trace_does_not_take_other_apps();
	test_drop_and_end();
	test_by_name();
	test_settled();
	test_named_places_hold_the_restore();
	test_waiting();
	test_named_states_key_each_name_once();
	return unit::summary();
}
