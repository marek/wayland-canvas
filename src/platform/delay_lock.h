#pragma once

#include <memory>

struct sd_bus;
struct sd_bus_message;
struct sd_bus_slot;

// One delay inhibitor on logind (Manager.Inhibit in mode "delay"): while it
// is held, logind waits, up to its own limit, before it goes on with the
// operation `what` names ("sleep", "shutdown"). Held as a file descriptor
// that is closed to let the operation go on. Needs libsystemd: the
// definitions are built only with it.
class DelayLock {
public:
	// `why` is the reason logind shows for the lock.
	DelayLock(const char *what, const char *why);
	~DelayLock();
	DelayLock(const DelayLock &) = delete;
	DelayLock &operator=(const DelayLock &) = delete;

	// Asked for, not waited for: logind may be busy, and the event loop must
	// keep drawing meanwhile. The grant arrives on `bus`'s processing. Does
	// nothing while the delay is held or its grant is on the way.
	void take(sd_bus *bus);
	// Lets the operation go on: closes the descriptor and drops a grant still
	// on its way. Before the bus is closed.
	void release();

private:
	struct EndCall {
		void operator()(sd_bus_slot *call) const;
	};

	void handle_reply(sd_bus_message *reply);

	const char *what_;
	const char *why_;
	// The call in flight: dropping it cancels the call.
	std::unique_ptr<sd_bus_slot, EndCall> call_;
	bool pending_ = false;
	int fd_ = -1;
};
