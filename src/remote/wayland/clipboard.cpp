#include "remote/wayland/clipboard.h"
#include <algorithm>
#include <array>
#include <fcntl.h>
#include <format>
#include <glib.h>
#include <unistd.h>
#include "core/handle.h"
#include "remote/wayland/display.h"

namespace remote::wl {

namespace {

// The text types, best first.
constexpr std::array<std::string_view, 3> text_mimes = {
	"text/plain;charset=utf-8",
	"UTF8_STRING",
	"text/plain",
};

std::string_view text_mime_of(const std::vector<std::string> &mimes) {
	for (std::string_view wanted : text_mimes) {
		if (std::ranges::find(mimes, wanted) != mimes.end()) {
			return wanted;
		}
	}
	return {};
}

} // namespace

const wl_data_device_listener Clipboard::device_listener = {
	.data_offer = [](void *data, wl_data_device *, wl_data_offer *offer) {
		static_cast<Clipboard *>(data)->new_offer(offer);
	},
	.enter = [](void *data, wl_data_device *, std::uint32_t, wl_surface *, wl_fixed_t, wl_fixed_t,
				wl_data_offer *) {
		static_cast<Clipboard *>(data)->drop_offers();
	},
	.leave = [](void *data, wl_data_device *) {
		static_cast<Clipboard *>(data)->drop_offers();
	},
	.motion = [](void *, wl_data_device *, std::uint32_t, wl_fixed_t, wl_fixed_t) {},
	.drop = [](void *data, wl_data_device *) {
		static_cast<Clipboard *>(data)->drop_offers();
	},
	.selection = [](void *data, wl_data_device *, wl_data_offer *offer) {
		static_cast<Clipboard *>(data)->selection(offer);
	},
};

const wl_data_source_listener Clipboard::source_listener = {
	.target = [](void *, wl_data_source *, const char *) {},
	.send = [](void *data, wl_data_source *source, const char *mime, int fd) {
		static_cast<Clipboard *>(data)->send(source, mime, fd);
	},
	.cancelled = [](void *data, wl_data_source *source) {
		static_cast<Clipboard *>(data)->cancelled(source);
	},
	.dnd_drop_performed = [](void *, wl_data_source *) {},
	.dnd_finished = [](void *, wl_data_source *) {},
	.action = [](void *, wl_data_source *, std::uint32_t) {},
};

const wl_data_offer_listener Clipboard::offer_listener = {
	.offer = [](void *data, wl_data_offer *, const char *mime) {
		static_cast<std::vector<std::string> *>(data)->push_back(mime);
	},
	.source_actions = [](void *, wl_data_offer *, std::uint32_t) {},
	.action = [](void *, wl_data_offer *, std::uint32_t) {},
};

Clipboard::Clipboard(const Globals &globals, DisplayEvents &events) :
	globals_(globals), events_(events),
	device_(wl_data_device_manager_get_data_device(globals.data_devices, globals.seat)),
	marker_(std::format("application/x-wayland-canvas-remote-{:x}-{:x}", getpid(), g_random_int())) {
	wl_data_device_add_listener(device_.get(), &device_listener, this);
}

void Clipboard::new_offer(wl_data_offer *offer) {
	offers_.push_back(std::make_unique<Offer>(DataOfferPtr(offer)));
	wl_data_offer_add_listener(offer, &offer_listener, &offers_.back()->mimes);
}

// Every offer but the selection's: what a drag held is not read.
void Clipboard::drop_offers() {
	std::erase_if(offers_, [this](const std::unique_ptr<Offer> &offer) {
		return offer.get() != selection_;
	});
}

bool Clipboard::is_own(const Offer &offer) const {
	return std::ranges::find(offer.mimes, marker_) != offer.mimes.end();
}

void Clipboard::selection(wl_data_offer *offer) {
	selection_ = nullptr;
	for (const std::unique_ptr<Offer> &each : offers_) {
		if (each->offer.get() == offer) {
			selection_ = each.get();
		}
	}
	drop_offers();
	if (selection_ != nullptr && is_own(*selection_)) {
		return;
	}
	events_.selection_changed(selection_ != nullptr && !text_mime_of(selection_->mimes).empty());
}

void Clipboard::own(std::string text, std::uint32_t serial) {
	text_ = std::move(text);
	DataSourcePtr source(wl_data_device_manager_create_data_source(globals_.data_devices));
	wl_data_source_add_listener(source.get(), &source_listener, this);
	for (std::string_view mime : text_mimes) {
		wl_data_source_offer(source.get(), std::string(mime).c_str());
	}
	wl_data_source_offer(source.get(), marker_.c_str());
	wl_data_device_set_selection(device_.get(), source.get(), serial);
	source_ = std::move(source);
}

void Clipboard::send(wl_data_source *source, const char *mime, int fd) {
	bool ours = source == source_.get() && std::ranges::find(text_mimes, std::string_view(mime)) != text_mimes.end();
	if (!ours) {
		close(fd);
		return;
	}
	write_text(fd, text_);
}

void Clipboard::cancelled(wl_data_source *source) {
	if (source != source_.get()) {
		return;
	}
	source_.reset();
	events_.selection_lost();
}

void Clipboard::read(Done done) {
	std::string_view mime = selection_ != nullptr ? text_mime_of(selection_->mimes) : std::string_view{};
	int fds[2];
	if (mime.empty() || pipe2(fds, O_CLOEXEC) != 0) {
		done(std::nullopt);
		return;
	}
	wl_data_offer_receive(selection_->offer.get(), std::string(mime).c_str(), fds[1]);
	close(fds[1]);
	// The reader takes itself out of `readers_` before the caller hears.
	auto self = std::make_shared<PipeReader *>(nullptr);
	auto reader = std::make_unique<PipeReader>(fds[0],
		[this, self, done = std::move(done)](std::optional<std::string> text) {
			destroy_owned(readers_, *self);
			done(std::move(text));
		});
	*self = reader.get();
	readers_.push_back(std::move(reader));
}

} // namespace remote::wl
