#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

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
};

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
	// the order the apps first appear.
	WindowPlaces(std::span<const SavedWindow> windows, KeyOf key_of);

	const std::vector<SavedApp> &apps() const { return apps_; }

	// The next place of the app `token` names for a window titled `title`;
	// none when the app has no place left.
	std::optional<Place> take_traced(RestoreToken token, std::string_view title);
	// The next place of the app whose windows are found by `key`; none for an
	// empty key, which is no app's name.
	std::optional<Place> take_by_key(std::string_view key, std::string_view title);

	// The app's places go: its launch failed.
	void drop(RestoreToken token);
	// Every place left goes: the restore is over.
	void clear() { waiting_.clear(); }

	bool empty() const { return waiting_.empty(); }
	std::size_t size() const { return waiting_.size(); }

private:
	struct Waiting {
		RestoreToken app;
		Place place;
	};

	// The place of the first of `waiting_` that `of_app` holds true for, its
	// title equal to `title` before any other.
	template <typename Pred>
	std::optional<Place> take(Pred of_app, std::string_view title);

	std::vector<SavedApp> apps_;
	// In the saved order.
	std::vector<Waiting> waiting_;
};

} // namespace restore
