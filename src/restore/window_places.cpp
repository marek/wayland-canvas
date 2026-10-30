#include "restore/window_places.h"

#include <algorithm>
#include <utility>

namespace restore {

WindowPlaces::WindowPlaces(std::span<const SavedWindow> windows, KeyOf key_of) {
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
		}
		waiting_.push_back({known->token, {.window = window, .stack = stack}});
	}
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
		const SavedWindow &window = waiting.place.window;
		return apps_[waiting.app].key == key && window.box == named.box
			&& window.mode == named.mode && window.minimized == named.minimized
			&& window.seat == named.seat;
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
	return std::ranges::none_of(waiting_,
		[this](const Waiting &place) { return apps_[place.app].reopened; });
}

} // namespace restore
