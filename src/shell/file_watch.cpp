#include "shell/file_watch.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace file_watch {

namespace {

// A write in place is seen as it happens and again at its close; a save by
// rename-over as a move into the directory.
constexpr uint32_t watched_events = IN_MODIFY | IN_CLOSE_WRITE | IN_CREATE | IN_DELETE
	| IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF;

std::unexpected<std::error_code> errno_error() {
	return std::unexpected(std::error_code{errno, std::generic_category()});
}

std::string join(const std::string &dir, std::string_view name) {
	return dir.ends_with('/') ? dir + std::string{name} : dir + '/' + std::string{name};
}

} // namespace

Watcher::Watcher() : fd_(inotify_init1(IN_NONBLOCK | IN_CLOEXEC)) {
}

Watcher::~Watcher() {
	if (fd_ >= 0) {
		close(fd_);
	}
}

std::expected<void, std::error_code> Watcher::add(const std::string &path) {
	struct stat info{};
	if (stat(path.c_str(), &info) != 0) {
		return errno_error();
	}
	auto added = S_ISDIR(info.st_mode) ? add_tree(path) : add_file(path);
	if (added.has_value()) {
		roots_.push_back(path);
	}
	return added;
}

std::expected<void, std::error_code> Watcher::add_tree(const std::string &path) {
	int wd = inotify_add_watch(fd_, path.c_str(), watched_events);
	if (wd < 0) {
		return errno_error();
	}
	Dir &dir = dirs_[wd];
	// A directory reached twice (a symlink back up the tree) is one watch
	// descriptor: its entries are walked once.
	bool walked = dir.whole;
	if (dir.path.empty()) {
		dir.path = path;
	}
	dir.whole = true;
	dir.names.clear();
	if (walked) {
		return {};
	}
	std::error_code ec;
	for (const std::filesystem::directory_entry &entry :
			std::filesystem::directory_iterator(path, ec)) {
		std::error_code entry_ec;
		if (entry.is_directory(entry_ec)) {
			(void)add_tree(entry.path().string()); // gone since the listing: nothing to watch
		}
	}
	return {};
}

std::expected<void, std::error_code> Watcher::add_file(const std::string &path) {
	std::filesystem::path file{path};
	std::string parent = file.parent_path().string();
	if (parent.empty()) {
		parent = ".";
	}
	int wd = inotify_add_watch(fd_, parent.c_str(), watched_events);
	if (wd < 0) {
		return errno_error();
	}
	Dir &dir = dirs_[wd];
	if (dir.path.empty()) {
		dir.path = parent;
	}
	std::string name = file.filename().string();
	if (!dir.whole && std::ranges::find(dir.names, name) == dir.names.end()) {
		dir.names.push_back(std::move(name));
	}
	return {};
}

void Watcher::handle(const inotify_event &event,
		std::function_ref<void(const std::string &)> changed) {
	if ((event.mask & IN_Q_OVERFLOW) != 0) {
		for (const std::string &root : roots_) {
			changed(root);
		}
		return;
	}
	if ((event.mask & IN_IGNORED) != 0) {
		dirs_.erase(event.wd);
		return;
	}
	auto found = dirs_.find(event.wd);
	if (found == dirs_.end()) {
		return;
	}
	Dir &dir = found->second;
	if (event.len == 0) { // the directory itself went or moved
		if (dir.whole) {
			changed(dir.path);
		}
		return;
	}
	std::string_view name{event.name};
	if (!dir.whole && std::ranges::find(dir.names, name) == dir.names.end()) {
		return;
	}
	std::string path = join(dir.path, name);
	if (dir.whole && (event.mask & IN_ISDIR) != 0
			&& (event.mask & (IN_CREATE | IN_MOVED_TO)) != 0) {
		(void)add_tree(path); // a directory made later is watched from now on
	}
	// One line per path: a name that holds a newline reports its directory.
	changed(name.contains('\n') ? dir.path : path);
}

void Watcher::read(std::function_ref<void(const std::string &)> changed) {
	alignas(inotify_event) char buffer[16384];
	for (;;) {
		ssize_t n = ::read(fd_, buffer, sizeof buffer);
		if (n <= 0) { // EAGAIN: nothing more pending
			return;
		}
		for (ssize_t at = 0; at < n;) {
			const auto *event = reinterpret_cast<const inotify_event *>(buffer + at);
			at += static_cast<ssize_t>(sizeof(inotify_event) + event->len);
			handle(*event, changed);
		}
	}
}

} // namespace file_watch

int watch_command(int argc, char *argv[]) {
	// argv[0] is "watch"; the paths follow.
	if (argc < 2) {
		std::fputs("usage: wayland-canvas watch <path>...\n", stderr);
		return 2;
	}
	// The shell that started this goes, and so does the watch: a reload or a
	// crash of the shell never leaves one behind.
	pid_t parent = getppid();
	prctl(PR_SET_PDEATHSIG, SIGTERM);
	if (getppid() != parent) {
		return 0;
	}
	std::signal(SIGPIPE, SIG_IGN); // a closed reader is a failed write, not a signal

	file_watch::Watcher watcher;
	if (!watcher.ok()) {
		std::fprintf(stderr, "wayland-canvas: cannot watch: %s\n", std::strerror(errno));
		return 1;
	}
	for (int i = 1; i < argc; i++) {
		auto added = watcher.add(argv[i]);
		// A root that does not exist yet has nothing to watch; any other
		// reason (permission, the user's watch limit) is worth saying.
		if (!added.has_value() && added.error() != std::errc::no_such_file_or_directory) {
			std::fprintf(stderr, "wayland-canvas: cannot watch %s: %s\n", argv[i],
				added.error().message().c_str());
		}
	}
	if (watcher.watched() == 0) {
		std::fputs("wayland-canvas: nothing to watch\n", stderr);
		return 1;
	}

	// stdout is polled for the reader's end closing, which reports POLLERR on
	// a pipe: the watch ends without waiting for the next change to find out.
	pollfd fds[2] = {{.fd = watcher.fd(), .events = POLLIN, .revents = 0},
		{.fd = STDOUT_FILENO, .events = 0, .revents = 0}};
	for (;;) {
		if (poll(fds, 2, -1) < 0) {
			if (errno == EINTR) {
				continue;
			}
			return 1;
		}
		if ((fds[1].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
			return 0;
		}
		if ((fds[0].revents & POLLIN) == 0) {
			continue;
		}
		std::string lines;
		watcher.read([&](const std::string &path) {
			lines += path;
			lines += '\n';
		});
		if (!lines.empty() && (std::fwrite(lines.data(), 1, lines.size(), stdout) != lines.size()
				|| std::fflush(stdout) != 0)) {
			return 0;
		}
	}
}
