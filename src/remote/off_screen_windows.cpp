#include "remote/off_screen_windows.h"

#include <algorithm>

namespace remote {

OffScreenWindows::OffScreenWindows(OffScreenEvents &events, HoldClock &clock, unsigned timeout_ms)
	: events_(events), clock_(clock), timeout_ms_(timeout_ms) {}

void OffScreenWindows::list(std::span<const WindowStanding> windows) {
	std::erase_if(records_, [&](const auto &record) {
		return !std::ranges::contains(windows, record.first, &WindowStanding::window);
	});
	for (const WindowStanding &standing : windows) {
		Record &record = records_[standing.window];
		record.hidden = standing.hidden;
		switch (record.place) {
		case Place::shown:
			if (standing.hidden) {
				record.place = Place::away;
				events_.minimize(standing.window);
			}
			break;
		case Place::away:
			if (!standing.hidden) {
				record.place = Place::shown;
				events_.show_again(standing.window);
			}
			break;
		case Place::restoring:
			if (!standing.hidden) {
				record.place = Place::shown;
			}
			break;
		}
	}
}

void OffScreenWindows::configured(std::int64_t window, bool activated) {
	const auto found = records_.find(window);
	if (found == records_.end()) {
		return;
	}
	Record &record = found->second;
	const bool was_active = record.active;
	record.active = activated;
	if (record.place == Place::away && activated && !was_active) {
		record.place = Place::restoring;
		record.answered = false;
		events_.restore_on_mac(window);
	}
}

void OffScreenWindows::raise_answered(std::int64_t window, bool worked) {
	const auto found = records_.find(window);
	if (found == records_.end() || found->second.place != Place::restoring) {
		return;
	}
	if (!worked) {
		as_listed(window, found->second);
		return;
	}
	found->second.answered = true;
	clock_.after(timeout_ms_, [this] { expire(); });
}

void OffScreenWindows::as_listed(std::int64_t window, Record &record) {
	record.answered = false;
	if (!record.hidden) {
		record.place = Place::shown;
		return;
	}
	record.place = Place::away;
	events_.minimize(window);
}

void OffScreenWindows::expire() {
	for (auto &[window, record] : records_) {
		if (record.place == Place::restoring && record.answered) {
			as_listed(window, record);
		}
	}
}

} // namespace remote
