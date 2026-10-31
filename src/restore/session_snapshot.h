#pragma once

#include <map>
#include <optional>

#include "restore/saved_session.h"

class Server;
class View;

namespace restore {

// The live canvas as a saved session, stamped with the time now: its desktops
// less the ones a fullscreen window holds for itself (the window's own state
// makes that desktop again), each output's view, and every mapped window that
// is not a dialog, menu or tooltip. An output in the overview is saved at the
// view it will leave back to, and one panning at the view the pan ends on.
SavedSession snapshot(Server &server);

// One window as a saved one: nullopt for a dialog, menu or tooltip, and for a
// window with no box yet. `processes`, shared across a batch of calls that
// save a snapshot together, groups windows by which real client process drew
// them (docs/intents/apps/restore-at-login.md, "Apps"); left null, the window
// gets no process of its own (a lone recording, as `XdgToplevelSession` keeps
// one, has no batch to group within).
std::optional<SavedWindow> saved_window(Server &server, const View &view,
	std::map<pid_t, std::size_t> *processes = nullptr);

} // namespace restore
