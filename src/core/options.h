#pragma once

struct Options {
	const char *startup_cmd = nullptr;
	bool start_bar = true; // autostart the top bar when qs is available
	double scale = 0; // 0: pick per output
	// Ask the system bus for logind without a login session, so a scenario's
	// stand-in on a private bus is spoken to as the real one is.
	bool watch_logind = false;
	// Own the session files (restore at login) without being a login, so a
	// scenario's in-process run keeps and reads them as a login does. A nested
	// or headless run leaves them alone.
	bool own_session_files = false;
};
