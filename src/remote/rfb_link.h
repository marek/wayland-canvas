#pragma once

#include <functional>
#include <memory>
#include <string>

#include "remote/remote_input.h"
#include "remote/rfb/client.h"
#include "remote/transport.h"

namespace remote {

class RfbLinkEvents {
public:
	virtual ~RfbLinkEvents() = default;
	// Once: the way to Screen Sharing ended, or never opened. `detail` is what says why.
	virtual void link_closed(std::string detail) = 0;
};

// The RFB link of a session: the bytes of a transport go into the RFB client and what the client
// writes goes out the transport. What the screen does comes back through `rfb_events`; the
// input of the screen's window goes in through RemoteInput.
class RfbLink : public RemoteInput, private TransportEvents {
public:
	// Makes the transport given the events it reports to.
	using Open = std::function<std::unique_ptr<Transport>(TransportEvents &)>;

	RfbLink(rfb::Credentials credentials, rfb::Events &rfb_events, RfbLinkEvents &events,
		const Open &open);
	RfbLink(const RfbLink &) = delete;
	RfbLink &operator=(const RfbLink &) = delete;

	void pointer(const RemotePointer &pointer) override;
	void key(RemoteKey key) override;
	// Ends the link politely: what the keys and the pointer sent is written to the Mac before the
	// connection closes, and `done` runs once the Mac has closed it too (Transport::finish).
	void finish(std::function<void()> done);
	// The screen as the RFB client last left it.
	const rfb::Framebuffer &screen() const { return client_.screen(); }

private:
	void received(std::span<const std::uint8_t> bytes) override;
	void closed(std::string detail) override;
	void flush();

	rfb::Client client_;
	RfbLinkEvents &events_;
	std::unique_ptr<Transport> transport_;
};

} // namespace remote
