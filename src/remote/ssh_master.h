#pragma once

#include <memory>
#include <string>

#include "remote/children.h"
#include "remote/ssh_command.h"
#include "remote/stream_io.h"

namespace remote {

class SshMasterEvents {
public:
	virtual ~SshMasterEvents() = default;
	// The connection is up and logged in: the tunnel and the commands can run over it.
	virtual void master_ready() = 0;
	// The master ended, before it was ready or after. `error_text` is what it printed on stderr
	// (ssh_command.h's ssh_failure reads it), `exit_status` how it ended, -1 when it never started
	// or a signal ended it.
	virtual void master_ended(std::string error_text, int exit_status) = 0;
};

// The session's one ssh connection to the Mac's Remote Login: a ControlMaster in the foreground,
// ready once its control socket is there, which ssh makes after the login. It ends with its
// process; Children ends that with the session.
class SshMaster {
public:
	// Starts the master of `target`, first removing a control socket an earlier session left, as
	// the account's lock says that session is gone.
	SshMaster(Children &children, SshTarget target, SshMasterEvents &events);
	SshMaster(const SshMaster &) = delete;
	SshMaster &operator=(const SshMaster &) = delete;

	const SshTarget &target() const { return target_; }
	// Removes the control socket, which a master that was killed leaves behind.
	void remove_control_path() const;

private:
	void poll_ready();
	void ended();

	SshMasterEvents &events_;
	SshTarget target_;
	SubprocessPtr process_;
	std::unique_ptr<StreamReader> err_;
	std::string error_text_;
	bool ready_ = false;
	bool err_over_ = false;
	bool exited_ = false;
	Timer ready_poll_;
	Timer start_failed_;
	Lifetime life_;
};

} // namespace remote
