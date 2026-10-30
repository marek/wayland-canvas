#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "remote/wayland/events.h"
#include "remote/wayland/pipe_transfer.h"
#include "remote/wayland/protocol.h"

namespace remote::wl {

struct Globals;

// The seat's selection as text, both ways.
class Clipboard {
public:
	using Done = PipeReader::Done;

	Clipboard(const Globals &globals, DisplayEvents &events);

	// Makes `text` the selection. `serial` is the one of the latest input event.
	void own(std::string text, std::uint32_t serial);
	bool owns() const { return source_ != nullptr; }
	// Reads the text of the selection another client owns, or of this
	// client's own.
	void read(Done done);

private:
	static const wl_data_device_listener device_listener;
	static const wl_data_source_listener source_listener;
	static const wl_data_offer_listener offer_listener;

	// An offer the compositor made: what it can be read as.
	struct Offer {
		DataOfferPtr offer;
		std::vector<std::string> mimes;
	};

	void new_offer(wl_data_offer *offer);
	void drop_offers();
	void selection(wl_data_offer *offer);
	void send(wl_data_source *source, const char *mime, int fd);
	void cancelled(wl_data_source *source);
	bool is_own(const Offer &offer) const;

	const Globals &globals_;
	DisplayEvents &events_;
	DataDevicePtr device_;
	std::vector<std::unique_ptr<Offer>> offers_;
	const Offer *selection_ = nullptr;
	DataSourcePtr source_;
	std::string text_;
	std::string marker_; // a mime type only this clipboard's source offers
	std::vector<std::unique_ptr<PipeReader>> readers_;
};

} // namespace remote::wl
