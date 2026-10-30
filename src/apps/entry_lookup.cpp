#include "apps/entry_lookup.h"

#include <array>
#include <string_view>

#include "core/text.h"

namespace {

constexpr std::string_view desktop_suffix = ".desktop";

std::string_view last_part(std::string_view id) {
	const std::size_t dot = id.rfind('.');
	return dot == std::string_view::npos ? id : id.substr(dot + 1);
}

using Step = bool (*)(const App &app, std::string_view app_id);

// In the order they answer.
constexpr std::array<Step, 5> steps{
	[](const App &app, std::string_view app_id) { return entry_id(app) == app_id; },
	[](const App &app, std::string_view app_id) {
		return text::ci_equal(entry_id(app), app_id);
	},
	[](const App &app, std::string_view app_id) { return app.startup_wm_class == app_id; },
	[](const App &app, std::string_view app_id) {
		return text::ci_equal(app.startup_wm_class, app_id);
	},
	[](const App &app, std::string_view app_id) {
		return text::ci_equal(last_part(entry_id(app)), app_id);
	},
};

} // namespace

std::string_view entry_id(const App &app) {
	std::string_view id = app.id;
	if (id.ends_with(desktop_suffix)) {
		id.remove_suffix(desktop_suffix.size());
	}
	return id;
}

const App *find_entry(std::span<const App> entries, std::string_view app_id) {
	if (app_id.empty()) {
		return nullptr;
	}
	for (const Step step : steps) {
		const App *found = nullptr;
		for (const App &app : entries) {
			if (step(app, app_id)
					&& (found == nullptr || entry_id(app) < entry_id(*found))) {
				found = &app;
			}
		}
		if (found != nullptr) {
			return found;
		}
	}
	return nullptr;
}

void EntryLookup::refresh() {
	if (apps_.stale()) {
		apps_.load();
	}
}

const App *EntryLookup::find(std::string_view app_id) const {
	return find_entry(apps_.entries(), app_id);
}
