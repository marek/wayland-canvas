#pragma once

#include "core/util.h"
#include "platform/delay_lock.h"

class Server;
struct sd_bus_message;

// The seat manager's half of the lock, of the screens and of the session's
// end: `loginctl lock-session`, the sleep the machine is about to take, the
// lid, and the shutdown or restart that is about to stop the session. Only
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
	// The machine is about to shut down or restart, or that was called off.
	void handle_prepare_for_shutdown(bool shutting_down);
	// Asks logind for `lock`; the grant comes later.
	void take_delay(DelayLock &lock);
	// The sleep delay goes with the wait that was bounding it.
	void release_sleep_delay();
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
	// A delay on the sleep, so the lock is on the screen before the machine
	// sleeps; released by lock_drawn() or when the wait runs out.
	DelayLock sleep_delay_{"sleep", "Locking the screen before sleep"};
	// A delay on the shutdown, so the session's state is saved before its
	// clients are stopped; released as soon as the state is written.
	DelayLock shutdown_delay_{"shutdown", "Saving the session before shutdown"};
	bool sleeping_ = false;
	// The shutdown being prepared took the session's ending: if it is called
	// off, that ending is too.
	bool shutdown_ended_session_ = false;
#endif
};
