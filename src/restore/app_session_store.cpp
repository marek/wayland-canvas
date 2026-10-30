#include "restore/app_session_store.h"

#include "core/config.h"
#include "restore/state_file.h"

namespace restore {

AppSessionStore::AppSessionStore(std::string directory) : directory_(std::move(directory)) {}

AppSessions AppSessionStore::load() const {
	std::optional<std::string> text = read_state_text(path());
	if (!text.has_value()) {
		return {};
	}
	std::expected<AppSessions, std::string> sessions = app_sessions_from_json(*text);
	if (!sessions.has_value()) {
		set_aside(path(), sessions.error());
		return {};
	}
	return std::move(*sessions);
}

bool AppSessionStore::save(const AppSessions &sessions, fs::Flush flush) const {
	return write_state_text(directory_, path(), to_json(sessions), flush);
}

std::string AppSessionStore::path() const {
	return directory_ + "/" + config::app_sessions_file;
}

} // namespace restore
