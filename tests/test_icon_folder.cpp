// Unit tests for IconFolder and IconWrite (src/windows/icon_file.cpp): the folder one
// compositor's window icon files live in, and the writes that fill it. Starting the folder
// empties what a crashed run left there and leaves another display's folder alone; it is private
// to the user (mode 0700), below parents that are not; an absolute display names the directory,
// as the control socket's path does; a run with no runtime directory or no display makes
// nothing. A write reports on the loop and never before, holds the icon as it was when the write
// began, gives the file to whoever takes it and removes one no one does; a write that is dropped
// or replaced leaves no file and reports nothing; one that cannot be made still reports.
// Scratch space is $CANVAS_TMP/unit/icon-folder.
// Run via `meson test` (test 'icon-folder').

#include <sys/stat.h>
#include <unistd.h>

#include <cairo.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "check.h"
#include "core/config.h"
#include "windows/icon_file.h"

namespace {

using unit::check;
namespace fs = std::filesystem;

constexpr mode_t permission_bits = 07777;

std::optional<mode_t> mode_of(const std::string &path) {
	struct stat info{};
	if (stat(path.c_str(), &info) != 0) {
		return std::nullopt;
	}
	return info.st_mode & permission_bits;
}

void plant(const std::string &path) {
	fs::create_directories(fs::path(path).parent_path());
	std::ofstream(path) << "left behind";
}

constexpr uint32_t red = 0xffdd2222, blue = 0xff2222dd;

CairoSurfacePtr solid(int side, uint32_t colour) {
	CairoSurfacePtr surface{cairo_image_surface_create(CAIRO_FORMAT_ARGB32, side, side)};
	CairoPtr cr{cairo_create(surface.get())};
	cairo_set_source_rgb(cr.get(), ((colour >> 16) & 0xff) / 255.0, ((colour >> 8) & 0xff) / 255.0,
		(colour & 0xff) / 255.0);
	cairo_paint(cr.get());
	return surface;
}

uint32_t middle(cairo_surface_t *surface) {
	cairo_surface_flush(surface);
	int stride = cairo_image_surface_get_stride(surface);
	int side = cairo_image_surface_get_width(surface);
	const auto *data = cairo_image_surface_get_data(surface);
	return *reinterpret_cast<const uint32_t *>(data + (side / 2) * stride + (side / 2) * 4);
}

// Runs the loop until `ready`; false when ten seconds go by first.
bool pump(wl_event_loop *loop, const std::function<bool()> &ready) {
	auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (!ready()) {
		if (std::chrono::steady_clock::now() > deadline) {
			return false;
		}
		wl_event_loop_dispatch(loop, 20);
	}
	return true;
}

// Runs the loop for a moment, for what must not happen.
void pump_a_while(wl_event_loop *loop) {
	for (int i = 0; i < 5; i++) {
		wl_event_loop_dispatch(loop, 20);
	}
}

void check_writes(const std::string &root) {
	alarm(60); // a write that never reports fails the test instead of hanging it
	wl_event_loop *loop = wl_event_loop_create();
	std::string runtime = root + "/writes";
	IconFolder folder;
	folder.start(runtime.c_str(), "wayland-write");
	std::string dir = runtime + "/" + config::icon_files_dir + "/wayland-write";
	// the largest icon the compositor takes: its encode outlasts the changes below
	constexpr int side = config::toplevel_icon_max_px;
	CairoSurfacePtr icon = solid(side, red);

	// A write reports on the loop, never before; its file holds the icon as it was.
	std::unique_ptr<IconWrite> pending;
	std::optional<IconFile> taken;
	bool called = false;
	pending = folder.write(*loop, 7, 3, icon.get(), [&](IconFile file) {
		pending.reset(); // as the window's icon does
		taken = std::move(file);
		called = true;
	});
	check(pending != nullptr, "a write starts in a folder that is there");
	check(!called, "and reports nothing until the loop runs");
	{
		CairoSurfacePtr changed = solid(side, blue);
		CairoPtr cr{cairo_create(icon.get())};
		cairo_set_source_surface(cr.get(), changed.get(), 0, 0);
		cairo_paint(cr.get());
	}
	check(pump(loop, [&] { return called; }), "the write reports on the loop");
	check(taken.has_value() && taken->path() == dir + "/7-3.png",
		"with the file named by the window and the serial");
	std::string path = taken.has_value() ? taken->path() : "";
	CairoSurfacePtr read{cairo_image_surface_create_from_png(path.c_str())};
	check(cairo_surface_status(read.get()) == CAIRO_STATUS_SUCCESS
			&& cairo_image_surface_get_width(read.get()) == side
			&& (middle(read.get()) & 0xffffff) == (red & 0xffffff),
		"the file holds the icon as it was when the write began, not as it was changed to");
	taken.reset();
	check(!fs::exists(path) && fs::is_empty(dir), "a file no one keeps is removed");

	// A write dropped before it reports leaves no file and reports nothing.
	bool dropped_called = false;
	std::unique_ptr<IconWrite> dropped = folder.write(*loop, 8, 1, icon.get(),
		[&](IconFile) { dropped_called = true; });
	dropped.reset();
	pump_a_while(loop);
	check(!dropped_called && fs::is_empty(dir), "a write that is dropped leaves no file");

	// A newer write replaces the older, as a window's new icon does.
	bool older_called = false;
	std::optional<IconFile> newer;
	std::unique_ptr<IconWrite> latest = folder.write(*loop, 8, 1, icon.get(),
		[&](IconFile) { older_called = true; });
	latest.reset();
	latest = folder.write(*loop, 8, 2, icon.get(), [&](IconFile file) { newer = std::move(file); });
	check(pump(loop, [&] { return newer.has_value(); }), "the newer write reports");
	check(!older_called && newer.has_value() && newer->path() == dir + "/8-2.png"
			&& !fs::exists(dir + "/8-1.png"),
		"the older reported nothing and left no file");
	latest.reset();
	newer.reset();

	// A write that cannot be made still reports, with no file.
	fs::remove_all(dir);
	std::optional<IconFile> failed;
	std::unique_ptr<IconWrite> broken = folder.write(*loop, 9, 1, icon.get(),
		[&](IconFile file) { failed = std::move(file); });
	check(pump(loop, [&] { return failed.has_value(); }), "a write that fails reports");
	check(failed.has_value() && failed->path().empty(), "with no file");
	broken.reset();

	IconFolder not_started;
	check(not_started.write(*loop, 1, 1, icon.get(), [](IconFile) {}) == nullptr,
		"a folder that was not started writes nothing");
	wl_event_loop_destroy(loop);
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	std::string root = env && *env ? env : "tmp";
	root = fs::absolute(root + "/unit/icon-folder").string();
	std::error_code ignored;
	fs::remove_all(root, ignored);
	umask(022);

	std::string runtime = root + "/run";
	std::string icons = runtime + "/" + config::icon_files_dir;
	std::string stale = icons + "/wayland-test/1-1.png";
	std::string other_run = icons + "/wayland-other/2-1.png";
	plant(stale);
	plant(icons + "/wayland-test/sub/3-1.png");
	plant(other_run);
	{
		IconFolder folder;
		folder.start(runtime.c_str(), "wayland-test");
		check(!fs::exists(stale) && !fs::exists(icons + "/wayland-test/sub"),
			"what a crashed run left in the folder is gone once the run starts");
		check(fs::is_directory(icons + "/wayland-test"), "and the folder is there");
		check(mode_of(icons + "/wayland-test") == 0700, "the folder is private to the user");
		check(fs::exists(other_run), "another display's folder is left alone");
	}
	check(!fs::exists(icons + "/wayland-test"), "the folder goes with the run");
	check(fs::exists(other_run), "and only that folder");

	// An absolute display names the directory, as the control socket's path does.
	std::string elsewhere = root + "/elsewhere";
	{
		IconFolder folder;
		folder.start("/nonexistent", (elsewhere + "/wayland-abs").c_str());
		std::string parent = elsewhere + "/" + config::icon_files_dir;
		std::string made = parent + "/wayland-abs";
		check(fs::is_directory(made) && mode_of(made) == 0700,
			"an absolute display's folder is made below its directory, private");
		check(mode_of(parent) == 0755, "the folders above it are not");
		check(!fs::exists("/nonexistent"), "and nothing is made below the runtime directory");
	}

	// No runtime directory, or no display: nothing is made.
	std::string none = root + "/none";
	{
		IconFolder folder;
		folder.start(nullptr, "wayland-test");
		folder.start(none.c_str(), "");
		folder.start(none.c_str(), nullptr);
		folder.start("", "wayland-test");
		check(!fs::exists(none), "a run with no runtime directory or display makes nothing");
	}

	check_writes(root);
	return unit::summary();
}
