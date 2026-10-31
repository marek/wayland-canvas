#include "harness/image.h"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#include "harness/files.h"

namespace harness {

namespace {

pid_t grim_pid = -1;

// Starts grim with `options` and its picture going to the scratch directory
// as <name>.png.
void start_grim(const std::vector<std::string> &options, std::string_view name) {
	std::string path = shot_path(name);
	std::vector<char *> argv{const_cast<char *>("grim")};
	for (const std::string &option : options) {
		argv.push_back(const_cast<char *>(option.c_str()));
	}
	argv.push_back(path.data());
	argv.push_back(nullptr);
	grim_pid = fork();
	if (grim_pid == 0) {
		execvp("grim", argv.data());
		_exit(127);
	}
}

} // namespace

std::string shot_path(std::string_view name) {
	return std::format("{}/{}.png", scratch(), name);
}

void shot(std::string_view name, std::string_view geometry) {
	if (geometry.empty()) {
		start_grim({}, name);
	} else {
		start_grim({"-g", std::string{geometry}}, name);
	}
}

void shot_with_cursor(std::string_view name) {
	start_grim({"-c"}, name);
}

void shot_toplevel(std::string_view name, std::string_view identifier) {
	start_grim({"-T", std::string{identifier}}, name);
}

bool shot_running() {
	if (grim_pid <= 0) {
		return false;
	}
	if (waitpid(grim_pid, nullptr, WNOHANG) == 0) {
		return true;
	}
	grim_pid = -1;
	return false;
}

std::optional<Image> Image::read(const std::string &path) {
	Surface surface(cairo_image_surface_create_from_png(path.c_str()), cairo_surface_destroy);
	if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS) {
		return std::nullopt;
	}
	cairo_surface_flush(surface.get()); // read-only from here on
	return Image(std::move(surface));
}

Image Image::of(cairo_surface_t *surface) {
	cairo_surface_flush(surface); // read-only from here on
	return Image(Surface(cairo_surface_reference(surface), cairo_surface_destroy));
}

void Image::save(std::string_view name) const {
	cairo_surface_write_to_png(surface_.get(), shot_path(name).c_str());
}

int Image::width() const {
	return cairo_image_surface_get_width(surface_.get());
}

int Image::height() const {
	return cairo_image_surface_get_height(surface_.get());
}

uint32_t Image::pixel(int x, int y) const {
	const unsigned char *data = cairo_image_surface_get_data(surface_.get());
	int stride = cairo_image_surface_get_stride(surface_.get());
	return reinterpret_cast<const uint32_t *>(data + y * stride)[x];
}

double Image::share_of(uint32_t argb) const {
	long hits = 0;
	for (int y = 0; y < height(); y++) {
		for (int x = 0; x < width(); x++) {
			if ((pixel(x, y) & 0x00ffffffu) == (argb & 0x00ffffffu)) {
				hits++;
			}
		}
	}
	long pixels = static_cast<long>(width()) * height();
	return pixels > 0 ? static_cast<double>(hits) / static_cast<double>(pixels) : -1;
}

int Image::run_through(int x, int y, uint32_t argb, bool horizontal, int tolerance) const {
	auto matches = [&](int at_x, int at_y) {
		if (at_x < 0 || at_y < 0 || at_x >= width() || at_y >= height()) {
			return false;
		}
		uint32_t found = pixel(at_x, at_y);
		for (int shift : {0, 8, 16}) {
			if (std::abs(static_cast<int>((found >> shift) & 0xff)
					- static_cast<int>((argb >> shift) & 0xff)) > tolerance) {
				return false;
			}
		}
		return true;
	};
	if (!matches(x, y)) {
		return 0;
	}
	int dx = horizontal ? 1 : 0, dy = horizontal ? 0 : 1;
	int run = 1;
	for (int step = 1; matches(x + step * dx, y + step * dy); step++) {
		run++;
	}
	for (int step = 1; matches(x - step * dx, y - step * dy); step++) {
		run++;
	}
	return run;
}

std::array<double, 3> Image::average_rgb() const {
	double sums[3] = {0, 0, 0};
	for (int y = 0; y < height(); y++) {
		for (int x = 0; x < width(); x++) {
			uint32_t p = pixel(x, y);
			sums[0] += (p >> 16) & 0xff;
			sums[1] += (p >> 8) & 0xff;
			sums[2] += p & 0xff;
		}
	}
	double pixels = static_cast<double>(width()) * height();
	if (pixels <= 0) {
		return {0, 0, 0};
	}
	return {sums[0] / pixels / 255.0, sums[1] / pixels / 255.0, sums[2] / pixels / 255.0};
}

long Image::ink_in(wlr_box box) const {
	long ink = 0;
	for (int y = std::max(box.y, 0); y < std::min(box.y + box.height, height()); y++) {
		for (int x = std::max(box.x, 0); x < std::min(box.x + box.width, width()); x++) {
			if ((pixel(x, y) & 0x00ffffffu) != 0) {
				ink++;
			}
		}
	}
	return ink;
}

long Image::differing(const Image &other, const ImageCompare &how) const {
	if (width() != other.width() || height() != other.height()) {
		return -1;
	}
	wlr_box area = how.within.value_or(wlr_box{0, 0, width(), height()});
	long count = 0;
	for (int y = std::max(area.y, 0); y < std::min(area.y + area.height, height()); y++) {
		for (int x = std::max(area.x, 0); x < std::min(area.x + area.width, width()); x++) {
			bool skipped = std::ranges::any_of(how.skip, [&](const wlr_box &s) {
				return x >= s.x && y >= s.y && x < s.x + s.width && y < s.y + s.height;
			});
			if (skipped) {
				continue;
			}
			uint32_t a = pixel(x, y), b = other.pixel(x, y);
			for (int shift : {0, 8, 16}) {
				if (std::abs(static_cast<int>((a >> shift) & 0xff)
						- static_cast<int>((b >> shift) & 0xff)) > how.tolerance) {
					count++;
					break;
				}
			}
		}
	}
	return count;
}

std::optional<Image> read_shot(std::string_view name) {
	return Image::read(shot_path(name));
}

namespace {

std::optional<Result> shot_until_taking(void (*take)(std::string_view), std::string_view name,
		const std::function<bool(const Image &)> &ready, Wait wait, const std::source_location &where) {
	// A shot taken at an earlier poll of this wait is on disk by now: the driver
	// holds the step back until grim has exited.
	if (sequencer().polls_at(where) > 0) {
		std::optional<Image> screen = read_shot(name);
		if (screen.has_value() && ready(*screen)) {
			return std::nullopt;
		}
	}
	std::optional<Result> more = sequencer().wait_for(false, wait, where);
	if (more.has_value()) {
		take(name);
	}
	return more;
}

void take_plain(std::string_view name) {
	shot(name);
}

} // namespace

std::optional<Result> shot_until(std::string_view name,
		const std::function<bool(const Image &)> &ready, Wait wait, std::source_location where) {
	return shot_until_taking(&take_plain, name, ready, wait, where);
}

std::optional<Result> shot_with_cursor_until(std::string_view name,
		const std::function<bool(const Image &)> &ready, Wait wait, std::source_location where) {
	return shot_until_taking(&shot_with_cursor, name, ready, wait, where);
}

} // namespace harness
