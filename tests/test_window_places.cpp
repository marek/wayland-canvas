// Unit tests for src/restore/window_places.cpp: how the saved windows are
// grouped into apps, and the matching of a window to its place by the launch
// trace, then by the app id, a matching title first, each place taken once, a
// failed app's places dropped and the end dropping the rest. Run via `meson
// test` (test 'window-places').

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

SavedWindow window(std::string app_id, std::string title, int x = 0) {
	SavedWindow saved;
	saved.app_id = std::move(app_id);
	saved.title = std::move(title);
	saved.box = {x, 0, 100, 100};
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
// foot "build" again, a window of an app with no app id.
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

int x_of(const std::optional<Place> &place) {
	return place.has_value() ? place->window.box.x : -1;
}

void test_apps() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of);
	check(places.size() == 6, "every saved window has a place");
	const std::vector<restore::SavedApp> &apps = places.apps();
	check(apps.size() == 3, "the apps are the keys: firefox, foot, and the one with no app id");
	if (apps.size() != 3) {
		return;
	}
	check(apps[0].key == "firefox" && apps[1].key == "foot" && apps[2].key.empty(),
		"they follow the order the apps first appear in");
	check(apps[0].token == 0 && apps[1].token == 1 && apps[2].token == 2,
		"each app's token is its number in that order");
	check(apps[0].app_id == "firefox",
		"the app id a relaunch names is the first saved of the entry's app ids");

	WindowPlaces nobody;
	check(nobody.empty() && nobody.apps().empty(), "no windows, no apps, no places");
}

void test_trace_first() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of);
	const std::size_t foot = places.apps()[1].token;
	// A traced window takes its app's place whatever its own app id is.
	std::optional<Place> place = places.take_traced(foot, "something else");
	check(x_of(place) == 1, "a traced window takes its app's next place when no title matches");
	check(place.has_value() && place->stack == 1, "with the place it stood at in the stack");
	check(places.size() == 5, "and the place is gone");
	place = places.take_traced(foot, "build");
	check(x_of(place) == 4, "the place whose title equals the window's comes first");
	place = places.take_traced(foot, "build");
	check(x_of(place) == 3, "each place is taken once: the build already given is not given again");
	place = places.take_traced(foot, "build");
	check(!place.has_value(), "an app with no place left gives none");
	check(places.size() == 3, "the other apps' places stay");
}

void test_by_app_id() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of);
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
	check(places.size() == 2, "what nobody took stays");
}

void test_trace_does_not_take_other_apps() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of);
	const std::size_t firefox = places.apps()[0].token;
	check(x_of(places.take_traced(firefox, "build")) == 0,
		"a title that only another app saved gives nothing of that app");
	check(places.size() == 5, "and the place is taken");
	check(x_of(places.take_traced(firefox, "x")) == 2, "the app's other windows are its own places");
}

void test_drop_and_end() {
	std::vector<SavedWindow> windows = saved();
	WindowPlaces places(windows, key_of);
	places.drop(places.apps()[1].token);
	check(places.size() == 3, "a failed app's places are dropped");
	check(!places.take_by_key("foot", "build").has_value(),
		"and a window of it takes none");
	check(x_of(places.take_by_key("firefox", "mail")) == 0, "the other apps come back");
	places.clear();
	check(places.empty() && places.size() == 0, "the end drops every place left");
	check(!places.take_by_key("firefox", "docs").has_value(), "a window after it is a new one");
	check(!places.take_traced(0, "docs").has_value(), "traced or not");
}

} // namespace

int main() {
	test_apps();
	test_trace_first();
	test_by_app_id();
	test_trace_does_not_take_other_apps();
	test_drop_and_end();
	return unit::summary();
}
