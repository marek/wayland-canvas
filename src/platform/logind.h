#pragma once

#include "core/util.h"

class Server;
struct sd_bus_message;

// The seat manager's half of the lock and of the screens: `loginctl
// lock-session`, the sleep the machine is about to take, and the lid. Only
// a login session watches it — a nested or headless run never touches the
// logind session it was started from, unless told to watch a stand-in on a
// private bus (Options::watch_logind).
class Logind {
public:
	explicit Logind(Server &server);
	~Logind();
	Logind(const Logind &) = delete;
	Logind &operator=(const Logind &) = delete;

	void init(bool login);
	void finish();

	// The locker has drawn every output: the machine may sleep now.
	void lock_drawn();

private:
#if CANVAS_HAVE_LOGIND
	struct Bus; // the system-bus connection (logind.cpp)
#endif

	void handle_lock();
	void handle_unlock();
	void handle_prepare_for_sleep(bool sleeping);
	// A delay inhibitor, so the lock is on the screen before the machine
	// sleeps; released by lock_drawn() or when the wait runs out.
	void take_sleep_inhibitor();
	void release_sleep_inhibitor();
	// The Inhibit call is asynchronous: the event loop never waits on logind.
	void handle_inhibit_reply(sd_bus_message *reply);
	// The Manager's properties changed: the lid may have.
	void handle_properties_changed(sd_bus_message *message);
	// The lid as logind has it now; asks logind.
	void read_lid();
	static int handle_bus(int fd, uint32_t mask, void *data);
	static int handle_wait_timeout(void *data);

	// A build without logind has no seat-manager state at all.
#if CANVAS_HAVE_LOGIND
	Server &server_;
	std::unique_ptr<Bus> bus_;
	EventSourcePtr source_;
	EventSourcePtr wait_timer_;
	int inhibitor_fd_ = -1;
	bool sleeping_ = false;
#endif
};
