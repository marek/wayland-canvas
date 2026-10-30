#include "remote/login_probe.h"

#include "remote/screen_link.h"
#include "remote/sentences.h"

namespace remote {

namespace {

// Screen Sharing that accepts a connection and then says nothing would hold the check forever.
constexpr unsigned deadline_ms = 20000;

} // namespace

LoginProbe::LoginProbe(rfb::Credentials credentials, Connection connection, std::string address,
		const RfbLink::Open &open, Done done)
	: connection_(connection), address_(std::move(address)), done_(std::move(done)) {
	deadline_.after(deadline_ms, [this] {
		finish(unreachable_sentence(address_, "Screen Sharing did not answer in time"));
	});
	link_ = std::make_unique<RfbLink>(std::move(credentials), *this, *this, open);
}

void LoginProbe::ready(const rfb::Framebuffer &, std::string_view) {
	finish({});
}

void LoginProbe::failed(std::string reason) {
	finish(std::move(reason));
}

void LoginProbe::link_closed(std::string detail) {
	finish(link_failure(connection_, address_, detail));
}

void LoginProbe::finish(std::string failure) {
	if (finished_) {
		return;
	}
	finished_ = true;
	deadline_.cancel();
	done_(std::move(failure));
}

} // namespace remote
