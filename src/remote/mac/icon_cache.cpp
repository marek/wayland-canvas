#include "remote/mac/icon_cache.h"

#include <glib.h>

#include <cstdlib>
#include <format>

#include "core/fs.h"
#include "core/json.h"
#include "remote/account.h"

namespace remote::mac {

namespace {

// How much of the key's own text the file name keeps, to tell the files apart by eye, and how
// much of its hash, which tells them apart for certain.
constexpr std::size_t readable_length = 40;
constexpr std::size_t hash_length = 16;
// An entry is the few icons of one app; one far beyond that is no entry.
constexpr std::size_t max_entry_bytes = std::size_t{8} << 20;

std::string cache_home() {
	if (const char *xdg = std::getenv("XDG_CACHE_HOME"); xdg != nullptr && xdg[0] == '/') {
		return xdg;
	}
	if (const char *home = std::getenv("HOME"); home != nullptr && home[0] == '/') {
		return std::string(home) + "/.cache";
	}
	return {};
}

bool file_name_character(char c) {
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.'
		|| c == '-' || c == '_';
}

// The key as a file name: its first characters with every other one an underscore, then a hash
// of the whole key. No key makes a name with a slash, a dot-only name or a name that is another
// key's.
std::string entry_name(std::string_view key) {
	std::string name;
	for (const char c : key.substr(0, readable_length)) {
		name += file_name_character(c) ? c : '_';
	}
	if (name.starts_with('.')) {
		name[0] = '_';
	}
	const GCharPtr hash(g_compute_checksum_for_string(G_CHECKSUM_SHA256, key.data(),
		static_cast<gssize>(key.size())));
	return std::format("{}-{}.json", name, std::string_view(hash.get()).substr(0, hash_length));
}

} // namespace

std::string icon_cache_directory(std::string_view account_id) {
	const std::string home = cache_home();
	if (!valid_id(account_id) || home.empty()) {
		return {};
	}
	return std::format("{}/wayland-canvas-remote/{}/icons", home, account_id);
}

IconCache::IconCache(std::string directory, std::vector<int> sizes)
	: directory_(std::move(directory)), sizes_(std::move(sizes)) {}

std::string IconCache::entry_path(std::string_view key) const {
	return directory_.empty() ? std::string{} : std::format("{}/{}", directory_, entry_name(key));
}

std::optional<IconSet> IconCache::find(std::string_view key) const {
	if (directory_.empty()) {
		return std::nullopt;
	}
	const std::optional<std::string> line = fs::read_text_file(entry_path(key), max_entry_bytes);
	if (!line.has_value()) {
		return std::nullopt;
	}
	std::expected<IconSet, Refused> icons = parse_app_icon(*line, sizes_);
	if (!icons.has_value()) {
		return std::nullopt;
	}
	return std::move(*icons);
}

bool IconCache::store(std::string_view key, std::string_view line) const {
	if (directory_.empty() || !parse_app_icon(line, sizes_).has_value()) {
		return false;
	}
	return fs::mkdir_p(directory_) && fs::write_text_atomic(entry_path(key), line);
}

} // namespace remote::mac
