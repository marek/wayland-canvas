#include "restore/session_keeper.h"

#include <format>

#include "core/config.h"
#include "core/server.h"
#include "restore/session_snapshot.h"

SessionKeeper::SessionKeeper(Server &server) : server_(server) {}

void SessionKeeper::start(settings::RestoreChoice choice) {
	std::string directory = restore::state_directory();
	if (directory.empty()) {
		wlr_log(WLR_ERROR, "neither $XDG_STATE_HOME nor $HOME is set: "
			"the session is neither saved nor restored");
		return;
	}
	store_.emplace(std::move(directory));
	brought_back_ = store_->login(choice);
	server_.app_session_keeper.start(store_->directory());
}

void SessionKeeper::finish() {
	freeze();
}

const std::optional<restore::SavedSession> &SessionKeeper::brought_back() const {
	return brought_back_;
}

bool SessionKeeper::keeps() const {
	return store_.has_value();
}

void SessionKeeper::changed(Change what) {
	bool state = what == Change::windows || what == Change::desktops
		|| what == Change::outputs || what == Change::views;
	if (state) {
		schedule();
	}
	server_.app_session_keeper.changed(what);
}

void SessionKeeper::schedule() {
	if (!store_ || store_->frozen() || scheduled_ || held_) {
		return;
	}
	if (!timer_) {
		timer_.reset(wl_event_loop_add_timer(server_.loop,
			[](void *data) -> int {
				static_cast<SessionKeeper *>(data)->keep();
				return 0;
			}, this));
	}
	if (timer_) {
		wl_event_source_timer_update(timer_.get(), config::session_keep_interval_ms);
		scheduled_ = true;
	}
}

void SessionKeeper::keep() {
	scheduled_ = false;
	if (store_ && !store_->frozen()) {
		store_->keep(restore::snapshot(server_));
	}
}

bool SessionKeeper::end(std::optional<bool> reopen) {
	if (!store_ || store_->frozen()) {
		return false;
	}
	timer_.reset();
	scheduled_ = false;
	if (held_) {
		// The windows have not all come back: a snapshot would lose the ones
		// the file still holds.
		store_->freeze();
		store_->set_switch(reopen);
	} else {
		store_->end(restore::snapshot(server_), reopen);
	}
	server_.app_session_keeper.end();
	return true;
}

void SessionKeeper::resume() {
	if (!store_ || !store_->frozen()) {
		return;
	}
	store_->thaw();
	if (held_) {
		// No write comes until the restore is over: the switch goes now.
		store_->set_switch(std::nullopt);
	}
	server_.app_session_keeper.resume();
	schedule();
}

void SessionKeeper::freeze() {
	if (!store_) {
		return;
	}
	timer_.reset();
	scheduled_ = false;
	store_->freeze();
	server_.app_session_keeper.freeze();
}

void SessionKeeper::hold() {
	held_ = true;
	timer_.reset();
	scheduled_ = false;
}

void SessionKeeper::release() {
	held_ = false;
	schedule();
}

std::expected<int64_t, std::string> SessionKeeper::save_now() {
	if (!store_) {
		return std::unexpected(std::string{"this run keeps no session files"});
	}
	if (store_->frozen()) {
		return std::unexpected(std::string{"the session is ending"});
	}
	if (held_) {
		return std::unexpected(std::string{"the session is being restored"});
	}
	restore::SavedSession state = restore::snapshot(server_);
	int64_t saved_at = state.saved_at;
	if (!store_->save(std::move(state))) {
		return std::unexpected(std::format("could not write {}/{}",
			store_->directory(), config::saved_session_file));
	}
	server_.changed(Change::settings);
	return saved_at;
}

std::optional<int64_t> SessionKeeper::saved_at() const {
	return store_ ? store_->saved_at() : std::nullopt;
}
