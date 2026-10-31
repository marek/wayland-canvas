#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>

namespace remote {

class TransportEvents {
public:
	virtual ~TransportEvents() = default;
	// Bytes the machine sent, valid for the call.
	virtual void received(std::span<const std::uint8_t> bytes) = 0;
	// Once, when the way to the machine ended, or never opened. `detail` is what says why: ssh's own
	// words, or what the socket reported; empty for a clean end with nothing to say.
	virtual void closed(std::string detail) = 0;
};

// A byte stream to Screen Sharing: through an ssh tunnel, or straight to its port. It is open
// when it is made, and what goes wrong comes through TransportEvents::closed, never from a
// constructor.
class Transport {
public:
	virtual ~Transport() = default;
	virtual void write(std::span<const std::uint8_t> bytes) = 0;
	// Ends the way to the machine politely, for a session that is over: what was written is
	// written, then the sending side is closed, and `done` runs once the machine has closed its
	// side too, or at once when the way is closed already. How long to wait for a machine that
	// never answers is the caller's to decide. `done` may run inside this call.
	virtual void finish(std::function<void()> done) = 0;
};

} // namespace remote
