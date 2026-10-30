#pragma once

#include <functional>
#include <memory>
#include <string>

#include "remote/account.h"
#include "remote/glib_async.h"
#include "remote/rfb/client.h"
#include "remote/rfb_link.h"

namespace remote {

// Whether Screen Sharing lets an account in: the RFB handshake with Apple's login, up to the first
// thing the screen sends, and then the link is closed. What the check says of the login.
class LoginProbe : public rfb::Events, public RfbLinkEvents {
public:
	// Called once, from the RFB link's own callback or from the main loop: empty when the login
	// was accepted, else the sentence the account's row would show. The caller does not destroy
	// the probe in this call; it ends it once the call has returned.
	using Done = std::function<void(std::string failure)>;

	// Opens the way `open` makes and logs in with `credentials`. `address` is the account's, as
	// written, for the sentences.
	LoginProbe(rfb::Credentials credentials, Connection connection, std::string address,
		const RfbLink::Open &open, Done done);
	LoginProbe(const LoginProbe &) = delete;
	LoginProbe &operator=(const LoginProbe &) = delete;

private:
	void ready(const rfb::Framebuffer &screen, std::string_view name) override;
	void resized(const rfb::Framebuffer &) override {}
	void updated(const rfb::Framebuffer &, std::span<const rfb::Rect>) override {}
	void cursor(const rfb::Cursor &) override {}
	void cut_text(std::string_view) override {}
	void bell() override {}
	void failed(std::string reason) override;
	void link_closed(std::string detail) override;
	void finish(std::string failure);

	Connection connection_;
	std::string address_;
	Done done_;
	bool finished_ = false;
	Timer deadline_;
	std::unique_ptr<RfbLink> link_;
};

} // namespace remote
