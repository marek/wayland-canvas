#include "apps/shot_taker.h"

#include <fcntl.h>
#include <unistd.h>

#include <glib.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <string>
#include <thread>
#include <vector>

#include "apps/capture_files.h"
#include "apps/capture_geometry.h"
#include "apps/clipboard_image.h"
#include "apps/shot_thumbnail.h"
#include "core/fs.h"
#include "core/server.h"
#include "platform/output.h"
#include "render/capture.h"

namespace {

cairo_status_t png_collect(void *closure, const unsigned char *data, unsigned length) {
	auto *out = static_cast<std::vector<std::uint8_t> *>(closure);
	out->insert(out->end(), data, data + length);
	return CAIRO_STATUS_SUCCESS;
}

} // namespace

// One shot on its way out. The worker owns `surface`, `png` and the file
// until it has written the byte that wakes the loop; the loop touches them
// again only after joining it. `output` is compared, never dereferenced,
// before the output is used again.
struct ShotTaker::Job {
	~Job() {
		if (thread.joinable()) {
			thread.join();
		}
		source.reset();
		for (int fd : done) {
			if (fd >= 0) {
				close(fd);
			}
		}
	}

	ShotTaker *taker = nullptr;
	CairoSurfacePtr surface;
	Output *output = nullptr;
	std::string dir;
	std::string path; // empty: the clipboard
	std::vector<std::uint8_t> png;
	bool ok = false;
	int done[2] = {-1, -1}; // the worker writes one byte to [1], the loop reads [0]
	EventSourcePtr source;
	std::thread thread;
};

ShotTaker::ShotTaker(Server &server, ClipboardImage &clipboard, ShotThumbnail &thumbnail)
	: server_(server), clipboard_(clipboard), thumbnail_(thumbnail) {
}

ShotTaker::~ShotTaker() = default;

void ShotTaker::take_shot(Output &output, const std::optional<wlr_box> &area, View *view,
		const CaptureOptions &options) {
	wlr_box whole{0, 0, output.width, output.height};
	wlr_box target = area.value_or(whole);
	CairoSurfacePtr surface = view != nullptr
		? capture_view(*view, output.wlr->scale)
		: capture_output(output, target);
	if (surface == nullptr) {
		server_.hint.set("The screenshot failed");
		return;
	}
	// The cursor, composited in only when it sat inside what was captured.
	wlr_box on_screen = view != nullptr ? frame_on_output(output, *view) : target;
	if (options.show_pointer) {
		composite_cursor(output, surface.get(), on_screen);
	}
	auto job = std::make_unique<Job>();
	job->taker = this;
	job->surface = std::move(surface);
	job->output = &output;
	if (!options.clipboard) {
		job->dir = user_dir(G_USER_DIRECTORY_PICTURES, "Pictures") + "/Screenshots";
		fs::mkdir_p(job->dir);
		job->path = std::format("{}/Screenshot {}.png", job->dir, timestamp());
		// Never overwrite a file, nor the path of a shot still being written.
		auto taken = [&](const std::string &path) {
			return access(path.c_str(), F_OK) == 0
				|| std::ranges::any_of(jobs_, [&](const std::unique_ptr<Job> &other) {
					return other->path == path;
				});
		};
		for (int n = 2; taken(job->path); n++) {
			job->path = std::format("{}/Screenshot {} {}.png", job->dir, timestamp(), n);
		}
	}
	if (pipe2(job->done, O_CLOEXEC | O_NONBLOCK) != 0) {
		server_.hint.set("The screenshot failed");
		return;
	}
	Job *raw = job.get();
	job->source.reset(wl_event_loop_add_fd(server_.loop, job->done[0], WL_EVENT_READABLE,
		[](int, std::uint32_t, void *data) {
			auto *job = static_cast<Job *>(data);
			job->taker->finish(*job);
			return 0;
		}, raw));
	job->thread = std::thread([raw] {
		if (raw->path.empty()) {
			cairo_surface_write_to_png_stream(raw->surface.get(), png_collect, &raw->png);
			raw->ok = true;
		} else {
			raw->ok = cairo_surface_write_to_png(raw->surface.get(), raw->path.c_str())
				== CAIRO_STATUS_SUCCESS;
		}
		char done = 1;
		ssize_t written = write(raw->done[1], &done, 1);
		(void)written; // a full pipe cannot happen: one byte, once
	});
	jobs_.push_back(std::move(job));
}

// The worker is done: what the user sees follows, in the order it always
// has - the thumbnail, then the hint; the clipboard, then the hint.
void ShotTaker::finish(Job &job) {
	job.thread.join();
	if (job.path.empty()) {
		clipboard_.copy(std::move(job.png));
		server_.hint.set("Screenshot copied to the clipboard");
	} else if (!job.ok) {
		server_.hint.set("The screenshot could not be saved");
	} else {
		bool output_there = std::ranges::any_of(server_.outputs,
			[&](const std::unique_ptr<Output> &output) { return output.get() == job.output; });
		if (output_there) {
			thumbnail_.show(job.path, *job.output, job.surface.get());
		}
		server_.hint.set("Screenshot saved to " + job.dir);
	}
	std::erase_if(jobs_, [&](const std::unique_ptr<Job> &other) { return other.get() == &job; });
}

// Draws the cursor image onto the shot, at the place the pointer had on
// screen, when the pointer was over this output and inside `on_screen`.
void ShotTaker::composite_cursor(Output &output, cairo_surface_t *shot,
		const wlr_box &on_screen) {
	double ox = server_.cursor->x - output.lx;
	double oy = server_.cursor->y - output.ly;
	if (!wlr_box_contains_point(&on_screen, ox, oy)) {
		return;
	}
	float scale = output.wlr->scale;
	wlr_xcursor *cursor = wlr_xcursor_manager_get_xcursor(server_.xcursor_mgr,
		"default", scale);
	if (cursor == nullptr || cursor->image_count == 0) {
		return;
	}
	wlr_xcursor_image *image = cursor->images[0];
	cairo_surface_t *pixels = cairo_image_surface_create_for_data(image->buffer,
		CAIRO_FORMAT_ARGB32, static_cast<int>(image->width),
		static_cast<int>(image->height), static_cast<int>(image->width) * 4);
	CairoSurfacePtr hold{pixels};
	CairoPtr cr{cairo_create(shot)};
	cairo_set_source_surface(cr.get(), pixels,
		(ox - on_screen.x) * scale - image->hotspot_x,
		(oy - on_screen.y) * scale - image->hotspot_y);
	cairo_paint(cr.get());
}
