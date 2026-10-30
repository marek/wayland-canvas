#pragma once

#include <array>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "remote/glib_async.h"
#include "remote/mac/app_icon.h"
#include "remote/mac/icon_cache.h"

// The icons of the Mac's apps, for the windows they own (docs/intents/apps/remote-desktops.md,
// Windows one by one). Nothing here links wlroots.
namespace remote::mac {

// An app as the window list names it.
struct AppRef {
	// The bundle identifier; empty for a process that is no application.
	std::string bundle;
	std::string name;
	// A process of the app that is running now.
	int pid = 0;
};

// Each app's icon, read from the folder when it is there and from the Mac when it is not, once
// per app for the life of this object, on the default glib main context.
class AppIcons {
public:
	// The sizes asked of the Mac: the ones the compositor advertises for window icons.
	static constexpr std::array<int, 3> sizes{32, 64, 128};

	// What the command's standard output was when it ended with status 0; null when it did not
	// start, failed or took too long. MacShell::Done is this.
	using Reply = std::function<void(std::optional<std::string>)>;
	// Runs `command` as the Mac's shell reads it with `input` on its standard input and calls
	// `reply` once, later; MacShell::run is this.
	using Runner = std::function<void(std::string command, std::string input, Reply reply)>;
	// The app's icon; null when the Mac gave none.
	using Done = std::function<void(std::shared_ptr<const IconSet>)>;

	// `cache_directory` is icon_cache_directory(account id); empty keeps nothing between sessions.
	AppIcons(std::string cache_directory, Runner run);
	// Requests still waiting are dropped: their `done` never runs.
	~AppIcons() = default;
	AppIcons(const AppIcons &) = delete;
	AppIcons &operator=(const AppIcons &) = delete;

	// Asks for the app's icon. `done` runs from the main loop, never before this returns, with
	// the icon in `sizes` or null; a request for an app already asked for waits for that
	// answer, and an app asked for before, failed or not, is answered from memory. At most one
	// command is on the Mac at a time, so what else the session runs there is never behind
	// more than one.
	void icons_for(const AppRef &app, Done done);

private:
	struct Request {
		AppRef app;
		// Whether the icon is kept between sessions: the app has a bundle identifier or a name.
		bool lasts = false;
		std::vector<Done> waiting;
	};

	void next();
	void ask_the_mac(const std::string &key, const AppRef &app);
	void answered(const std::string &key, const std::optional<std::string> &output);
	void finish(const std::string &key, std::shared_ptr<const IconSet> icons);
	void post(std::function<void()> work);

	IconCache cache_;
	Runner run_;
	// What each app asked for in this session came to; null where the Mac gave no icon.
	std::map<std::string, std::shared_ptr<const IconSet>> known_;
	std::map<std::string, Request> requests_;
	std::deque<std::string> queue_;
	bool asking_ = false;
	Lifetime life_;
};

} // namespace remote::mac
