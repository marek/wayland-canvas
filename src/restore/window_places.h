#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "restore/app_sessions.h"
#include "restore/saved_session.h"
#include "windows/launches.h"

namespace restore {

// A saved window waiting for the window that takes its place.
struct Place {
	SavedWindow window;
	// Where the window stood in the saved stacking order, 0 topmost.
	std::size_t stack = 0;
};

// One app of a saved session: its windows' app ids, as many as name one
// desktop entry, are one app.
struct SavedApp {
	// What its relaunch carries, and what the launch trace answers for its
	// windows.
	RestoreToken token = 0;
	// What windows of the app are found by: the entry its app ids name, else
	// the app id itself.
	std::string key;
	// The first of its app ids, in the order saved: the one the relaunch names.
	std::string app_id;
	// How many of its own processes are saved: its relaunch runs this many
	// times, each opening the windows of one process to claim their place.
	std::size_t launches = 0;
	// The restore started it: until its places are taken the restore waits.
	bool reopened = false;
};

// Whether two saved windows are in the state a name of the protocol holds: the
// box, mode, minimized and seat. The title and the focus are no name's.
bool same_state(const SavedWindow &a, const SavedWindow &b);

// Whether the window `named` is the state a name of the protocol holds for an
// app whose windows are found by `key`.
using NamedState = std::function_ref<bool(std::string_view key, const SavedWindow &window)>;

// The places a restore at login keeps for the windows that have not come back
// yet (docs/intents/workspace/restore-at-login.md), and the rules that give a
// window its place: its app's next place by the launch trace, else a place of
// its app id, each time the one whose saved title equals the window's first.
// Each place is taken once. Free of the live canvas.
class WindowPlaces {
public:
	// The key an app id goes by.
	using KeyOf = std::function_ref<std::string(std::string_view app_id)>;

	WindowPlaces() = default;
	// The places of `windows`, topmost first, grouped into apps by `key_of` in
	// the order the apps first appear; a place is named when `named` says a
	// name of the protocol holds its state. A window with no app id has no
	// place: nothing could match it.
	WindowPlaces(std::span<const SavedWindow> windows, KeyOf key_of, NamedState named);

	const std::vector<SavedApp> &apps() const { return apps_; }

	// The place of the app whose windows are found by `key` that the app's own
	// name for the window gave back: the one whose box, mode, minimized and
	// seat are the ones saved under the name (`named`); none when no place
	// of the app says so, or for an empty key.
	std::optional<Place> take_named(std::string_view key, const SavedWindow &named);
	// The next place of the app `token` names for a window titled `title`;
	// none when the app has no place left.
	std::optional<Place> take_traced(RestoreToken token, std::string_view title);
	// The next place of the app whose windows are found by `key`; none for an
	// empty key, which is no app's name.
	std::optional<Place> take_by_key(std::string_view key, std::string_view title);

	// The app's places go: its launch failed.
	void drop(RestoreToken token);
	// The restore started the app `token` names.
	void mark_reopened(RestoreToken token) { apps_[token].reopened = true; }
	// Every place left goes: the restore is over.
	void clear() { waiting_.clear(); }

	bool empty() const { return waiting_.empty(); }
	std::size_t size() const { return waiting_.size(); }
	// Every place of the apps the restore started has its window; the places
	// of the others do not hold the restore, since nothing says when their
	// windows come, unless a name of the protocol holds one: its app has asked
	// for the window back. With no app started, every place left holds it.
	bool settled() const;
	// The keys of the apps that have a place left, in the order the apps were
	// saved.
	std::vector<std::string> waiting() const;

private:
	struct Waiting {
		RestoreToken app;
		Place place;
		// A name of the protocol holds the place's state.
		bool named = false;
	};

	// The place of the first of `waiting_` that `of_app` holds true for, its
	// title equal to `title` before any other.
	template <typename Pred>
	std::optional<Place> take(Pred of_app, std::string_view title);

	std::vector<SavedApp> apps_;
	// In the saved order.
	std::vector<Waiting> waiting_;
};

// The states the apps' own names for their windows hold, each under the key
// its app id goes by. The keys are worked out when this is made, once for
// every name, so asking whether a place is named is a comparison and never
// another search for the app's entry.
class NamedStates {
public:
	NamedStates() = default;
	NamedStates(const AppSessions &sessions, WindowPlaces::KeyOf key_of);

	// Whether a name in a session of an app found by `key` holds the state of
	// `window`.
	bool holds(std::string_view key, const SavedWindow &window) const;

private:
	struct Entry {
		std::string key;
		SavedWindow window;
	};
	std::vector<Entry> entries_;
};

} // namespace restore
