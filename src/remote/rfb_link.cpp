#include "remote/rfb_link.h"

namespace remote {

RfbLink::RfbLink(rfb::Credentials credentials, rfb::Events &rfb_events, RfbLinkEvents &events,
		const Open &open)
	: client_(std::move(credentials), rfb_events), events_(events), transport_(open(*this)) {}

void RfbLink::pointer(const RemotePointer &pointer) {
	client_.pointer(pointer.x, pointer.y, pointer.buttons);
	flush();
}

void RfbLink::key(RemoteKey key) {
	client_.key(key.keysym, key.down);
	flush();
}

void RfbLink::finish(std::function<void()> done) {
	if (transport_ == nullptr) {
		done();
		return;
	}
	transport_->finish(std::move(done));
}

void RfbLink::received(std::span<const std::uint8_t> bytes) {
	client_.receive(bytes);
	flush();
}

void RfbLink::closed(std::string detail) {
	events_.link_closed(std::move(detail));
}

void RfbLink::flush() {
	const std::vector<std::uint8_t> output = client_.take_output();
	if (!output.empty() && transport_ != nullptr) {
		transport_->write(output);
	}
}

} // namespace remote
