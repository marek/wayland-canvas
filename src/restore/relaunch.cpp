#include "restore/relaunch.h"

#include <sys/types.h>

#include "apps/apps.h"
#include "apps/autostart.h"
#include "core/wlr.h"

RelaunchDecision decide_relaunch(std::string_view app_id, std::span<const App> entries,
		std::span<const App> autostart) {
	const App *entry = find_entry(entries, app_id);
	if (autostarted(autostart, app_id, entry)) {
		return {.outcome = Relaunched::autostarted};
	}
	if (entry == nullptr) {
		return {.outcome = Relaunched::no_entry};
	}
	return {.outcome = Relaunched::launched, .entry = entry};
}

std::vector<Relaunched> relaunch(std::span<const RelaunchApp> apps, EntryLookup &entries,
		Launches &launches) {
	entries.refresh();
	const std::vector<App> autostart = autostart_entries();
	std::vector<Relaunched> results;
	results.reserve(apps.size());
	for (const RelaunchApp &app : apps) {
		const RelaunchDecision decision = decide_relaunch(app.app_id, entries.entries(), autostart);
		if (decision.entry == nullptr) {
			results.push_back(decision.outcome);
			continue;
		}
		const pid_t pid = launch(*decision.entry);
		if (pid <= 0) {
			wlr_log(WLR_ERROR, "restore: could not start %s for %.*s", decision.entry->id.c_str(),
				static_cast<int>(app.app_id.size()), app.app_id.data());
			results.push_back(Relaunched::failed);
			continue;
		}
		launches.add_restore(pid, app.token);
		results.push_back(Relaunched::launched);
	}
	return results;
}
