#include "restore/app_session_keeper.h"

#include "core/config.h"
#include "core/server.h"

AppSessionKeeper::AppSessionKeeper(Server &server) : server_(server) {}

void AppSessionKeeper::start(const std::string &directory) {
	store_.emplace(directory);
	sessions_ = store_->load();
}

void AppSessionKeeper::use(std::string_view id) {
	sessions_.use(id);
	mark();
}

void AppSessionKeeper::remember(std::string_view id, std::string_view name,
		const restore::SavedWindow &window) {
	if (sessions_.set_toplevel(id, name, window)) {
		mark();
	}
}

void AppSessionKeeper::rename_toplevel(std::string_view id, std::string_view from,
		std::string_view to) {
	if (sessions_.rename_toplevel(id, from, to)) {
		mark();
	}
}

void AppSessionKeeper::forget(std::string_view id) {
	if (sessions_.remove(id)) {
		mark();
	}
}

void AppSessionKeeper::forget_toplevel(std::string_view id, std::string_view name) {
	if (sessions_.remove_toplevel(id, name)) {
		mark();
	}
}

void AppSessionKeeper::changed(Change what) {
	if (store_ && (what == Change::windows || what == Change::desktops)
			&& server_.xdg_sessions.tracking()) {
		schedule();
	}
}

void AppSessionKeeper::end() {
	if (frozen_) {
		return;
	}
	timer_.reset();
	scheduled_ = false;
	collect();
	write(fs::Flush::now);
	frozen_ = true;
}

void AppSessionKeeper::resume() {
	if (!frozen_ || !store_) {
		return;
	}
	frozen_ = false;
	schedule();
}

void AppSessionKeeper::freeze() {
	timer_.reset();
	scheduled_ = false;
	frozen_ = true;
}

void AppSessionKeeper::mark() {
	dirty_ = true;
	if (!collecting_) {
		schedule();
	}
}

void AppSessionKeeper::schedule() {
	if (!store_ || frozen_ || scheduled_) {
		return;
	}
	if (!timer_) {
		timer_.reset(wl_event_loop_add_timer(server_.loop,
			[](void *data) -> int {
				static_cast<AppSessionKeeper *>(data)->keep();
				return 0;
			}, this));
	}
	if (timer_) {
		wl_event_source_timer_update(timer_.get(), config::session_keep_interval_ms);
		scheduled_ = true;
	}
}

void AppSessionKeeper::keep() {
	scheduled_ = false;
	if (frozen_) {
		return;
	}
	collect();
	write();
}

void AppSessionKeeper::collect() {
	collecting_ = true;
	server_.xdg_sessions.record();
	collecting_ = false;
}

void AppSessionKeeper::write(fs::Flush flush) {
	if (store_ && dirty_ && store_->save(sessions_, flush)) {
		dirty_ = false;
	}
}
