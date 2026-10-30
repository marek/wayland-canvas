// Unit tests for src/apps/icons.cpp: what finds an icon by a string a client chose. A name
// is a theme icon name and nothing else: a path, a `..` and a FIFO's path give no icon and
// open nothing, where a desktop entry's own path still loads. A scratch theme under
// $CANVAS_TMP/unit/icons holds the icons; the user's theme and settings are never read.
// Run via `meson test` (test 'icons').

#include <sys/stat.h>
#include <unistd.h>

#include <cairo.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "apps/icons.h"
#include "check.h"

namespace {

using unit::check;
namespace fs = std::filesystem;

constexpr uint32_t red = 0xffdd2222, blue = 0xff2222dd;

void write_png(const std::string &path, int side, uint32_t colour) {
	cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, side, side);
	cairo_t *cr = cairo_create(surface);
	cairo_set_source_rgb(cr, ((colour >> 16) & 0xff) / 255.0, ((colour >> 8) & 0xff) / 255.0,
		(colour & 0xff) / 255.0);
	cairo_paint(cr);
	cairo_destroy(cr);
	check(cairo_surface_write_to_png(surface, path.c_str()) == CAIRO_STATUS_SUCCESS,
		"cannot write " + path);
	cairo_surface_destroy(surface);
}

uint32_t middle(cairo_surface_t *surface) {
	cairo_surface_flush(surface);
	int stride = cairo_image_surface_get_stride(surface);
	int side = cairo_image_surface_get_width(surface);
	const auto *data = cairo_image_surface_get_data(surface);
	return *reinterpret_cast<const uint32_t *>(data + (side / 2) * stride + (side / 2) * 4);
}

} // namespace

int main() {
	check(Icons::is_name("firefox") && Icons::is_name("org.gnome.Nautilus")
			&& Icons::is_name("wc-test-icon.png"),
		"a theme icon name is a name");
	check(!Icons::is_name("") && !Icons::is_name("/etc/passwd") && !Icons::is_name("a/b")
			&& !Icons::is_name("../x") && !Icons::is_name("x/..") && !Icons::is_name("a..b"),
		"an empty string, a path and a `..` are none");

	const char *env = std::getenv("CANVAS_TMP");
	std::string root = env && *env ? env : "tmp";
	root = fs::absolute(root + "/unit/icons").string();
	std::error_code ignored;
	fs::remove_all(root, ignored);
	std::string theme = root + "/data/icons/hicolor";
	fs::create_directories(theme + "/48x48/apps");
	fs::create_directories(root + "/system");
	std::ofstream(theme + "/index.theme")
		<< "[Icon Theme]\nName=Hicolor\nDirectories=48x48/apps\n\n"
		   "[48x48/apps]\nSize=48\nContext=Applications\nType=Fixed\n";
	write_png(theme + "/48x48/apps/wc-unit.png", 16, red);
	// Two levels above the apps directory: `../../outside` from a theme name lands here.
	write_png(theme + "/outside.png", 16, blue);
	write_png(root + "/path.png", 16, blue);
	std::string fifo = root + "/fifo";
	check(mkfifo(fifo.c_str(), 0600) == 0, "a FIFO is made");

	// The user's own theme and settings are not what this test reads.
	setenv("GSETTINGS_BACKEND", "memory", 1);
	setenv("HOME", root.c_str(), 1);
	setenv("XDG_CONFIG_HOME", (root + "/config").c_str(), 1);
	setenv("XDG_DATA_HOME", (root + "/data").c_str(), 1);
	setenv("XDG_DATA_DIRS", (root + "/system").c_str(), 1);
	alarm(20); // a lookup that opens the FIFO would wait for ever: the test fails instead

	Icons icons;
	cairo_surface_t *found = icons.lookup_name("wc-unit", 24);
	check(found != nullptr && cairo_image_surface_get_width(found) == 24
			&& (middle(found) & 0xffffff) == (red & 0xffffff),
		"a theme icon is found by its name, scaled to the size");
	check(icons.lookup_name("wc-missing", 24) == nullptr, "a name the theme lacks gives none");
	check(icons.lookup_name("wc-unit", 0) == nullptr, "no size gives none");

	check(icons.lookup_name("../../outside", 24) == nullptr,
		"a name that climbs out of the theme gives none");
	check(icons.lookup("../../outside", 24) == nullptr,
		"and so does the same string where a path is allowed");
	check(icons.lookup_name(root + "/path.png", 24) == nullptr,
		"a path to a PNG is no name");
	check(icons.lookup_name(fifo, 24) == nullptr, "a path to a FIFO is none, and opens nothing");

	cairo_surface_t *entry = icons.lookup(root + "/path.png", 24);
	check(entry != nullptr && (middle(entry) & 0xffffff) == (blue & 0xffffff),
		"a desktop entry's absolute path still loads");
	return unit::summary();
}
