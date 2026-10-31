#include "restore/window_places.h"

#include <algorithm>
#include <set>
#include <utility>

namespace restore {

WindowPlaces::WindowPlaces(std::span<const SavedWindow> windows, KeyOf key_of, NamedState named) {
	// Which of each app's processes have already been seen, by the app's
	// token: a second window of a process already counted claims no new
	// launch.
	std::vector<std::set<std::size_t>> seen_processes;
	for (std::size_t stack = 0; stack < windows.size(); stack++) {
		const SavedWindow &window = windows[stack];
		if (window.app_id.empty()) {
			continue;
		}
		std::string key = key_of(window.app_id);
		auto known = std::ranges::find(apps_, key, &SavedApp::key);
		if (known == apps_.end()) {
			apps_.push_back({.token = apps_.size(), .key = key, .app_id = window.app_id});
			known = apps_.end() - 1;
			seen_processes.emplace_back();
		}
		if (seen_processes[known->token].insert(window.process).second) {
			known->launches++;
		}
		waiting_.push_back({.app = known->token, .place = {.window = window, .stack = stack},
			.named = named(key, window)});
	}
}

bool same_state(const SavedWindow &a, const SavedWindow &b) {
	return a.box == b.box && a.mode == b.mode && a.minimized == b.minimized && a.seat == b.seat;
}

NamedStates::NamedStates(const AppSessions &sessions, WindowPlaces::KeyOf key_of) {
	for (const AppSession &session : sessions.all()) {
		for (const SavedToplevel &toplevel : session.toplevels) {
			entries_.push_back({.key = key_of(toplevel.window.app_id), .window = toplevel.window});
		}
	}
}

bool NamedStates::holds(std::string_view key, const SavedWindow &window) const {
	return std::ranges::any_of(entries_, [&](const Entry &entry) {
		return entry.key == key && same_state(entry.window, window);
	});
}

template <typename Pred>
std::optional<Place> WindowPlaces::take(Pred of_app, std::string_view title) {
	auto taken = waiting_.end();
	for (auto it = waiting_.begin(); it != waiting_.end(); ++it) {
		if (!of_app(it->app)) {
			continue;
		}
		if (it->place.window.title == title) {
			taken = it;
			break;
		}
		if (taken == waiting_.end()) {
			taken = it;
		}
	}
	if (taken == waiting_.end()) {
		return std::nullopt;
	}
	Place place = std::move(taken->place);
	waiting_.erase(taken);
	return place;
}

std::optional<Place> WindowPlaces::take_named(std::string_view key, const SavedWindow &named) {
	if (key.empty()) {
		return std::nullopt;
	}
	auto taken = std::ranges::find_if(waiting_, [this, key, &named](const Waiting &waiting) {
		return apps_[waiting.app].key == key && same_state(waiting.place.window, named);
	});
	if (taken == waiting_.end()) {
		return std::nullopt;
	}
	Place place = std::move(taken->place);
	waiting_.erase(taken);
	return place;
}

std::optional<Place> WindowPlaces::take_traced(RestoreToken token, std::string_view title) {
	return take([token](RestoreToken app) { return app == token; }, title);
}

std::optional<Place> WindowPlaces::take_by_key(std::string_view key, std::string_view title) {
	if (key.empty()) {
		return std::nullopt;
	}
	return take([this, key](RestoreToken app) { return apps_[app].key == key; }, title);
}

void WindowPlaces::drop(RestoreToken token) {
	std::erase_if(waiting_, [token](const Waiting &place) { return place.app == token; });
}

bool WindowPlaces::settled() const {
	if (!std::ranges::any_of(apps_, &SavedApp::reopened)) {
		return waiting_.empty();
	}
	return std::ranges::none_of(waiting_, [this](const Waiting &place) {
		return place.named || apps_[place.app].reopened;
	});
}

std::vector<std::string> WindowPlaces::waiting() const {
	std::vector<std::string> keys;
	for (const SavedApp &app : apps_) {
		bool left = std::ranges::any_of(waiting_,
			[&app](const Waiting &place) { return place.app == app.token; });
		if (left) {
			keys.push_back(app.key);
		}
	}
	return keys;
}

} // namespace restore
