#pragma once

#include <cstdint>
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
};

} // namespace remote
