#pragma once

#include <cairo.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "core/util.h"

// The PNG a window's buffer icon reaches the shell as
// (docs/intents/platform/ipc.md#window-icons). It owns the file: the file is
// removed when the object goes, or is assigned another.
class IconFile {
public:
	IconFile() = default;
	explicit IconFile(std::string path) : path_(std::move(path)) {}
	~IconFile() { remove(); }
	IconFile(IconFile &&other) noexcept : path_(std::exchange(other.path_, {})) {}
	IconFile &operator=(IconFile &&other) noexcept {
		if (this != &other) {
			remove();
			path_ = std::exchange(other.path_, {});
		}
		return *this;
	}
	IconFile(const IconFile &) = delete;
	IconFile &operator=(const IconFile &) = delete;

	// The absolute path; empty for none.
	const std::string &path() const { return path_; }

private:
	void remove();

	std::string path_;
};

// An icon's PNG on its way to disk. A worker thread encodes a copy of the icon
// and writes the file, then wakes the loop through a pipe; the loop hands the
// file to `done`. The worker touches nothing but what this holds
// (docs/intents/platform/cpp-standards.md, worker threads).
class IconWrite {
public:
	// Called once, on the loop, with the file; it holds none when the PNG could
	// not be written. It may destroy the IconWrite.
	using Done = std::function<void(IconFile)>;

	// Copies `icon`, which the caller may then change or free.
	IconWrite(std::string path, cairo_surface_t *icon, Done done);
	// Joins the worker; a file no one took is removed.
	~IconWrite();
	IconWrite(const IconWrite &) = delete;
	IconWrite &operator=(const IconWrite &) = delete;

	// Starts the worker; `done` is called from `loop`. False (logged) when it
	// cannot be started.
	bool start(wl_event_loop &loop);

private:
	void encode();
	void finish();

	std::string path_;
	CairoSurfacePtr icon_;
	Done done_;
	bool written_ = false;
	int woken_[2] = {-1, -1}; // the worker writes a byte to [1], the loop reads [0]
	EventSourcePtr source_;
	std::thread worker_;
};

// The folder one compositor's icon files live in:
// $XDG_RUNTIME_DIR/<config::icon_files_dir>/<wayland display>/. It is made
// empty and private (mode 0700) when the run begins, for what a crashed one
// left, and removed with the run.
class IconFolder {
public:
	IconFolder() = default;
	~IconFolder();
	IconFolder(const IconFolder &) = delete;
	IconFolder &operator=(const IconFolder &) = delete;

	// Makes the folder of `display` below `runtime_dir`, or below the directory
	// of an absolute `display`, as the control socket's path does (platform/
	// ipc_server.h); nothing is made when either is missing or the folder
	// cannot be.
	void start(const char *runtime_dir, const char *display);
	// Starts writing `icon` as <window>-<serial>.png, whole or not at all; null
	// when there is no folder or the write cannot start. `done` is called from
	// `loop` when the file is there, or cannot be.
	std::unique_ptr<IconWrite> write(wl_event_loop &loop, uint64_t window, uint32_t serial,
		cairo_surface_t *icon, IconWrite::Done done);

private:
	void clear();

	std::string path_;
};
