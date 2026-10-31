#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include "remote/mac/classification.h"
#include "remote/mac/window_list.h"
#include "remote/pixel_journal.h"
#include "remote/pointer_mapper.h"
#include "remote/rfb/client.h"

// Each remote window's own picture, cut out of the screen RFB sends (docs/intents/apps/remote-desktops.md,
// Windows one by one). Nothing here links wlroots.
namespace remote {

// The buffer scale the main display is drawn at in `screen`, the number of the picture's pixels to
// a point of the display, from 1 to `mac::max_display_scale`: the picture's size over the
// display's size in points, never the density the display says it has, as the picture may be in
// points. A list is why not when it has no display, or when its main display is not that many
// times the picture's size, in both directions and within a pixel: the picture holds something
// else, a second display beside the first for one.
std::expected<int, std::string> picture_scale(const mac::WindowList &list, const rfb::Framebuffer &screen);

// One surface's picture: a window, the menu bar or a popup.
struct WindowImage {
	// Where it lies in the screen, in the screen's pixels.
	PixelArea area;
	// The buffer scale it is drawn at: `picture_scale`, which makes a window one to one on a
	// screen of the density the picture has.
	int scale = 1;
	// The size of the screen it lies in, in the screen's pixels.
	int screen_width = 0;
	int screen_height = 0;
	// XRGB8888, `area.width` x `area.height`, row-major with no padding.
	std::vector<std::uint32_t> pixels;
};

// What changed in one window's image.
struct WindowChange {
	// The Mac's window id; the menu bar's own id for the menu bar.
	std::int64_t window = 0;
	// The image is new, or was started again at another size or scale: the window is shown whole
	// at the image's size.
	bool fresh = false;
	// In the image's own pixels; the whole image when it is fresh.
	std::vector<PixelArea> damage;
};

// Cuts each window out of the screen at its bounds, and keeps what each window last showed.
//
// - The screen is the main display's: the framebuffer's top left is the display's, and it is
//   drawn at the scale `picture_scale` gives. A window lies in it at its bounds less the
//   display's origin, times that scale. A list `picture_scale` refuses cuts nothing.
// - A window wholly on another display is left out and has no image, as what an RFB 3.8 client
//   gets of a second display is not measured yet. A window that hangs over the main display's
//   edge is cut to the part on it.
// - Which surfaces have an image is the classification's: the windows, the menu bar as one image
//   of its strip, and the popups.
// - A window the Mac has off its screen (`Classification::hidden`) keeps the picture it last had,
//   with none of it showing: no update reaches it, and what the screen drew of it while the list
//   was catching up is taken back. A window that was never on screen has no picture to keep. It
//   is a window again when the list shows it on screen, read as a window that was uncovered.
// - A surface shows where nothing covers it: its bounds less every on-screen window in front of
//   it by the latest list, front to back as the list gives them. The menu bar's own windows do
//   not hide each other.
// - An update copies the damaged pixels that are visible into the image, and reports the window's
//   own damage. A covered part keeps its last pixels, and is black while it has had none.
// - The screen runs ahead of the list: the Mac draws a change at once and the list says what
//   changed a moment later, up to `list_lag`. So a new list is read against the updates of the
//   last moments. What it hides of a window was written into that window's image by the updates,
//   under the old list, and is put back from the journal (`PixelJournal`). What it shows of a
//   window that an update touched, it copies from the screen as it is. A list that comes before the
//   screen's change finds no such update and copies nothing for a window it keeps: the next
//   update shows what it shows.
// - A window whose size or scale changes starts a fresh image, seeded from what the screen shows
//   of its visible part. A window that only moves keeps its image, and is read against the
//   updates of the last moments from where it is now. A screen of another size starts every image
//   afresh, a hidden window's picture excepted.
class WindowCut {
public:
	// The latest window list and its classification, with the screen as it is now: the windows
	// whose image began, whole, and those a list that came after the screen's change changed.
	// Windows the list no longer has lose theirs.
	std::vector<WindowChange> arrange(const mac::WindowList &list, const mac::Classification &classes,
		const rfb::Framebuffer &screen, Instant now);

	// One FramebufferUpdate, applied to `screen` already: for each window it changed, the damage
	// that shows in it. `damage` is in the screen's pixels.
	std::vector<WindowChange> update(const rfb::Framebuffer &screen, std::span<const rfb::Rect> damage,
		Instant now);

	// The image of the window, null for one that has none.
	const WindowImage *image(std::int64_t window) const;

private:
	struct Surface {
		std::int64_t id = 0;
		WindowImage image;
		// The pixels of the image that show on the Mac's screen, in the image's own pixels.
		std::vector<PixelArea> visible;
		// What the updates of the last moments wrote over in the image
		PixelJournal journal;
		// The Mac has the window off its screen: the image is the last it had.
		bool hidden = false;
	};

	// What an update changed of the screen, when.
	struct Damaged {
		Instant at;
		std::vector<PixelArea> areas;
	};

	std::vector<WindowChange> rebuild(const rfb::Framebuffer &screen, Instant now);
	// Drops the updates older than `list_lag`.
	void forget_old(Instant now);
	// Reads the surface, whose place the new list has given, against the updates of the last moments.
	std::vector<PixelArea> reread(const Surface &before, Surface &surface, const rfb::Framebuffer &screen,
		std::span<const PixelArea> recent, Instant now);

	mac::WindowList list_;
	mac::Classification classes_;
	int screen_width_ = 0;
	int screen_height_ = 0;
	std::vector<Surface> surfaces_;
	// The updates of the last `list_lag`, oldest first
	std::deque<Damaged> recent_;
};

} // namespace remote
