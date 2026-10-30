#include "restore/session_store.h"

#include <unistd.h>

#include <cstdio>
#include <cstdlib>

#include "core/config.h"
#include "core/fs.h"
#include "core/wlr.h"

namespace restore {

std::string state_directory() {
	std::string base;
	if (const char *xdg = getenv("XDG_STATE_HOME"); xdg != nullptr && xdg[0] == '/') {
		base = xdg;
	} else if (const char *home = getenv("HOME"); home != nullptr && home[0] == '/') {
		base = std::string(home) + "/.local/state";
	} else {
		return {};
	}
	return base + "/" + config::session_state_dir;
}

SessionStore::SessionStore(std::string directory) : directory_(std::move(directory)) {}

std::optional<SavedSession> SessionStore::login(settings::RestoreChoice choice) {
	std::optional<SavedSession> current = read(path(config::session_file));
	std::optional<SavedSession> saved = read(path(config::saved_session_file));
	if (saved.has_value()) {
		saved_at_ = saved->saved_at;
	}
	std::optional<bool> reopen = current.has_value() ? current->reopen : std::nullopt;
	if (reopen.has_value()) {
		// Used once: the logins after this one follow the choice again.
		SavedSession dropped = *current;
		dropped.reopen.reset();
		write(config::session_file, dropped);
		current->reopen.reset();
	}
	if (reopen.has_value() && *reopen) {
		return current;
	}
	if (choice == settings::RestoreChoice::saved) {
		return saved;
	}
	if (!reopen.has_value() && choice == settings::RestoreChoice::logout) {
		return current;
	}
	return std::nullopt;
}

bool SessionStore::keep(SavedSession state) {
	if (frozen_) {
		return false;
	}
	state.reopen.reset();
	return write(config::session_file, state);
}

bool SessionStore::end(SavedSession state, std::optional<bool> reopen) {
	if (frozen_) {
		return false;
	}
	frozen_ = true;
	state.reopen = reopen;
	return write(config::session_file, state);
}

bool SessionStore::frozen() const {
	return frozen_;
}

void SessionStore::freeze() {
	frozen_ = true;
}

void SessionStore::thaw() {
	frozen_ = false;
}

bool SessionStore::save(SavedSession state) {
	if (frozen_) {
		return false;
	}
	state.reopen.reset();
	if (!write(config::saved_session_file, state)) {
		return false;
	}
	saved_at_ = state.saved_at;
	return true;
}

std::optional<int64_t> SessionStore::saved_at() const {
	return saved_at_;
}

const std::string &SessionStore::directory() const {
	return directory_;
}

std::string SessionStore::path(const char *file) const {
	return directory_ + "/" + file;
}

std::optional<SavedSession> SessionStore::read(const std::string &path) {
	if (access(path.c_str(), F_OK) != 0) {
		return std::nullopt;
	}
	std::optional<std::string> text = fs::read_text_file(path, config::session_file_max_bytes);
	if (!text.has_value()) {
		set_aside(path, "cannot be read");
		return std::nullopt;
	}
	std::expected<SavedSession, std::string> session = from_json(*text);
	if (!session.has_value()) {
		set_aside(path, session.error());
		return std::nullopt;
	}
	return std::move(*session);
}

void SessionStore::set_aside(const std::string &path, const std::string &why) {
	std::string aside = path + config::set_aside_suffix;
	if (std::rename(path.c_str(), aside.c_str()) != 0) {
		wlr_log(WLR_ERROR, "%s: %s; it could not be set aside, and nothing is restored from it",
			path.c_str(), why.c_str());
		return;
	}
	wlr_log(WLR_ERROR, "%s: %s; set aside as %s, and nothing is restored from it",
		path.c_str(), why.c_str(), aside.c_str());
}

bool SessionStore::write(const char *file, const SavedSession &state) {
	if (!fs::mkdir_p(directory_) || !fs::write_text_atomic(path(file), to_json(state))) {
		wlr_log(WLR_ERROR, "could not write %s", path(file).c_str());
		return false;
	}
	return true;
}

} // namespace restore
