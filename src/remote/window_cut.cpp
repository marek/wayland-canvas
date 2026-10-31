#include "remote/window_cut.h"

#include <algorithm>
#include <cmath>
#include <expected>
#include <format>
#include <optional>
#include <string>

#include "remote/pixel_regions.h"

namespace remote {

namespace {

const mac::Display *main_display(const mac::WindowList &list) {
	const auto found = std::ranges::find(list.displays, true, &mac::Display::main);
	return found != list.displays.end() ? &*found : nullptr;
}

// The Mac's global space in points, read as the pixels of the screen: the main display's top left
// is the screen's, and `scale` pixels are a point.
class Space {
public:
	Space(const mac::Display &main, const rfb::Framebuffer &screen, int scale)
		: left_(main.bounds.x), top_(main.bounds.y), scale_(scale),
		  main_(overlap(box(main.bounds), {0, 0, screen.width, screen.height})) {}

	int scale() const { return scale_; }

	// The part of the screen that is the main display's.
	const PixelArea &main() const { return main_; }

	// Where `bounds` lie, which may be beyond the screen.
	PixelArea box(const mac::Rect &bounds) const {
		const int x = edge(bounds.x, left_);
		const int y = edge(bounds.y, top_);
		return {x, y, edge(bounds.right(), left_) - x, edge(bounds.bottom(), top_) - y};
	}

private:
	int edge(double points, double origin) const {
		return static_cast<int>(std::lround((points - origin) * scale_));
	}

	double left_;
	double top_;
	int scale_;
	PixelArea main_;
};

// What gets an image: one window, a popup, or the windows that form the menu bar's strip, as
// indexes in the list.
struct Target {
	std::int64_t id = 0;
	std::vector<std::size_t> members;
};

std::vector<Target> targets_of(const mac::WindowList &list, const mac::Classification &classes) {
	std::vector<Target> targets;
	const auto add = [&](std::int64_t id, std::vector<std::size_t> members) {
		std::erase_if(members, [&](std::size_t index) { return index >= list.windows.size(); });
		if (members.empty() || std::ranges::contains(targets, id, &Target::id)) {
			return;
		}
		targets.push_back({id, std::move(members)});
	};
	for (const std::size_t index : classes.windows) {
		if (index < list.windows.size()) {
			add(list.windows[index].id, {index});
		}
	}
	if (classes.menu_bar.has_value()) {
		add(classes.menu_bar->id, classes.menu_bar->windows);
	}
	for (const mac::Popup &popup : classes.popups) {
		if (popup.window < list.windows.size()) {
			add(list.windows[popup.window].id, {popup.window});
		}
	}
	return targets;
}

PixelArea bounding(const PixelArea &a, const PixelArea &b) {
	const int left = std::min(a.x, b.x);
	const int top = std::min(a.y, b.y);
	return {left, top, std::max(a.x + a.width, b.x + b.width) - left,
		std::max(a.y + a.height, b.y + b.height) - top};
}

// Where a surface lies in the screen, and which of its pixels show.
struct Shape {
	PixelArea area;
	// In the surface's own pixels.
	std::vector<PixelArea> visible;
};

// `boxes` are the places of the list's windows. A member is hidden by every on-screen window listed
// in front of it that is not a member too.
std::optional<Shape> shape_of(const Target &target, const mac::WindowList &list,
	std::span<const PixelArea> boxes, const Space &space) {
	PixelArea area;
	std::vector<PixelArea> shown;
	std::vector<PixelArea> in_front;
	for (const std::size_t member : target.members) {
		const PixelArea cut = overlap(boxes[member], space.main());
		if (cut.empty()) {
			continue;
		}
		in_front.clear();
		for (std::size_t index = 0; index < member; index++) {
			if (list.windows[index].onscreen && !std::ranges::contains(target.members, index)) {
				in_front.push_back(boxes[index]);
			}
		}
		const std::vector<PixelArea> uncovered = without(cut, in_front);
		shown.insert(shown.end(), uncovered.begin(), uncovered.end());
		area = area.empty() ? cut : bounding(area, cut);
	}
	if (area.empty()) {
		return std::nullopt;
	}
	return Shape{area, moved(united(shown), -area.x, -area.y)};
}

// Copies `pieces`, in the image's own pixels, from the screen into the image.
void copy_pieces(const rfb::Framebuffer &screen, WindowImage &image, std::span<const PixelArea> pieces) {
	const auto columns = static_cast<std::size_t>(screen.width);
	if (screen.pixels.size() < columns * static_cast<std::size_t>(screen.height)) {
		return;
	}
	const auto stride = static_cast<std::size_t>(image.area.width);
	for (const PixelArea &piece : pieces) {
		for (int row = piece.y; row < piece.y + piece.height; row++) {
			const std::size_t from = static_cast<std::size_t>(image.area.y + row) * columns
				+ static_cast<std::size_t>(image.area.x + piece.x);
			const std::size_t to = static_cast<std::size_t>(row) * stride + static_cast<std::size_t>(piece.x);
			std::copy_n(screen.pixels.begin() + static_cast<std::ptrdiff_t>(from), piece.width,
				image.pixels.begin() + static_cast<std::ptrdiff_t>(to));
		}
	}
}

} // namespace

std::expected<int, std::string> picture_scale(const mac::WindowList &list, const rfb::Framebuffer &screen) {
	const mac::Display *main = main_display(list);
	if (main == nullptr) {
		return std::unexpected("it lists no display");
	}
	const mac::Rect &bounds = main->bounds;
	// clamped before it is rounded, so a hostile size is no overflow
	const double ratio = bounds.empty() ? 0 : std::clamp(screen.width / bounds.width, 0.0, mac::max_display_scale + 1);
	const int scale = static_cast<int>(std::lround(ratio));
	const bool fits = scale >= 1 && scale <= mac::max_display_scale
		&& std::abs(screen.width - scale * bounds.width) <= 1 && std::abs(screen.height - scale * bounds.height) <= 1;
	if (!fits) {
		return std::unexpected(std::format("its main display of {} x {} points is not the screen's {} x {} pixels at any whole scale",
			bounds.width, bounds.height, screen.width, screen.height));
	}
	return scale;
}

std::vector<WindowChange> WindowCut::arrange(const mac::WindowList &list,
	const mac::Classification &classes, const rfb::Framebuffer &screen, Instant now) {
	list_ = list;
	classes_ = classes;
	return rebuild(screen, now);
}

// The surface took the image and the journal `before` had. A window that moved is read whole:
// the updates showed it, as they were applied to the place it had.
std::vector<PixelArea> WindowCut::reread(const Surface &before, Surface &surface, const rfb::Framebuffer &screen,
		std::span<const PixelArea> recent, Instant now) {
	const WindowImage &image = surface.image;
	const bool relocated = before.image.area.x != image.area.x || before.image.area.y != image.area.y;
	const std::vector<PixelArea> hidden = relocated ? before.visible : without(before.visible, surface.visible);
	std::vector<PixelArea> changed = surface.journal.restore(surface.image.pixels, image.area.width,
		image.area.height, hidden, now);
	const std::vector<PixelArea> shown = relocated ? surface.visible : without(surface.visible, before.visible);
	const std::vector<PixelArea> drawn = within(shown, moved(recent, -image.area.x, -image.area.y));
	surface.journal.keep(surface.image.pixels, image.area.width, image.area.height, drawn, now);
	copy_pieces(screen, surface.image, drawn);
	changed.insert(changed.end(), drawn.begin(), drawn.end());
	return united(changed);
}

void WindowCut::forget_old(Instant now) {
	while (!recent_.empty() && now - recent_.front().at >= list_lag) {
		recent_.pop_front();
	}
}

std::vector<WindowChange> WindowCut::rebuild(const rfb::Framebuffer &screen, Instant now) {
	if (screen.width != screen_width_ || screen.height != screen_height_) {
		// a hidden window's picture is not the screen's: it stays what it was
		std::erase_if(surfaces_, [](const Surface &surface) { return !surface.hidden; });
		recent_.clear();
	}
	screen_width_ = screen.width;
	screen_height_ = screen.height;
	forget_old(now);
	std::vector<PixelArea> recent;
	for (const Damaged &damaged : recent_) {
		recent.insert(recent.end(), damaged.areas.begin(), damaged.areas.end());
	}
	recent = united(recent);
	std::vector<WindowChange> changes;
	std::vector<Surface> arranged;
	if (const std::expected<int, std::string> scale = picture_scale(list_, screen); scale) {
		const Space space(*main_display(list_), screen, *scale);
		std::vector<PixelArea> boxes;
		boxes.reserve(list_.windows.size());
		for (const mac::Window &window : list_.windows) {
			boxes.push_back(space.box(window.bounds));
		}
		for (const Target &target : targets_of(list_, classes_)) {
			const std::optional<Shape> shape = shape_of(target, list_, boxes, space);
			if (!shape) {
				continue;
			}
			const PixelArea &area = shape->area;
			Surface surface{.id = target.id, .image = {.area = area, .scale = space.scale(),
					.screen_width = screen.width, .screen_height = screen.height, .pixels = {}},
				.visible = shape->visible, .journal = {}};
			const auto before = std::ranges::find(surfaces_, target.id, &Surface::id);
			if (before != surfaces_.end() && before->image.area.width == area.width
				&& before->image.area.height == area.height && before->image.scale == space.scale()) {
				surface.image.pixels = std::move(before->image.pixels);
				surface.journal = std::move(before->journal);
				if (std::vector<PixelArea> read = reread(*before, surface, screen, recent, now); !read.empty()) {
					changes.push_back({target.id, false, std::move(read)});
				}
			} else {
				const auto count = static_cast<std::size_t>(area.width) * static_cast<std::size_t>(area.height);
				surface.image.pixels.assign(count, 0);
				copy_pieces(screen, surface.image, surface.visible);
				changes.push_back({target.id, true, {{0, 0, area.width, area.height}}});
			}
			arranged.push_back(std::move(surface));
		}
	}
	for (const std::size_t index : classes_.hidden) {
		if (index >= list_.windows.size()) {
			continue;
		}
		const std::int64_t id = list_.windows[index].id;
		const auto before = std::ranges::find(surfaces_, id, &Surface::id);
		if (before == surfaces_.end() || std::ranges::contains(arranged, id, &Surface::id)) {
			continue;
		}
		// where it lay is where it was, whatever the list says of it now
		Surface surface{.id = id, .image = {.area = before->image.area, .scale = before->image.scale,
				.screen_width = before->image.screen_width, .screen_height = before->image.screen_height,
				.pixels = std::move(before->image.pixels)},
			.visible = {}, .journal = std::move(before->journal), .hidden = true};
		if (std::vector<PixelArea> read = reread(*before, surface, screen, recent, now); !read.empty()) {
			changes.push_back({id, false, std::move(read)});
		}
		arranged.push_back(std::move(surface));
	}
	surfaces_ = std::move(arranged);
	return changes;
}

std::vector<WindowChange> WindowCut::update(const rfb::Framebuffer &screen,
	std::span<const rfb::Rect> damage, Instant now) {
	if (screen.width != screen_width_ || screen.height != screen_height_) {
		return rebuild(screen, now);
	}
	std::vector<PixelArea> areas;
	areas.reserve(damage.size());
	for (const rfb::Rect &rect : damage) {
		areas.push_back({rect.x, rect.y, rect.width, rect.height});
	}
	forget_old(now);
	recent_.push_back({now, areas});
	std::vector<WindowChange> changes;
	for (Surface &surface : surfaces_) {
		std::vector<PixelArea> shared = within(moved(areas, -surface.image.area.x, -surface.image.area.y),
			surface.visible);
		if (shared.empty()) {
			continue;
		}
		surface.journal.keep(surface.image.pixels, surface.image.area.width, surface.image.area.height, shared, now);
		copy_pieces(screen, surface.image, shared);
		changes.push_back({surface.id, false, std::move(shared)});
	}
	return changes;
}

const WindowImage *WindowCut::image(std::int64_t window) const {
	const auto found = std::ranges::find(surfaces_, window, &Surface::id);
	return found != surfaces_.end() ? &found->image : nullptr;
}

} // namespace remote
