#pragma once

#include <cairo.h>

#include <memory>
#include <optional>
#include <vector>

#include "apps/capture_options.h"
#include "core/wlr.h"

class ClipboardImage;
class Output;
class Server;
class ShotThumbnail;
class View;

// Takes a shot through the shared offscreen captures (render/capture.h) and
// sends it where the options say: the clipboard, or a file in the Pictures
// dir that the thumbnail then shows. The PNG is encoded and written on a
// worker thread, so a full-size shot never holds up the loop's animation;
// the result comes back through an fd the loop watches.
class ShotTaker {
public:
	ShotTaker(Server &server, ClipboardImage &clipboard, ShotThumbnail &thumbnail);
	~ShotTaker();
	ShotTaker(const ShotTaker &) = delete;
	ShotTaker &operator=(const ShotTaker &) = delete;

	// A shot of `view`, else of `area` of `output` (output-local logical px;
	// the whole output when empty); tells the user how it went.
	void take_shot(Output &output, const std::optional<wlr_box> &area, View *view,
		const CaptureOptions &options);

	// Shots whose PNG is still being encoded or written.
	int pending() const { return static_cast<int>(jobs_.size()); }

private:
	struct Job;
	void finish(Job &job);
	void composite_cursor(Output &output, cairo_surface_t *shot, const wlr_box &on_screen);

	Server &server_;
	ClipboardImage &clipboard_;
	ShotThumbnail &thumbnail_;
	std::vector<std::unique_ptr<Job>> jobs_;
};
