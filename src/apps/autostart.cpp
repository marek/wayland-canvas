#include "apps/autostart.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

#include "apps/apps.h"
#include "apps/entry_lookup.h"
#include "core/config.h"
#include "core/fs.h"
#include "core/text.h"

namespace {

constexpr const char *autostart_dir = "autostart";
constexpr const char *default_config_dirs = "/etc/xdg";

// $XDG_CONFIG_HOME/autostart (default ~/.config), then each
// $XDG_CONFIG_DIRS/autostart: the order a file name's copies win in.
std::vector<std::filesystem::path> autostart_dirs() {
	std::vector<std::filesystem::path> dirs;
	const char *config_home = std::getenv("XDG_CONFIG_HOME");
	const char *home = std::getenv("HOME");
	if (config_home != nullptr && *config_home != '\0') {
		dirs.push_back(std::filesystem::path(config_home) / autostart_dir);
	} else if (home != nullptr && *home != '\0') {
		dirs.push_back(std::filesystem::path(home) / ".config" / autostart_dir);
	}
	const char *config_dirs = std::getenv("XDG_CONFIG_DIRS");
	for (const std::string &dir : text::split_list(
			config_dirs != nullptr && *config_dirs != '\0' ? config_dirs : default_config_dirs,
			':')) {
		dirs.push_back(std::filesystem::path(dir) / autostart_dir);
	}
	return dirs;
}

// The desktops this login is: $XDG_CURRENT_DESKTOP, the compositor's own names when unset.
std::vector<std::string> current_desktops() {
	const char *current = std::getenv("XDG_CURRENT_DESKTOP");
	return text::split_list(
		current != nullptr && *current != '\0' ? current : config::desktop_names, ':');
}

// True when `list`, desktop names separated by ';', names one of `desktops`.
bool names_one(const std::string &list, std::span<const std::string> desktops) {
	const std::vector<std::string> names = text::split_list(list, ';');
	return std::ranges::any_of(names, [desktops](const std::string &name) {
		return std::ranges::find(desktops, name) != desktops.end();
	});
}

// The keys that leave an entry out of this login besides Hidden, which parsing
// answers, and TryExec.
bool left_out(const text::IniGroup &entry, std::span<const std::string> desktops) {
	const std::string *enabled = entry.get("X-GNOME-Autostart-enabled");
	if (enabled != nullptr && text::ci_equal(*enabled, "false")) {
		return true;
	}
	const std::string *only = entry.get("OnlyShowIn");
	if (only != nullptr && !names_one(*only, desktops)) {
		return true;
	}
	const std::string *not_in = entry.get("NotShowIn");
	return not_in != nullptr && names_one(*not_in, desktops);
}

// The entry `file` holds, or nullopt when this login does not start it.
std::optional<App> read_entry(const std::filesystem::path &file,
		std::span<const std::string> desktops) {
	const std::string contents
		= fs::read_text_file(file.string(), config::desktop_entry_max_bytes).value_or("");
	const text::Ini ini = text::parse_ini(contents);
	const text::IniGroup *group = desktop_entry_group(ini);
	if (group == nullptr || left_out(*group, desktops)) {
		return std::nullopt;
	}
	std::optional<App> app = App::parse(ini, file.filename().string(), {});
	if (app.has_value() && !app->try_exec.empty() && !try_exec_ok(app->try_exec)) {
		return std::nullopt;
	}
	return app;
}

} // namespace

std::vector<App> autostart_entries() {
	const std::vector<std::string> desktops = current_desktops();
	std::vector<App> entries;
	// A file name in an earlier directory shadows its copies, even a hidden one.
	std::vector<std::string> seen;
	for (const std::filesystem::path &dir : autostart_dirs()) {
		std::error_code error;
		std::filesystem::directory_iterator item(dir, error);
		const std::filesystem::directory_iterator end;
		for (; !error && item != end; item.increment(error)) {
			std::error_code skip;
			const std::filesystem::path &file = item->path();
			if (file.extension() != ".desktop" || !item->is_regular_file(skip)) {
				continue;
			}
			std::string id = file.filename().string();
			if (std::ranges::find(seen, id) != seen.end()) {
				continue;
			}
			if (std::optional<App> app = read_entry(file, desktops)) {
				entries.push_back(std::move(*app));
			}
			seen.push_back(std::move(id));
		}
	}
	return entries;
}

bool autostarted(std::span<const App> autostart, std::string_view app_id, const App *entry) {
	const bool same_entry = entry != nullptr
		&& std::ranges::any_of(autostart, [entry](const App &started) {
			return entry_id(started) == entry_id(*entry);
		});
	return same_entry || find_entry(autostart, app_id) != nullptr;
}
