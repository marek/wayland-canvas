// Unit tests for the Mac apps' icons (src/remote/mac/app_icon.*, icon_cache.*, app_icons.*): the
// line the app-icon script prints, the folder that keeps the icons between sessions, and the
// requests that read the folder before they ask the Mac. Files live under
// $CANVAS_TMP/unit/remote-app-icons. Run via `meson test` (test 'remote-app-icons').
#include <glib.h>

#include <cstdint>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "remote/mac/app_icon.h"
#include "remote/mac/app_icons.h"
#include "remote/mac/icon_cache.h"
#include "remote/mac/scripts.h"

namespace {

using unit::check;
using namespace remote::mac;
namespace fsys = std::filesystem;

std::string root;
int folder_count = 0;

// A folder of its own, not yet made.
std::string fresh_directory() {
	return std::format("{}/{}/icons", root, ++folder_count);
}

std::string write_file(const std::string &path, std::string_view text) {
	fsys::create_directories(fsys::path(path).parent_path());
	std::ofstream(path, std::ios::binary) << text;
	return path;
}

std::string read_file(const std::string &path) {
	std::ifstream file(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::set<std::string> names(const std::string &directory) {
	std::set<std::string> found;
	for (const auto &entry : fsys::directory_iterator(directory)) {
		found.insert(entry.path().filename().string());
	}
	return found;
}

std::string base64(const std::vector<std::uint8_t> &bytes) {
	const std::unique_ptr<gchar, decltype(&g_free)> text(g_base64_encode(bytes.data(), bytes.size()), g_free);
	return text.get();
}

// size x size opaque pixels, each its own colour so that a swapped or shifted one shows.
std::vector<std::uint8_t> opaque_rgba(int size, int seed) {
	std::vector<std::uint8_t> bytes;
	for (int i = 0; i < size * size; i++) {
		bytes.insert(bytes.end(), {static_cast<std::uint8_t>(i + seed), static_cast<std::uint8_t>(3 * i + seed),
			static_cast<std::uint8_t>(7 * i), 255});
	}
	return bytes;
}

std::string entry_json(int size, const std::string &rgba) {
	return std::format(R"({{"size": {}, "rgba": "{}"}})", size, rgba);
}

// The line the script prints for these sizes, in this order.
std::string line_for(const std::vector<int> &sizes, int seed = 1) {
	std::string icons;
	for (const int size : sizes) {
		icons += (icons.empty() ? "" : ", ") + entry_json(size, base64(opaque_rgba(size, seed)));
	}
	return std::format(R"({{"ok": true, "icons": [{}]}})", icons);
}

// ARGB of the pixel `i` of opaque_rgba(size, seed).
std::uint32_t argb_of(int i, int seed) {
	return 0xFFu << 24 | static_cast<std::uint32_t>(static_cast<std::uint8_t>(i + seed)) << 16
		| static_cast<std::uint32_t>(static_cast<std::uint8_t>(3 * i + seed)) << 8
		| static_cast<std::uint8_t>(7 * i);
}

bool icon_is(const remote::wl::Icon &icon, int size, int seed) {
	if (icon.size != size || icon.scale != 1 || icon.argb.size() != static_cast<std::size_t>(size * size)) {
		return false;
	}
	for (std::size_t i = 0; i < icon.argb.size(); i++) {
		if (icon.argb[i] != argb_of(static_cast<int>(i), seed)) {
			return false;
		}
	}
	return true;
}

bool set_is(const IconSet &set, const std::vector<int> &sizes, int seed) {
	if (set.icons().size() != sizes.size()) {
		return false;
	}
	for (std::size_t i = 0; i < sizes.size(); i++) {
		if (!icon_is(set.icons()[i], sizes[i], seed)) {
			return false;
		}
	}
	return true;
}

// The parser

const std::vector<int> small_sizes{2, 4};

void test_parse_reads_premultiplied_argb() {
	const std::vector<std::uint8_t> two = {
		255, 0, 0, 255,    // opaque red
		10, 20, 30, 128,   // translucent, within its alpha
		200, 150, 100, 100, // channels above the alpha, brought down to it
		0, 0, 0, 0,        // clear
	};
	const std::string line = std::format(R"({{"ok": true, "icons": [{}, {}]}})", entry_json(2, base64(two)),
		entry_json(4, base64(opaque_rgba(4, 9))));
	const auto read = parse_app_icon(line, small_sizes);
	check(read.has_value(), "a good line is read");
	if (!read.has_value()) {
		return;
	}
	const std::span<const remote::wl::Icon> icons = read->icons();
	check(icons.size() == 2 && icons[0].size == 2 && icons[1].size == 4, "one icon per size, in order");
	check(icons[0].argb.size() == 4, "2 x 2 words");
	check(icons[0].argb[0] == 0xFFFF0000u, "opaque red");
	check(icons[0].argb[1] == 0x800A141Eu, "translucent colour kept");
	check(icons[0].argb[2] == 0x64646464u, "channels above alpha are clamped to it");
	check(icons[0].argb[3] == 0u, "clear");
	check(icon_is(icons[1], 4, 9), "every pixel of the 4 x 4 icon");
	check(icons[0].scale == 1 && icons[1].scale == 1, "scale 1");
}

void test_parse_orders_by_the_sizes_asked() {
	const std::string line = std::format(R"({{"ok": true, "icons": [{}, {}]}})",
		entry_json(4, base64(opaque_rgba(4, 5))), entry_json(2, base64(opaque_rgba(2, 5))));
	const auto read = parse_app_icon(line, small_sizes);
	check(read.has_value() && set_is(*read, small_sizes, 5), "the icons follow the sizes asked, not the line's order");
}

void test_icon_set_survives_a_move() {
	auto read = parse_app_icon(line_for(small_sizes, 3), small_sizes);
	check(read.has_value());
	if (!read.has_value()) {
		return;
	}
	const remote::wl::Icon *before = read->icons().data();
	const std::uint32_t *pixels = read->icons()[1].argb.data();
	IconSet moved = std::move(*read);
	check(moved.icons().data() == before && moved.icons()[1].argb.data() == pixels, "a move keeps the buffers");
	check(set_is(moved, small_sizes, 3));
	std::vector<IconSet> sets;
	sets.push_back(std::move(moved));
	sets.push_back(std::move(*parse_app_icon(line_for(small_sizes, 4), small_sizes)));
	check(set_is(sets[0], small_sizes, 3) && set_is(sets[1], small_sizes, 4), "sets in a vector keep their own pixels");
}

void test_parse_gives_the_scripts_reason() {
	const auto refused = parse_app_icon(
		R"({"ok": false, "reason": "no app has the bundle identifier com.example.none"})", small_sizes);
	check(!refused.has_value() && refused.error().reason == "no app has the bundle identifier com.example.none",
		"the script's reason becomes the reason");
	const auto silent = parse_app_icon(R"({"ok": false})", small_sizes);
	check(!silent.has_value() && !silent.error().reason.empty(), "a refusal with no reason still says something");
	const auto empty = parse_app_icon(R"({"ok": false, "reason": ""})", small_sizes);
	check(!empty.has_value() && !empty.error().reason.empty(), "an empty reason is replaced");
}

std::string with_rgba(const std::string &two, const std::string &four) {
	return std::format(R"({{"ok": true, "icons": [{}, {}]}})", entry_json(2, two), entry_json(4, four));
}

void test_parse_refuses_whole() {
	const std::string two = base64(opaque_rgba(2, 1));
	const std::string four = base64(opaque_rgba(4, 1));
	const std::string short_two = base64(std::vector<std::uint8_t>(12, 255));
	const std::string long_two = base64(std::vector<std::uint8_t>(20, 255));
	const std::string no_padding = two.substr(0, two.find('='));
	std::string spaced = two;
	spaced.insert(4, " ");
	std::string newlined = two;
	newlined.insert(8, "\\n");
	std::string bad_digit = two;
	bad_digit[2] = '!';
	std::string url_safe = base64(std::vector<std::uint8_t>(16, 0xFB));
	url_safe[1] = '-';
	std::string padding_inside = two;
	padding_inside[4] = '=';

	const std::vector<std::pair<std::string, std::string>> bad = {
		{"", "no text"},
		{"\n", "a blank line"},
		{"not json", "text that is not JSON"},
		{R"({"ok": true, "icons": [)", "JSON cut short"},
		{"[]", "a list for an object"},
		{R"({"icons": []})", "no ok"},
		{R"({"ok": "true", "icons": []})", "ok as text"},
		{R"({"ok": 1, "icons": []})", "ok as a number"},
		{R"({"ok": true})", "no icons"},
		{R"({"ok": true, "icons": {}})", "icons as an object"},
		{R"({"ok": true, "icons": []})", "no icon of two asked"},
		{std::format(R"({{"ok": true, "icons": [{}]}})", entry_json(2, two)), "one icon of two"},
		{std::format(R"({{"ok": true, "icons": [{}, {}, {}]}})", entry_json(2, two), entry_json(4, four),
			 entry_json(4, four)), "three icons of two"},
		{std::format(R"({{"ok": true, "icons": [{}, {}]}})", entry_json(2, two), entry_json(8, four)),
			"a size that was not asked for"},
		{std::format(R"({{"ok": true, "icons": [{}, {}]}})", entry_json(2, two), entry_json(2, two)),
			"a size twice and one missing"},
		{std::format(R"({{"ok": true, "icons": [{}, {}]}})", entry_json(0, two), entry_json(4, four)), "size 0"},
		{std::format(R"({{"ok": true, "icons": [{}, {}]}})", entry_json(-2, two), entry_json(4, four)), "negative size"},
		{std::format(R"({{"ok": true, "icons": [{{"size": "2", "rgba": "{}"}}, {}]}})", two, entry_json(4, four)),
			"size as text"},
		{std::format(R"({{"ok": true, "icons": [{{"size": 2.0, "rgba": "{}"}}, {}]}})", two, entry_json(4, four)),
			"size as a fraction"},
		{std::format(R"({{"ok": true, "icons": [{{"rgba": "{}"}}, {}]}})", two, entry_json(4, four)), "no size"},
		{std::format(R"({{"ok": true, "icons": [{{"size": 2}}, {}]}})", entry_json(4, four)), "no rgba"},
		{std::format(R"({{"ok": true, "icons": [{{"size": 2, "rgba": 7}}, {}]}})", entry_json(4, four)),
			"rgba as a number"},
		{std::format(R"({{"ok": true, "icons": [7, {}]}})", entry_json(4, four)), "an icon that is a number"},
		{with_rgba("", four), "empty rgba"},
		{with_rgba(short_two, four), "a pixel too few"},
		{with_rgba(long_two, four), "a pixel too many"},
		{with_rgba(four, four), "the 4 x 4 bytes as the 2 x 2 icon"},
		{with_rgba(no_padding, four), "padding left off"},
		{with_rgba(spaced, four), "a space inside"},
		{with_rgba(newlined, four), "a newline inside"},
		{with_rgba(bad_digit, four), "a character outside the alphabet"},
		{with_rgba(url_safe, four), "the URL alphabet"},
		{with_rgba(padding_inside, four), "padding before the end"},
		{with_rgba(two, four.substr(0, four.size() - 4)), "the second icon short, the first good"},
		{line_for(small_sizes) + "x", "text after the answer"},
	};
	for (const auto &[line, why] : bad) {
		check(!parse_app_icon(line, small_sizes).has_value(), why);
	}
	check(!parse_app_icon(line_for(small_sizes), {}).has_value(), "no size asked, two given");
	const std::vector<int> other{3};
	check(!parse_app_icon(line_for(small_sizes), other).has_value(), "sizes other than the ones asked");
	check(parse_app_icon(with_rgba(two, four), small_sizes).has_value(), "the same line, unspoilt, is read");
}

// The cache's folder

class Environment {
public:
	Environment(const char *name) : name_(name) {
		if (const char *value = std::getenv(name); value != nullptr) {
			saved_ = value;
		}
	}
	~Environment() {
		if (saved_.has_value()) {
			g_setenv(name_, saved_->c_str(), TRUE);
		} else {
			g_unsetenv(name_);
		}
	}
	Environment(const Environment &) = delete;
	Environment &operator=(const Environment &) = delete;

	void set(const char *value) const { g_setenv(name_, value, TRUE); }
	void unset() const { g_unsetenv(name_); }

private:
	const char *name_;
	std::optional<std::string> saved_;
};

void test_cache_directory() {
	const Environment xdg("XDG_CACHE_HOME");
	const Environment home("HOME");
	xdg.set("/xdg/cache");
	home.set("/home/someone");
	check(icon_cache_directory("mac-studio") == "/xdg/cache/wayland-canvas-remote/mac-studio/icons", "XDG_CACHE_HOME");
	xdg.unset();
	check(icon_cache_directory("mac-studio") == "/home/someone/.cache/wayland-canvas-remote/mac-studio/icons",
		"$HOME/.cache when XDG_CACHE_HOME is unset");
	xdg.set("");
	check(icon_cache_directory("a") == "/home/someone/.cache/wayland-canvas-remote/a/icons", "an empty XDG_CACHE_HOME");
	xdg.set("relative/cache");
	check(icon_cache_directory("a") == "/home/someone/.cache/wayland-canvas-remote/a/icons",
		"a relative XDG_CACHE_HOME is not used");
	xdg.set("/xdg/cache");
	for (const char *id : {"", "../etc", "a/b", "A", "a b", "a.b", "a_b", "/abs", ".."}) {
		check(icon_cache_directory(id).empty(), std::format("no folder for the id '{}'", id));
	}
	check(icon_cache_directory(std::string(64, 'a')) != "" && icon_cache_directory(std::string(65, 'a')).empty(),
		"an id of 64 characters at most");
	xdg.unset();
	home.set("relative-home");
	check(icon_cache_directory("a").empty(), "no absolute folder at all");
	home.unset();
	check(icon_cache_directory("a").empty(), "no HOME");
}

// The cache's entries

void test_cache_miss_and_hit() {
	const std::string directory = fresh_directory();
	const IconCache cache(directory, small_sizes);
	check(!cache.find("bundle:com.apple.finder").has_value(), "a miss when the folder is not there");
	check(!fsys::exists(directory), "a miss makes nothing");
	check(cache.store("bundle:com.apple.finder", line_for(small_sizes, 2)), "a line is kept");
	check(fsys::is_directory(directory), "the folder is made");
	check(names(directory).size() == 1, "one file for one app");
	const auto hit = cache.find("bundle:com.apple.finder");
	check(hit.has_value() && set_is(*hit, small_sizes, 2), "a hit gives the icons that were kept");
	check(!cache.find("bundle:com.apple.Safari").has_value(), "another app is a miss");
	check(cache.store("bundle:com.apple.Safari", line_for(small_sizes, 6)));
	check(names(directory).size() == 2, "a file for each app");
	const auto finder = cache.find("bundle:com.apple.finder");
	const auto safari = cache.find("bundle:com.apple.Safari");
	check(finder.has_value() && set_is(*finder, small_sizes, 2) && safari.has_value() && set_is(*safari, small_sizes, 6),
		"each app has its own");
	check(cache.store("bundle:com.apple.finder", line_for(small_sizes, 7)), "an entry is replaced");
	const auto replaced = cache.find("bundle:com.apple.finder");
	check(replaced.has_value() && set_is(*replaced, small_sizes, 7) && names(directory).size() == 2,
		"the new line is the entry, in the same file");
	check(read_file(cache.entry_path("bundle:com.apple.Safari")) == line_for(small_sizes, 6),
		"the file holds the script's line");
	const IconCache again(directory, small_sizes);
	const auto later = again.find("bundle:com.apple.Safari");
	check(later.has_value() && set_is(*later, small_sizes, 6), "another cache over the folder finds it");
}

void test_cache_damaged_entry() {
	const std::string directory = fresh_directory();
	const IconCache cache(directory, small_sizes);
	const std::string key = "bundle:com.example.damaged";
	const std::string good = line_for(small_sizes, 8);
	check(cache.store(key, good));
	const std::string path = cache.entry_path(key);
	for (const std::string &damage : {std::string(), std::string("not json"), good.substr(0, good.size() / 2),
			 good + "garbage", std::string(R"({"ok": false, "reason": "no app"})"), line_for({2}, 8),
			 line_for({2, 4, 8}, 8), line_for({4, 2}, 8).replace(0, 0, "x")}) {
		write_file(path, damage);
		check(!cache.find(key).has_value(), std::format("an entry reading '{:.30}' is a miss", damage));
	}
	write_file(path, std::string(9 << 20, 'a'));
	check(!cache.find(key).has_value(), "an entry far beyond any icon is a miss");
	fsys::remove(path);
	fsys::create_directory(path);
	check(!cache.find(key).has_value(), "a folder in the entry's place is a miss");
	fsys::remove(path);
	write_file(path, "damaged");
	check(cache.store(key, good), "a damaged entry is written over");
	const auto healed = cache.find(key);
	check(healed.has_value() && set_is(*healed, small_sizes, 8), "and then read");
	const IconCache other_sizes(directory, std::vector<int>{2});
	check(!other_sizes.find(key).has_value(), "an entry holding other sizes than the cache's is damaged");
}

void test_cache_refuses_what_the_script_does_not_print() {
	const std::string directory = fresh_directory();
	const IconCache cache(directory, small_sizes);
	check(!cache.store("k", ""), "no text");
	check(!cache.store("k", "garbage"), "garbage");
	check(!cache.store("k", R"({"ok": false, "reason": "no app"})"), "a refusal");
	check(!cache.store("k", line_for({2})), "the wrong sizes");
	check(!fsys::exists(directory) || names(directory).empty(), "nothing was kept");
	const IconCache nowhere("", small_sizes);
	check(!nowhere.store("k", line_for(small_sizes)), "no folder keeps nothing");
	check(!nowhere.find("k").has_value(), "and finds nothing");
	check(nowhere.entry_path("k").empty(), "and has no file");
	const std::string blocked = write_file(std::format("{}/blocked", root), "a file");
	const IconCache under_a_file(blocked + "/icons", small_sizes);
	check(!under_a_file.store("k", line_for(small_sizes)), "a folder that cannot be made keeps nothing");
	check(!under_a_file.find("k").has_value());
}

void test_cache_names_stay_in_the_folder() {
	const std::string directory = fresh_directory();
	const std::string outside = std::format("{}/outside", fsys::path(directory).parent_path().string());
	write_file(outside, "must stay as it is");
	const IconCache cache(directory, small_sizes);
	const std::vector<std::string> keys = {
		"../../../../../../tmp/escape", "../outside", "../escaped", "/etc/passwd", "a/b", "a\\b", "..", ".", "", "/", "//",
		"bundle:../x", ".hidden", "..hidden", std::string("nul\0in", 6), "line\nbreak", "tab\there",
		"com.apple.finder/../../outside", std::string(5000, 'k'), "ünïcode/✓", "-leading-dash", "outside",
	};
	std::set<std::string> files;
	for (const std::string &key : keys) {
		const std::string path = cache.entry_path(key);
		const fsys::path where(path);
		check(where.parent_path() == fsys::path(directory), std::format("'{:.20}' is directly in the folder", key));
		const std::string name = where.filename().string();
		check(!name.empty() && name != "." && name != ".." && !name.starts_with("."), "a name that is no special entry");
		check(name.find('/') == std::string::npos && name.size() < 100, "a name that is one short component");
		check(files.insert(name).second, std::format("'{:.20}' has a name of its own", key));
		check(cache.store(key, line_for(small_sizes, 11)), std::format("'{:.20}' is kept", key));
		const auto found = cache.find(key);
		check(found.has_value() && set_is(*found, small_sizes, 11), std::format("'{:.20}' is found", key));
	}
	check(names(directory) == files, "the folder holds those files and nothing else");
	check(names(fsys::path(directory).parent_path().string()) == std::set<std::string>{"icons", "outside"},
		"nothing next to the folder");
	check(read_file(outside) == "must stay as it is", "a file outside is not touched");
	check(!fsys::exists(fsys::path(directory).parent_path() / "escaped"), "nor one that a key aimed at");
	check(cache.entry_path("a/b") != cache.entry_path("a_b") && cache.entry_path("a\\b") != cache.entry_path("a_b"),
		"keys that read alike apart from a character have names that differ");
}

// The requests

void settle() {
	while (g_main_context_iteration(nullptr, false)) {
	}
}

// The Mac as a session's command runner sees it: every command is kept until the test answers.
struct FakeMac {
	struct Call {
		std::string command;
		std::string input;
		AppIcons::Reply reply;
	};

	std::deque<Call> pending;
	std::vector<std::string> asked;

	AppIcons::Runner runner() {
		return [this](std::string command, std::string input, AppIcons::Reply reply) {
			asked.push_back(command);
			pending.push_back({std::move(command), std::move(input), std::move(reply)});
		};
	}

	void answer(std::optional<std::string> output) {
		Call call = std::move(pending.front());
		pending.pop_front();
		call.reply(std::move(output));
	}
};

struct Got {
	int times = 0;
	bool before_return = false;
	std::shared_ptr<const IconSet> icons;
};

AppIcons::Done into(Got &got, const bool &returned) {
	return [&got, &returned](std::shared_ptr<const IconSet> icons) {
		got.times++;
		got.before_return = got.before_return || !returned;
		got.icons = std::move(icons);
	};
}

const std::vector<int> session_sizes(AppIcons::sizes.begin(), AppIcons::sizes.end());

AppRef finder() {
	return {.bundle = "com.apple.finder", .name = "Finder", .pid = 400};
}

void test_asks_the_mac_once_and_keeps_it() {
	const std::string directory = fresh_directory();
	FakeMac mac;
	AppIcons icons(directory, mac.runner());
	Got first;
	bool returned = false;
	icons.icons_for(finder(), into(first, returned));
	returned = true;
	check(mac.pending.size() == 1, "a miss asks the Mac");
	if (mac.pending.size() != 1) {
		return;
	}
	check(mac.pending.front().command == app_icon_by_bundle_command("com.apple.finder", session_sizes).line,
		"with the script's command for the bundle and the three sizes");
	check(mac.pending.front().command.starts_with("osascript -l JavaScript -"), "run through osascript");
	check(mac.pending.front().command.find("'com.apple.finder' 32 64 128") != std::string::npos, "quoted, then the sizes");
	check(mac.pending.front().input.starts_with(std::string(marker_prefix) + "app-icon\n"), "the script is its input");
	check(first.times == 0, "nothing is answered before the Mac is");
	mac.answer(line_for(session_sizes, 1) + "\n");
	check(first.times == 0, "the answer reaches `done` from the main loop");
	settle();
	check(first.times == 1 && first.icons != nullptr && set_is(*first.icons, session_sizes, 1),
		"the icon is the Mac's, in the three sizes");
	check(!first.before_return, "never before icons_for returned");
	check(names(directory).size() == 1, "and it is kept in the folder");

	Got again;
	returned = false;
	icons.icons_for(finder(), into(again, returned));
	returned = true;
	check(mac.pending.empty() && mac.asked.size() == 1, "an app already read is not asked for again");
	check(again.times == 0, "even from memory, `done` waits for the main loop");
	settle();
	check(again.times == 1 && !again.before_return && again.icons == first.icons, "it is the same icon");

	Got other_pid;
	AppRef relaunched = finder();
	relaunched.pid = 999;
	icons.icons_for(relaunched, into(other_pid, returned));
	settle();
	check(mac.asked.size() == 1 && other_pid.icons == first.icons, "the app is its bundle, whatever its process");
}

void test_requests_under_way_share_one_command() {
	FakeMac mac;
	AppIcons icons(fresh_directory(), mac.runner());
	Got a, b, c;
	bool returned = true;
	icons.icons_for(finder(), into(a, returned));
	icons.icons_for(finder(), into(b, returned));
	AppRef same = finder();
	same.pid = 777;
	icons.icons_for(same, into(c, returned));
	check(mac.pending.size() == 1 && mac.asked.size() == 1, "one command for three requests");
	mac.answer(line_for(session_sizes, 3));
	settle();
	check(a.times == 1 && b.times == 1 && c.times == 1, "each is answered once");
	check(a.icons != nullptr && a.icons == b.icons && b.icons == c.icons, "with the same icon");
}

void test_one_command_at_a_time() {
	FakeMac mac;
	AppIcons icons(fresh_directory(), mac.runner());
	Got a, b, c;
	bool returned = true;
	icons.icons_for({.bundle = "com.example.a", .name = "A", .pid = 1}, into(a, returned));
	icons.icons_for({.bundle = "com.example.b", .name = "B", .pid = 2}, into(b, returned));
	icons.icons_for({.bundle = "com.example.c", .name = "C", .pid = 3}, into(c, returned));
	check(mac.pending.size() == 1, "only one command is on the Mac");
	check(mac.asked.front().find("com.example.a") != std::string::npos, "the first app's");
	mac.answer(line_for(session_sizes, 1));
	settle();
	check(a.times == 1 && b.times == 0 && mac.pending.size() == 1, "the next goes when the first is answered");
	check(mac.asked.back().find("com.example.b") != std::string::npos, "the second app's");
	mac.answer(std::nullopt);
	settle();
	check(b.times == 1 && b.icons == nullptr && mac.pending.size() == 1, "a failure does not stop the queue");
	mac.answer(line_for(session_sizes, 3));
	settle();
	check(c.times == 1 && c.icons != nullptr && set_is(*c.icons, session_sizes, 3), "the last gets its own icon");
	check(a.icons != nullptr && set_is(*a.icons, session_sizes, 1), "and the first kept its own");
}

void test_kept_icons_outlive_the_session() {
	const std::string directory = fresh_directory();
	{
		FakeMac mac;
		AppIcons icons(directory, mac.runner());
		Got got;
		bool returned = true;
		icons.icons_for(finder(), into(got, returned));
		mac.answer(line_for(session_sizes, 4));
		settle();
		check(got.icons != nullptr);
	}
	FakeMac mac;
	AppIcons icons(directory, mac.runner());
	Got got;
	bool returned = false;
	icons.icons_for(finder(), into(got, returned));
	returned = true;
	settle();
	check(mac.asked.empty(), "a new session reads the folder before it asks the Mac");
	check(got.times == 1 && !got.before_return && got.icons != nullptr && set_is(*got.icons, session_sizes, 4),
		"the kept icon is answered");
	Got safari;
	icons.icons_for({.bundle = "com.apple.Safari", .name = "Safari", .pid = 5}, into(safari, returned));
	check(mac.asked.size() == 1, "an app not kept is asked for");
}

void test_damaged_entry_is_asked_again() {
	const std::string directory = fresh_directory();
	const IconCache cache(directory, session_sizes);
	write_file(cache.entry_path("bundle:com.apple.finder"), "damaged");
	FakeMac mac;
	AppIcons icons(directory, mac.runner());
	Got got;
	bool returned = true;
	icons.icons_for(finder(), into(got, returned));
	check(mac.pending.size() == 1, "a damaged entry sends the request to the Mac");
	mac.answer(line_for(session_sizes, 5));
	settle();
	check(got.icons != nullptr && set_is(*got.icons, session_sizes, 5), "the Mac's icon is the answer");
	const auto healed = cache.find("bundle:com.apple.finder");
	check(healed.has_value() && set_is(*healed, session_sizes, 5), "and replaces the damaged entry");
}

void test_failures_are_not_kept_and_not_repeated() {
	const std::string directory = fresh_directory();
	FakeMac mac;
	AppIcons icons(directory, mac.runner());
	const std::vector<std::optional<std::string>> failures = {
		std::nullopt, std::string(""), std::string("not json\n"),
		std::string(R"({"ok": false, "reason": "no app has the bundle identifier com.example.f"})"),
		line_for({32, 64}), std::string(R"({"ok": true, "icons": [{"size": 32, "rgba": "AAAA"}]})"),
	};
	bool returned = true;
	int number = 0;
	for (const auto &failure : failures) {
		const AppRef app = {.bundle = std::format("com.example.f{}", ++number), .name = "F", .pid = number};
		Got got;
		icons.icons_for(app, into(got, returned));
		check(mac.pending.size() == 1, "the Mac is asked");
		mac.answer(failure);
		settle();
		check(got.times == 1 && got.icons == nullptr, std::format("failure {} gives no icon", number));
		Got second;
		icons.icons_for(app, into(second, returned));
		settle();
		check(mac.pending.empty() && second.times == 1 && second.icons == nullptr,
			std::format("failure {} is not asked again this session", number));
	}
	check(!fsys::exists(directory) || names(directory).empty(), "no failure leaves an entry");
	FakeMac next;
	AppIcons later(directory, next.runner());
	Got got;
	later.icons_for({.bundle = "com.example.f1", .name = "F", .pid = 1}, into(got, returned));
	check(next.pending.size() == 1, "the next session asks again");
}

void test_apps_without_a_bundle() {
	const std::string directory = fresh_directory();
	FakeMac mac;
	AppIcons icons(directory, mac.runner());
	bool returned = true;

	Got by_pid;
	icons.icons_for({.bundle = "", .name = "", .pid = 321}, into(by_pid, returned));
	check(mac.pending.size() == 1 && mac.asked.back() == app_icon_by_pid_command(321, session_sizes).line,
		"an app with neither bundle nor name is asked for by its process");
	mac.answer(line_for(session_sizes, 6));
	settle();
	check(by_pid.icons != nullptr && set_is(*by_pid.icons, session_sizes, 6), "and read");
	check(!fsys::exists(directory) || names(directory).empty(), "a process's icon is not kept: its id means nothing next time");

	Got named;
	icons.icons_for({.bundle = "", .name = "Some Tool", .pid = 322}, into(named, returned));
	check(mac.pending.size() == 1 && mac.asked.back() == app_icon_by_pid_command(322, session_sizes).line,
		"an app with a name only is asked for by its process");
	mac.answer(line_for(session_sizes, 7));
	settle();
	check(named.icons != nullptr && names(directory).size() == 1, "its icon is kept under its name");
	Got renamed_pid;
	icons.icons_for({.bundle = "", .name = "Some Tool", .pid = 999}, into(renamed_pid, returned));
	settle();
	check(mac.asked.size() == 2 && renamed_pid.icons == named.icons, "the same name is the same app");

	FakeMac next;
	AppIcons later(directory, next.runner());
	Got kept;
	later.icons_for({.bundle = "", .name = "Some Tool", .pid = 12}, into(kept, returned));
	settle();
	check(next.asked.empty() && kept.icons != nullptr && set_is(*kept.icons, session_sizes, 7),
		"the next session finds it by name");
	Got no_such;
	later.icons_for({.bundle = "", .name = "", .pid = 0}, into(no_such, returned));
	settle();
	check(next.asked.empty() && no_such.times == 1 && no_such.icons == nullptr,
		"an app with nothing to name it is not asked for");
	Got a_bundle_and_a_name;
	later.icons_for({.bundle = "com.example.x", .name = "Some Tool", .pid = 12}, into(a_bundle_and_a_name, returned));
	check(next.asked.size() == 1, "a bundle identifier is the app before its name is");
}

void test_no_folder_keeps_nothing() {
	FakeMac mac;
	AppIcons icons("", mac.runner());
	Got got;
	bool returned = true;
	icons.icons_for(finder(), into(got, returned));
	mac.answer(line_for(session_sizes, 8));
	settle();
	check(got.icons != nullptr, "the icon is read all the same");
	Got again;
	icons.icons_for(finder(), into(again, returned));
	settle();
	check(mac.asked.size() == 1 && again.icons == got.icons, "and kept in memory for the session");
}

void test_bundle_text_is_quoted_for_the_macs_shell() {
	FakeMac mac;
	AppIcons icons(fresh_directory(), mac.runner());
	Got got;
	bool returned = true;
	icons.icons_for({.bundle = "x'; touch /tmp/pwned; '", .name = "X", .pid = 1}, into(got, returned));
	check(mac.pending.size() == 1, "asked");
	const std::string &line = mac.pending.front().command;
	check(line.find("'x'\\''; touch /tmp/pwned; '\\'''") != std::string::npos, "the identifier is one quoted word");
}

void test_destroyed_with_requests_waiting() {
	FakeMac mac;
	Got waiting, queued, known;
	bool returned = true;
	{
		auto icons = std::make_unique<AppIcons>(fresh_directory(), mac.runner());
		icons->icons_for(finder(), into(waiting, returned));
		icons->icons_for({.bundle = "com.example.q", .name = "Q", .pid = 2}, into(queued, returned));
		mac.answer(line_for(session_sizes, 1));
		settle();
		check(waiting.times == 1);
		icons->icons_for(finder(), into(known, returned));
		icons->icons_for({.bundle = "com.example.q", .name = "Q", .pid = 2}, into(queued, returned));
		icons.reset();
	}
	settle();
	check(known.times == 0, "an answer already posted is dropped with the object");
	check(mac.pending.size() == 1, "the queued app's command was on the Mac");
	mac.answer(line_for(session_sizes, 2));
	settle();
	check(queued.times == 0 && known.times == 0 && mac.pending.empty() && mac.asked.size() == 2,
		"a late reply reaches nothing and starts nothing");
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/remote-app-icons";
	std::error_code ec;
	fsys::remove_all(root, ec);
	fsys::create_directories(root, ec);

	test_parse_reads_premultiplied_argb();
	test_parse_orders_by_the_sizes_asked();
	test_icon_set_survives_a_move();
	test_parse_gives_the_scripts_reason();
	test_parse_refuses_whole();
	test_cache_directory();
	test_cache_miss_and_hit();
	test_cache_damaged_entry();
	test_cache_refuses_what_the_script_does_not_print();
	test_cache_names_stay_in_the_folder();
	test_asks_the_mac_once_and_keeps_it();
	test_requests_under_way_share_one_command();
	test_one_command_at_a_time();
	test_kept_icons_outlive_the_session();
	test_damaged_entry_is_asked_again();
	test_failures_are_not_kept_and_not_repeated();
	test_apps_without_a_bundle();
	test_no_folder_keeps_nothing();
	test_bundle_text_is_quoted_for_the_macs_shell();
	test_destroyed_with_requests_waiting();
	return unit::summary();
}
