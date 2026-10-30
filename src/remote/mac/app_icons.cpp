#include "remote/mac/app_icons.h"

#include <glib.h>

#include <cctype>
#include <cstdio>
#include <format>

#include "remote/mac/scripts.h"

namespace remote::mac {

namespace {

// What tells the app apart from the others of the account: its bundle identifier, else its
// name, which is what its windows' app id is made from; with neither, the process, whose id
// means nothing to the next session.
struct Identity {
	std::string key;
	bool lasts;
};

Identity identity_of(const AppRef &app) {
	if (!app.bundle.empty()) {
		return {"bundle:" + app.bundle, true};
	}
	if (!app.name.empty()) {
		return {"name:" + app.name, true};
	}
	return {std::format("pid:{}", app.pid), false};
}

std::string_view trimmed(std::string_view text) {
	while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
		text.remove_prefix(1);
	}
	while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
		text.remove_suffix(1);
	}
	return text;
}

} // namespace

AppIcons::AppIcons(std::string cache_directory, Runner run)
	: cache_(std::move(cache_directory), std::vector<int>(sizes.begin(), sizes.end())),
	  run_(std::move(run)) {}

void AppIcons::icons_for(const AppRef &app, Done done) {
	const Identity identity = identity_of(app);
	if (const auto known = known_.find(identity.key); known != known_.end()) {
		post([done = std::move(done), icons = known->second] { done(icons); });
		return;
	}
	if (const auto request = requests_.find(identity.key); request != requests_.end()) {
		request->second.waiting.push_back(std::move(done));
		return;
	}
	requests_[identity.key] = {app, identity.lasts, {std::move(done)}};
	queue_.push_back(identity.key);
	next();
}

void AppIcons::next() {
	while (!asking_ && !queue_.empty()) {
		const std::string key = queue_.front();
		queue_.pop_front();
		const Request &request = requests_.at(key);
		const AppRef app = request.app;
		if (request.lasts) {
			if (std::optional<IconSet> kept = cache_.find(key); kept.has_value()) {
				finish(key, std::make_shared<const IconSet>(std::move(*kept)));
				continue;
			}
		}
		ask_the_mac(key, app);
	}
}

void AppIcons::ask_the_mac(const std::string &key, const AppRef &app) {
	if (app.bundle.empty() && app.pid <= 0) {
		std::fprintf(stderr, "wayland-canvas-remote: no icon for %s: it has neither a bundle identifier nor a process\n",
			key.c_str());
		finish(key, nullptr);
		return;
	}
	const Command command = app.bundle.empty() ? app_icon_by_pid_command(app.pid, sizes)
		: app_icon_by_bundle_command(app.bundle, sizes);
	asking_ = true;
	run_(command.line, command.input, [this, token = life_.token(), key](std::optional<std::string> output) {
		if (token.expired()) {
			return;
		}
		answered(key, output);
	});
}

void AppIcons::answered(const std::string &key, const std::optional<std::string> &output) {
	asking_ = false;
	std::shared_ptr<const IconSet> icons;
	if (!output.has_value()) {
		std::fprintf(stderr, "wayland-canvas-remote: no icon for %s: the Mac did not answer\n", key.c_str());
	} else {
		const std::string_view line = trimmed(*output);
		std::expected<IconSet, Refused> read = parse_app_icon(line, sizes);
		if (!read.has_value()) {
			std::fprintf(stderr, "wayland-canvas-remote: no icon for %s: %s\n", key.c_str(),
				read.error().reason.c_str());
		} else {
			icons = std::make_shared<const IconSet>(std::move(*read));
			if (requests_.at(key).lasts) {
				cache_.store(key, line);
			}
		}
	}
	finish(key, std::move(icons));
	next();
}

void AppIcons::finish(const std::string &key, std::shared_ptr<const IconSet> icons) {
	known_[key] = icons;
	std::vector<Done> waiting = std::move(requests_.extract(key).mapped().waiting);
	post([waiting = std::move(waiting), icons = std::move(icons)] {
		for (const Done &done : waiting) {
			done(icons);
		}
	});
}

void AppIcons::post(std::function<void()> work) {
	struct Task {
		std::function<void()> work;
		Lifetime::Token token;
	};
	g_idle_add_once([](gpointer data) {
		const std::unique_ptr<Task> task(static_cast<Task *>(data));
		if (!task->token.expired()) {
			task->work();
		}
	}, new Task{std::move(work), life_.token()});
}

} // namespace remote::mac
