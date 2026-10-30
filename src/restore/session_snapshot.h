#pragma once

#include "restore/saved_session.h"

class Server;

namespace restore {

// The live canvas as a saved session, stamped with the time now: its desktops
// less the ones a fullscreen window holds for itself (the window's own state
// makes that desktop again), each output's view, and every mapped window that
// is not a dialog, menu or tooltip. An output in the overview is saved at the
// view it will leave back to, and one panning at the view the pan ends on.
SavedSession snapshot(Server &server);

} // namespace restore
