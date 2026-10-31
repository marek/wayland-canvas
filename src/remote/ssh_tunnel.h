#pragma once

#include <memory>
#include <string>
#include <vector>

#include "remote/children.h"
#include "remote/stream_io.h"
#include "remote/transport.h"

namespace remote {

// Screen Sharing through the master's connection: an ssh whose standard input and output are the
// byte stream. It is over when its output has ended, its error output has ended and it has
// exited, so nothing it said last is lost.
class SshTunnel : public Transport {
public:
	// Starts `argv` (ssh_command.h's tunnel_argv).
	SshTunnel(Children &children, const std::vector<std::string> &argv, TransportEvents &events);
	// Closing the tunnel ends its ssh, and with it the connection to Screen Sharing.
	~SshTunnel() override;
	void write(std::span<const std::uint8_t> bytes) override;
	// Once what was written is out, closes the ssh's input, which ends the ssh once it has sent
	// it on; `done` runs when the ssh is over.
	void finish(std::function<void()> done) override;

private:
	void part_over();
	void tell_finished();
	std::string detail() const;

	TransportEvents &events_;
	SubprocessPtr process_;
	std::unique_ptr<StreamReader> out_;
	std::unique_ptr<StreamReader> err_;
	std::unique_ptr<StreamWriter> in_;
	std::string error_text_;
	std::string failure_;
	std::function<void()> finished_;
	int parts_left_ = 3;
	Timer start_failed_;
	Lifetime life_;
};

} // namespace remote
