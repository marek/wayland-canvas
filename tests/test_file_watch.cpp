// Unit tests for src/shell/file_watch.cpp: the one inotify instance the shell watches its files
// through. Files live under $CANVAS_TMP/unit/file-watch.
// Run via `meson test` (test 'file-watch').

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "shell/file_watch.h"

namespace {

using unit::check;

std::string root;

void put(const std::string &path, std::string_view contents) {
	std::FILE *file = std::fopen(path.c_str(), "wb");
	check(file != nullptr, std::format("cannot write {}", path));
	if (file != nullptr) {
		std::fwrite(contents.data(), 1, contents.size(), file);
		std::fclose(file);
	}
}

// The paths reported since the last call, in order, repeats dropped.
std::vector<std::string> reported(file_watch::Watcher &watcher) {
	std::vector<std::string> out;
	watcher.read([&](const std::string &path) {
		if (std::ranges::find(out, path) == out.end()) {
			out.push_back(path);
		}
	});
	return out;
}

bool has(const std::vector<std::string> &paths, const std::string &path) {
	return std::ranges::find(paths, path) != paths.end();
}

std::string fresh(std::string_view name) {
	std::string dir = root + "/" + std::string{name};
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	std::filesystem::create_directories(dir, ec);
	return dir;
}

void a_directory_is_watched_with_what_is_below_it() {
	std::string dir = fresh("tree");
	std::filesystem::create_directories(dir + "/plugin/deep");
	put(dir + "/plugin/deep/Old.qml", "old");
	file_watch::Watcher watcher;
	check(watcher.ok(), "the kernel gave an inotify instance");
	check(watcher.add(dir).has_value(), "the directory is watched");
	check(watcher.watched() == 3, std::format("the directory and the two below it are "
		"watched ({})", watcher.watched()));
	check(reported(watcher).empty(), "nothing is reported before a change");

	put(dir + "/plugin/deep/Old.qml", "edited");
	std::vector<std::string> seen = reported(watcher);
	check(has(seen, dir + "/plugin/deep/Old.qml"), "a file written in place, two levels down, "
		"is reported by its path");

	put(dir + "/plugin/deep/Old.qml.tmp", "swapped");
	reported(watcher);
	std::filesystem::rename(dir + "/plugin/deep/Old.qml.tmp", dir + "/plugin/deep/Old.qml");
	seen = reported(watcher);
	check(has(seen, dir + "/plugin/deep/Old.qml"), "a file saved by rename-over is reported "
		"by the name it was renamed to");

	std::filesystem::remove(dir + "/plugin/deep/Old.qml");
	check(has(reported(watcher), dir + "/plugin/deep/Old.qml"), "a deleted file is reported");
}

void a_directory_made_later_is_watched() {
	std::string dir = fresh("later");
	file_watch::Watcher watcher;
	check(watcher.add(dir).has_value(), "the directory is watched");

	std::filesystem::create_directories(dir + "/new-plugin");
	std::vector<std::string> seen = reported(watcher);
	check(has(seen, dir + "/new-plugin"), "a directory made under the root is reported");
	check(watcher.watched() == 2, std::format("and watched from then on ({})",
		watcher.watched()));

	put(dir + "/new-plugin/plugin.json", "{}");
	check(has(reported(watcher), dir + "/new-plugin/plugin.json"),
		"a file in the new directory is reported");

	std::string staged = fresh("staged");
	put(staged + "/Hello.qml", "hello");
	std::filesystem::rename(staged, dir + "/moved-in");
	seen = reported(watcher);
	check(has(seen, dir + "/moved-in"), "a directory moved into the root is reported");
	put(dir + "/moved-in/Hello.qml", "edited");
	check(has(reported(watcher), dir + "/moved-in/Hello.qml"),
		"and its files are watched");
}

void a_file_is_watched_through_its_parent() {
	std::string dir = fresh("file");
	put(dir + "/shell.json", "{}");
	put(dir + "/canvas.conf", "");
	file_watch::Watcher watcher;
	check(watcher.add(dir + "/shell.json").has_value(), "the file is watched");
	check(watcher.watched() == 1, "through one directory");

	put(dir + "/canvas.conf", "[shortcuts]");
	check(reported(watcher).empty(), "a sibling's change is not reported");

	put(dir + "/shell.json", "{\"a\": 1}");
	check(has(reported(watcher), dir + "/shell.json"), "a write in place is reported");

	put(dir + "/shell.json.new", "{}");
	reported(watcher);
	std::filesystem::rename(dir + "/shell.json.new", dir + "/shell.json");
	check(has(reported(watcher), dir + "/shell.json"), "a save by rename-over is reported");

	std::filesystem::create_directories(dir + "/sub");
	check(reported(watcher).empty(), "a directory beside it is not watched");
}

void a_file_and_its_directory_together() {
	std::string dir = fresh("both");
	put(dir + "/a.qml", "");
	file_watch::Watcher watcher;
	check(watcher.add(dir + "/a.qml").has_value(), "the file is watched");
	check(watcher.add(dir).has_value(), "and then its directory");
	check(watcher.watched() == 1, "one watch for both");
	put(dir + "/b.qml", "");
	check(has(reported(watcher), dir + "/b.qml"), "the directory's other files are reported");
}

void a_path_that_is_not_there() {
	std::string dir = fresh("missing");
	file_watch::Watcher watcher;
	auto added = watcher.add(dir + "/nothing");
	check(!added.has_value() && added.error() == std::errc::no_such_file_or_directory,
		"a missing path says so");
	check(watcher.watched() == 0, "and watches nothing");
}

void a_symlink_back_up_the_tree_ends() {
	std::string dir = fresh("loop");
	std::filesystem::create_directories(dir + "/sub");
	std::filesystem::create_directory_symlink(dir, dir + "/sub/up");
	file_watch::Watcher watcher;
	check(watcher.add(dir).has_value(), "a tree with a link back to its root is watched");
	check(watcher.watched() == 2, std::format("each directory once ({})", watcher.watched()));
}

void one_instance_holds_any_number_of_paths() {
	std::string dir = fresh("many");
	file_watch::Watcher watcher;
	for (int i = 0; i < 60; i++) {
		std::filesystem::create_directories(std::format("{}/p{}/q", dir, i));
		put(std::format("{}/p{}/f.qml", dir, i), "");
	}
	check(watcher.add(dir).has_value(), "a tree of 121 directories is watched");
	check(watcher.watched() == 121, std::format("each directory has its watch ({})",
		watcher.watched()));
	put(dir + "/p59/q/g.qml", "");
	check(has(reported(watcher), dir + "/p59/q/g.qml"), "the last is as live as the first");
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/file-watch";
	std::error_code ec;
	std::filesystem::remove_all(root, ec);
	std::filesystem::create_directories(root, ec);

	a_directory_is_watched_with_what_is_below_it();
	a_directory_made_later_is_watched();
	a_file_is_watched_through_its_parent();
	a_file_and_its_directory_together();
	a_path_that_is_not_there();
	a_symlink_back_up_the_tree_ends();
	one_instance_holds_any_number_of_paths();

	std::filesystem::remove_all(root, ec);
	return unit::summary();
}
