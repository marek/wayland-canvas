// End-to-end scenario for a window's own icon (xdg-toplevel-icon-v1,
// docs/intents/platform/protocols.md), with tests/clients/icon-client.c: the sizes
// the compositor advertises against the sizes it draws; the window list's `icon` for a window
// that gave buffers, one that gave a name and one that gave none
// (docs/intents/platform/ipc.md); a name or an app id that is a path (a FIFO's, one climbing
// out of the theme) giving no icon, in the window list and in the switcher, which still opens
// and draws with the FIFO in place, while a theme name still draws; the PNG of the buffers
// (the largest of four sent in an order where the first, the nearest and the largest
// differ), its pixels, an XRGB buffer's made opaque, where it lives, the folder private to the
// user, and the window list naming it only once the worker has written it; the switcher drawing
// the buffer nearest its icon's size at one and at two times the output's scale, and drawing
// again when the icon changes; the PNG replaced under a new name; an unset icon, a window
// that unmaps and keeps its toplevel, and a closed window taking their file with them; and
// the folder and the files left going with the run.
// Writes only under $CANVAS_TMP and the compositor's own icon folder, which the run removes.
#include <cairo.h>
#include <algorithm>
#include <charconv>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <linux/input-event-codes.h>
#include <optional>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <system_error>
#include <utility>
#include <vector>
#include "core/config.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/control.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/image.h"
#include "harness/run.h"
#include "platform/output.h"
#include "windows/switcher_layout.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr uint32_t red = 0xffdd2222, green = 0xff22cc22, blue = 0xff2222dd;
constexpr uint32_t violet = 0xffcc22cc, cyan = 0xff22cccc;
constexpr uint32_t yellow = 0xffdddd22;

Child buffers, closer, keeper, named, plain; // the windows that give an icon, by what they give
Child fifo, dots, themed; // those that name a path or a theme icon
Child xrgb, unmapper; // an opaque-format icon; one that unmaps without destroying its toplevel
std::vector<View *> order; // the switcher's entries, as it opened
View *unmapper_view = nullptr; // the window that unmaps, taken while it is mapped
std::string buffers_file, replaced_file, closer_file, keeper_file, xrgb_file, unmapper_file;
long long buffers_id = 0;
// The icon theme the run reads, and what a name or app id that is a path would reach.
constexpr uint32_t orange = 0xffe0a020, outside = 0xff90e020;
std::string fifo_path;

View *titled(std::string_view title) {
	for (View *view : server->views) {
		const char *name = view->shell_title();
		if (view->mapped && name != nullptr && title == name) {
			return view;
		}
	}
	return nullptr;
}

bool all_windows_mapped() {
	for (const char *title : {"buf", "closer", "keeper", "named", "plain", "fifo", "dots", "theme",
			"xrgb", "unmapper"}) {
		if (titled(title) == nullptr) {
			return false;
		}
	}
	return true;
}

// Whether the windows that gave buffers have their PNG: it is written off the loop, after the
// icon, and the window list names a file only once it is there.
bool all_files_written() {
	for (const char *title : {"buf", "closer", "keeper", "xrgb", "unmapper"}) {
		View *view = titled(title);
		if (view == nullptr || view->icon.file().empty()) {
			return false;
		}
	}
	return true;
}

// Whether two pixels differ by no more than a channel's rounding.
bool same_colour(uint32_t a, uint32_t b) {
	for (int shift : {0, 8, 16}) {
		int one = (a >> shift) & 0xff, other = (b >> shift) & 0xff;
		if (std::abs(one - other) > 2) {
			return false;
		}
	}
	return true;
}

// What the window list says of the window titled `title`.
struct Listed {
	bool found = false;
	bool has_member = false; // the entry has an `icon` at all
	bool has_icon = false; // and it is an object
	long long id = 0;
	std::string file, name;
};

Listed listed(const std::string &answer, std::string_view title) {
	Listed out;
	JsonAnswer parsed(answer);
	JsonObject *object = parsed.object();
	if (object == nullptr || !json_object_has_member(object, "windows")) {
		return out;
	}
	JsonNode *windows = json_object_get_member(object, "windows");
	if (json_node_get_node_type(windows) != JSON_NODE_ARRAY) {
		return out;
	}
	JsonArray *array = json_node_get_array(windows);
	for (guint i = 0; i < json_array_get_length(array); i++) {
		JsonObject *entry = json_array_get_object_element(array, i);
		if (entry == nullptr || member_string(entry, "title") != title) {
			continue;
		}
		out.found = true;
		out.id = member_int(entry, "id").value_or(0);
		out.has_member = json_object_has_member(entry, "icon");
		JsonNode *icon = out.has_member ? json_object_get_member(entry, "icon") : nullptr;
		if (icon != nullptr && json_node_get_node_type(icon) == JSON_NODE_OBJECT) {
			out.has_icon = true;
			out.file = member_string(json_node_get_object(icon), "file");
			out.name = member_string(json_node_get_object(icon), "name");
		}
		return out;
	}
	return out;
}

// Where the switcher draws the middle of the icon in `view`'s tile, on the screen.
std::pair<int, int> icon_middle(const View *view) {
	Output &o = output();
	SwitcherLayout layout = switcher_layout(order.size(), o.width, o.height, 0);
	double scale = o.wlr->scale;
	for (const SwitcherTile &tile : layout.tiles) {
		if (order[tile.index] == view) {
			return {static_cast<int>((tile.header.x + 8 + config::switcher_icon / 2.0) * scale),
				static_cast<int>((tile.header.y + tile.header.height / 2.0) * scale)};
		}
	}
	return {-1, -1};
}

std::string runtime_icons() {
	return std::format("{}/{}/", std::getenv("XDG_RUNTIME_DIR"), config::icon_files_dir);
}

// A solid `side` x `side` PNG of `colour` (0xAARRGGBB) at `path`.
void write_png(const std::string &path, int side, uint32_t colour) {
	cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, side, side);
	cairo_t *cr = cairo_create(surface);
	cairo_set_source_rgb(cr, ((colour >> 16) & 0xff) / 255.0, ((colour >> 8) & 0xff) / 255.0,
		(colour & 0xff) / 255.0);
	cairo_paint(cr);
	cairo_destroy(cr);
	check(cairo_surface_write_to_png(surface, path.c_str()) == CAIRO_STATUS_SUCCESS,
		std::format("{} written", path));
	cairo_surface_destroy(surface);
}

// The only icon theme the run reads: `wc-theme` in it, and `outside.png` where a `../../outside`
// name from its apps directory lands, so a name that climbs out of the theme has a file to find.
// A FIFO beside it is what a path name would block on.
void make_world() {
	setenv("GSETTINGS_BACKEND", "memory", 1);
	std::string data = scratch_env("XDG_DATA_HOME", "data");
	scratch_env("XDG_DATA_DIRS", "system");
	std::string theme = data + "/icons/hicolor";
	mkdir_p(theme + "/48x48/apps");
	std::ofstream(theme + "/index.theme")
		<< "[Icon Theme]\nName=Hicolor\nDirectories=48x48/apps\n\n"
		   "[48x48/apps]\nSize=48\nContext=Applications\nType=Fixed\n";
	write_png(theme + "/48x48/apps/wc-theme.png", 48, orange);
	write_png(theme + "/outside.png", 48, outside);
	fifo_path = std::filesystem::absolute(scratch() + "/fifo").string();
	check(mkfifo(fifo_path.c_str(), 0600) == 0, "a FIFO was made");
}

Result clients_start() {
	attach_keyboard();
	check(buffers.start_client("CANVAS_ICON_CLIENT", {"--title=buf", "--app-id=iconbuf",
		"--icon-buffer=40:1:22cc22", "--icon-buffer=16:1:dd2222", "--icon-buffer=48:1:dddd22",
		"--icon-buffer=28:1:dd88aa", "--then=24:1:2222dd"}),
		"the client with four buffers started");
	check(closer.start_client("CANVAS_ICON_CLIENT", {"--title=closer", "--app-id=iconcloser",
		"--icon-buffer=32:1:cc22cc"}), "the client that will unset its icon started");
	check(keeper.start_client("CANVAS_ICON_CLIENT", {"--title=keeper", "--app-id=iconkeeper",
		"--icon-buffer=32:1:22cccc"}), "the client that keeps its icon started");
	check(named.start_client("CANVAS_ICON_CLIENT", {"--title=named", "--app-id=iconnamed",
		"--icon-name=wc-test-icon"}), "the client with a name started");
	check(plain.start_client("CANVAS_ICON_CLIENT", {"--title=plain", "--app-id=iconplain"}),
		"the client with no icon started");
	check(fifo.start_client("CANVAS_ICON_CLIENT", {"--title=fifo", "--app-id=" + fifo_path,
		"--icon-name=" + fifo_path}), "the client that names a FIFO started");
	check(dots.start_client("CANVAS_ICON_CLIENT", {"--title=dots", "--app-id=../../outside",
		"--icon-name=../../outside"}), "the client that names a path out of the theme started");
	check(themed.start_client("CANVAS_ICON_CLIENT", {"--title=theme", "--app-id=icontheme",
		"--icon-name=wc-theme"}), "the client that names a theme icon started");
	check(xrgb.start_client("CANVAS_ICON_CLIENT", {"--title=xrgb", "--app-id=iconxrgb",
		"--icon-xrgb=32:1:22cc22"}), "the client with an XRGB buffer started");
	check(unmapper.start_client("CANVAS_ICON_CLIENT", {"--title=unmapper", "--app-id=iconunmapper",
		"--icon-buffer=32:1:cc22cc"}), "the client that will unmap without closing started");
	return after(300);
}

// The sizes the compositor told the client with four buffers, in the order it told them; none
// until its line is whole.
std::vector<int> told_sizes() {
	std::string_view said = buffers.said();
	std::vector<int> sizes;
	std::size_t at = said.find("SIZES");
	std::size_t end_of_line = at == std::string_view::npos ? at : said.find('\n', at);
	if (end_of_line == std::string_view::npos) {
		return sizes;
	}
	std::string_view rest = said.substr(at + 5, end_of_line - at - 5);
	for (std::size_t start; (start = rest.find_first_not_of(' ')) != std::string_view::npos;) {
		rest.remove_prefix(start);
		int size = 0;
		auto [stop, error] = std::from_chars(rest.data(), rest.data() + rest.size(), size);
		if (error != std::errc{}) {
			break;
		}
		sizes.push_back(size);
		rest.remove_prefix(static_cast<std::size_t>(stop - rest.data()));
	}
	return sizes;
}

// Whether a size the compositor told is a drawn icon of `drawn` px, which solid pixels at the
// edge of a scaled icon can make a pixel or two short.
bool told_near(int drawn) {
	for (int size : told_sizes()) {
		if (size >= drawn && size <= drawn + 2) {
			return true;
		}
	}
	return false;
}

// The sizes the compositor draws a window's icon at: the switcher's and the app bar's, each at
// one and two times the scale. The bar scenario holds the app bar's to what it draws.
Result compositor_tells_its_sizes() {
	if (auto wait = wait_for(all_windows_mapped() && !told_sizes().empty())) {
		return *wait;
	}
	std::vector<int> expected;
	for (int scale : {1, 2}) {
		expected.push_back(config::switcher_icon * scale);
		expected.push_back(config::app_bar_icon * scale);
	}
	std::vector<int> told = told_sizes();
	std::ranges::sort(expected);
	std::ranges::sort(told);
	check(told == expected, std::format("the sizes told are the switcher's and the app bar's, at "
		"scales 1 and 2 ({} told, {} drawn)", told.size(), expected.size()));
	check(!buffers.said_line("NO ICON MANAGER"), "the icon manager is offered to a client");
	check(all_windows_mapped(), "the ten windows mapped");
	return after(300);
}

Result window_list_names_the_icons() {
	if (auto wait = wait_for(all_files_written())) {
		return *wait;
	}
	act_when(true, [] { run_msg("state", "", "list-first"); });
	if (auto wait = wait_for(command_done("list-first"))) {
		return *wait;
	}
	std::string answer = command_out("list-first");
	Listed buf = listed(answer, "buf"), closing = listed(answer, "closer");
	Listed keeping = listed(answer, "keeper"), name = listed(answer, "named"), none = listed(answer, "plain");
	check(buf.found && buf.has_icon && buf.name.empty() && !buf.file.empty(),
		"a window that gave buffers lists a file and no name");
	buffers_id = buf.id;
	buffers_file = buf.file;
	closer_file = closing.file;
	keeper_file = keeping.file;
	Listed opaque = listed(answer, "xrgb"), unmapping = listed(answer, "unmapper");
	xrgb_file = opaque.file;
	unmapper_file = unmapping.file;
	check(name.found && name.has_icon && name.name == "wc-test-icon" && name.file.empty(),
		"a window that gave a name lists the name and no file");
	check(none.found && none.has_member && !none.has_icon,
		"a window that gave no icon lists a null icon");
	for (const char *title : {"fifo", "dots"}) {
		Listed path = listed(answer, title);
		check(path.found && path.has_member && !path.has_icon,
			std::format("a window whose icon name is a path lists a null icon ({})", title));
	}
	Listed theme = listed(answer, "theme");
	check(theme.found && theme.has_icon && theme.name == "wc-theme" && theme.file.empty(),
		"a window that names a theme icon still lists the name");
	check(buffers_file.starts_with(runtime_icons()),
		std::format("the file is in the icon folder ({})", buffers_file));
	check(buffers_file.find(std::format("/{}-", buffers_id)) != std::string::npos,
		std::format("the file is named by the window's id ({} in {})", buffers_id, buffers_file));
	check(buffers_file.ends_with(".png"), "the file is a PNG");
	check(file_exists(buffers_file) && file_exists(keeper_file),
		"the files the list names are on the disk");
	return after(0);
}

Result file_holds_the_largest_buffer() {
	std::optional<Image> png = Image::read(buffers_file);
	check(png.has_value(), "the file reads as a PNG");
	if (png.has_value()) {
		check(png->width() == 48 && png->height() == 48,
			std::format("it is the largest of the four buffers, 48 x 48 ({} x {})", png->width(),
				png->height()));
		check(same_colour(png->pixel(24, 24), yellow) && same_colour(png->pixel(2, 45), yellow),
			"and holds its pixels");
	}
	std::optional<Image> second = Image::read(keeper_file);
	check(second.has_value() && same_colour(second->pixel(16, 16), cyan),
		"another window's file holds its own icon");
	check(!closer_file.empty() && closer_file != keeper_file && closer_file != buffers_file,
		"each window has a file of its own");
	struct stat folder{};
	check(stat(std::filesystem::path(buffers_file).parent_path().c_str(), &folder) == 0
			&& (folder.st_mode & 07777) == 0700,
		"the folder the files are in is private to the user");
	// XRGB8888 leaves the alpha byte unused: the file's pixels are opaque all the same.
	std::optional<Image> opaque = Image::read(xrgb_file);
	check(opaque.has_value() && same_colour(opaque->pixel(16, 16), green)
			&& opaque->pixel(16, 16) >> 24 == 0xff && opaque->pixel(0, 31) >> 24 == 0xff,
		"an XRGB buffer's file is opaque");
	unmapper_view = titled("unmapper");
	check(unmapper_view != nullptr && file_exists(unmapper_file),
		"the window that will unmap has its file");
	return after(0);
}

Result switcher_opens() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	order = server->focus.cycle_order();
	key(KEY_LEFTALT, true);
	tap(KEY_TAB);
	return after(400);
}

// The icon drawn in `colour` in `view`'s tile of `screen`: its side in device pixels (the ringing
// at the edge of a scaled one counted in) is the switcher's icon times the output's scale, and a
// size the compositor told the client to send.
void check_drawn_at_scale(const Image &screen, const View *view, uint32_t colour, int scale) {
	auto [x, y] = icon_middle(view);
	int drawn = screen.run_through(x, y, colour, true, 16);
	int expected = config::switcher_icon * scale;
	check(drawn >= expected - 1 && drawn <= expected,
		std::format("the icon is drawn {} px wide at scale {}, the switcher's {}", drawn, scale,
			expected));
	check(told_near(drawn), "and that is a size the compositor told the client");
}

Result switcher_draws_the_nearest_buffer() {
	auto [x, y] = icon_middle(titled("buf"));
	if (auto wait = shot_until("switcher-icons", [x, y](const Image &screen) {
			return x >= 0 && same_colour(screen.pixel(x, y), red); })) {
		return *wait;
	}
	check(server->switcher.active() && server->switcher.shown(), "the switcher shows");
	std::optional<Image> screen = read_shot("switcher-icons");
	check(screen.has_value(), "the screenshot was taken");
	if (!screen.has_value() || x < 0) {
		return after(0);
	}
	check(same_colour(screen->pixel(x, y), red),
		"of buffers of 40, 16, 48 and 28 px the 16 px one is nearest a 20 px icon, and is drawn");
	check_drawn_at_scale(*screen, titled("buf"), red, 1);
	auto [closer_x, closer_y] = icon_middle(titled("closer"));
	auto [keeper_x, keeper_y] = icon_middle(titled("keeper"));
	check(same_colour(screen->pixel(closer_x, closer_y), violet)
			&& same_colour(screen->pixel(keeper_x, keeper_y), cyan),
		"each tile draws its own window's icon");
	return after(0);
}

// A path as an icon name or an app id is no icon: the FIFO did not stall the draw that
// came before, and the file a `../` name reaches is not drawn, where a theme name is.
Result switcher_draws_names_only() {
	std::optional<Image> screen = read_shot("switcher-icons");
	check(screen.has_value(), "the screenshot is there");
	if (!screen.has_value()) {
		return after(0);
	}
	auto [theme_x, theme_y] = icon_middle(titled("theme"));
	auto [dots_x, dots_y] = icon_middle(titled("dots"));
	auto [fifo_x, fifo_y] = icon_middle(titled("fifo"));
	check(theme_x >= 0 && same_colour(screen->pixel(theme_x, theme_y), orange),
		"a theme icon name is drawn from the theme");
	check(dots_x >= 0 && !same_colour(screen->pixel(dots_x, dots_y), outside),
		"a name climbing out of the theme draws nothing of what it reaches");
	check(fifo_x >= 0 && !same_colour(screen->pixel(fifo_x, fifo_y), outside),
		"a FIFO's path draws nothing");
	return after(0);
}

// The output is set to twice the scale with the window with the buffers in front: a 640 x 360
// output shows two tiles, and that window's is one of them. The switcher opens afresh on it.
Result switcher_closes_for_a_doubled_output() {
	key(KEY_LEFTALT, false);
	return after(300);
}

Result output_is_doubled() {
	set_output_scale(output(), 2);
	View *buf = titled("buf");
	check(buf != nullptr, "the window with the buffers is there");
	if (buf != nullptr) {
		buf->activate();
	}
	return after(400);
}

Result switcher_opens_at_two_times() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	order = server->focus.cycle_order();
	key(KEY_LEFTALT, true);
	tap(KEY_TAB);
	return after(400);
}

// Of buffers of 40, 16, 48 and 28 px the 40 px one is the nearest a 40 px icon, drawn as it is.
Result switcher_draws_the_nearest_buffer_at_two_times() {
	auto [x, y] = icon_middle(titled("buf"));
	if (auto wait = shot_until("switcher-icons-doubled", [x, y](const Image &screen) {
			return x >= 0 && same_colour(screen.pixel(x, y), green); })) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("switcher-icons-doubled");
	check(output().wlr->scale == 2.0f, "the output is at twice the scale");
	check(screen.has_value() && x >= 0 && same_colour(screen->pixel(x, y), green),
		"at twice the scale the 40 px buffer is the nearest, and is drawn");
	if (screen.has_value() && x >= 0) {
		check_drawn_at_scale(*screen, titled("buf"), green, 2);
	}
	key(KEY_LEFTALT, false);
	return after(300);
}

Result output_is_back_at_one() {
	set_output_scale(output(), 1);
	return after(400);
}

Result icon_is_replaced() {
	act_when(true, [] { buffers.signal(SIGUSR1); });
	View *buf = titled("buf");
	if (auto wait = wait_for(buf != nullptr && !buf->icon.file().empty() && buf->icon.file() != buffers_file)) {
		return *wait;
	}
	act_when(true, [] { run_msg("state", "", "list-replaced"); });
	if (auto wait = wait_for(command_done("list-replaced"))) {
		return *wait;
	}
	Listed now = listed(command_out("list-replaced"), "buf");
	replaced_file = now.file;
	check(now.has_icon && !now.file.empty() && now.file != buffers_file,
		"the window list names a new file for the new icon");
	check(!file_exists(buffers_file), "the old file is gone");
	std::optional<Image> png = Image::read(replaced_file);
	check(png.has_value() && png->width() == 24 && same_colour(png->pixel(12, 12), blue),
		"the new file holds the new buffer");
	return after(0);
}

Result open_switcher_draws_it_again() {
	auto [x, y] = icon_middle(titled("buf"));
	if (auto wait = shot_until("switcher-replaced", [x, y](const Image &screen) {
			return x >= 0 && same_colour(screen.pixel(x, y), blue); })) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("switcher-replaced");
	check(screen.has_value() && x >= 0 && same_colour(screen->pixel(x, y), blue),
		"a switcher that is open draws the new icon");
	key(KEY_LEFTALT, false);
	return after(300);
}

Result unset_icon_removes_its_file() {
	act_when(true, [] { closer.signal(SIGUSR2); });
	View *view = titled("closer");
	if (auto wait = wait_for(view != nullptr && view->icon.file().empty())) {
		return *wait;
	}
	act_when(true, [] { run_msg("state", "", "list-unset"); });
	if (auto wait = wait_for(command_done("list-unset"))) {
		return *wait;
	}
	Listed now = listed(command_out("list-unset"), "closer");
	check(now.found && now.has_member && !now.has_icon, "an unset icon is null in the window list");
	check(!file_exists(closer_file), "and its file is gone");
	return after(0);
}

// The window unmaps and keeps its toplevel, its client still running: it has no icon any more,
// nor a file. Found by the pointer taken while mapped, as an unmapped toplevel has no title.
Result unmap_drops_the_icon_and_its_file() {
	act_when(true, [] { unmapper.signal(SIGHUP); });
	if (auto wait = wait_for(unmapper_view == nullptr || !unmapper_view->mapped)) {
		return *wait;
	}
	check(unmapper_view != nullptr && unmapper_view->icon.get() == nullptr
			&& unmapper_view->icon.file().empty(),
		"a window that unmapped has no icon");
	check(!file_exists(unmapper_file), "and its file is gone");
	return after(0);
}

Result closing_removes_the_file() {
	act_when(true, [] { buffers.signal(SIGTERM); });
	if (auto wait = wait_for(titled("buf") == nullptr)) {
		return *wait;
	}
	check(!file_exists(replaced_file), "a window that closed took its file with it");
	check(file_exists(keeper_file), "the windows that stay keep theirs");
	return after(0);
}

} // namespace

int main() {
	if (!begin("toplevelicon", {"WAYLAND_CANVAS_BIN", "CANVAS_ICON_CLIENT"})) {
		return 2;
	}
	make_world();
	Options options;
	options.start_bar = false;
	int status = run(options, {
		{"clients start", clients_start, true},
		{"compositor tells its sizes", compositor_tells_its_sizes, true},
		{"window list names the icons", window_list_names_the_icons},
		{"file holds the largest buffer", file_holds_the_largest_buffer},
		{"switcher opens", switcher_opens},
		{"switcher draws the nearest buffer", switcher_draws_the_nearest_buffer},
		{"switcher draws names only", switcher_draws_names_only},
		{"switcher closes for a doubled output", switcher_closes_for_a_doubled_output},
		{"output is doubled", output_is_doubled},
		{"switcher opens at two times", switcher_opens_at_two_times},
		{"switcher draws the nearest buffer at two times",
			switcher_draws_the_nearest_buffer_at_two_times},
		{"output is back at one", output_is_back_at_one},
		{"switcher opens again", switcher_opens},
		{"icon is replaced", icon_is_replaced},
		{"open switcher draws it again", open_switcher_draws_it_again},
		{"unset icon removes its file", unset_icon_removes_its_file},
		{"unmap drops the icon and its file", unmap_drops_the_icon_and_its_file},
		{"closing removes the file", closing_removes_the_file},
	});
	std::filesystem::path folder = std::filesystem::path(keeper_file).parent_path();
	check(!keeper_file.empty() && !std::filesystem::exists(keeper_file),
		"the files that were left are gone when the run ends");
	check(!folder.empty() && !std::filesystem::exists(folder), "and so is the folder");
	return status != 0 || failures() != 0;
}
