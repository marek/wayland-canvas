#pragma once

#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <vector>

struct inotify_event;

// `wayland-canvas watch <path>...`: prints a line, the changed path, for
// every change under the paths, until its stdout closes; the shell reads it
// as the one watcher of its own files. Exits 0 when the reader goes or the
// parent dies, 1 when nothing could be watched, 2 on a bad command line.
// Used by main().
int watch_command(int argc, char *argv[]);

namespace file_watch {

// One inotify instance over any number of paths. A directory is watched with
// every directory below it, and one made later; a file through its parent
// directory, so a save by rename-over is seen, reporting only that file.
class Watcher {
public:
	Watcher();
	~Watcher();
	Watcher(const Watcher &) = delete;
	Watcher &operator=(const Watcher &) = delete;

	// False when the kernel refused the instance.
	bool ok() const { return fd_ >= 0; }
	// Readable when events wait.
	int fd() const { return fd_; }
	// How many directories are watched.
	std::size_t watched() const { return dirs_.size(); }

	// Starts watching `path`; the error says why it cannot (a path that does
	// not exist is `no_such_file_or_directory`).
	std::expected<void, std::error_code> add(const std::string &path);

	// Reads what is pending and calls `changed` with the path of each change.
	// When the kernel dropped events, with every path added: any may have
	// changed.
	void read(std::function_ref<void(const std::string &)> changed);

private:
	// What one watch descriptor stands for. `whole` is every entry of the
	// directory; else only the files named in `names`.
	struct Dir {
		std::string path;
		bool whole = false;
		std::vector<std::string> names;
	};

	std::expected<void, std::error_code> add_tree(const std::string &path);
	std::expected<void, std::error_code> add_file(const std::string &path);
	void handle(const inotify_event &event, std::function_ref<void(const std::string &)> changed);

	int fd_ = -1;
	std::unordered_map<int, Dir> dirs_;
	std::vector<std::string> roots_;
};

} // namespace file_watch
