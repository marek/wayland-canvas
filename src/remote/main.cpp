// wayland-canvas-remote: one account's session with a remote machine
// (docs/intents/apps/remote-desktops.md).

#include <glib-unix.h>

#include <csignal>
#include <cstdio>
#include <string>
#include <string_view>

#include "core/fs.h"
#include "core/handle.h"
#include "remote/account.h"
#include "remote/check.h"
#include "remote/session.h"
#include "remote/session_lock.h"
#include "remote/state_file.h"

namespace {

constexpr std::size_t accounts_file_limit = 1 << 20;

using LoopPtr = Handle<GMainLoop, g_main_loop_unref>;

// Reads the account `id` from the accounts file; null, with the reason said on stderr, when
// there is none that can be used.
std::optional<remote::Account> read_account(const std::string &id) {
	const std::string path = remote::accounts_path();
	const std::optional<std::string> text = fs::read_text_file(path, accounts_file_limit);
	if (!text) {
		std::fprintf(stderr, "wayland-canvas-remote: cannot read %s\n", path.c_str());
		return std::nullopt;
	}
	const remote::Accounts accounts = remote::read_accounts(*text);
	if (!accounts.unreadable.empty()) {
		std::fprintf(stderr, "wayland-canvas-remote: %s\n", accounts.unreadable.c_str());
		return std::nullopt;
	}
	if (const remote::Account *account = remote::find_account(accounts.usable, id)) {
		return *account;
	}
	for (const remote::Unusable &unusable : accounts.unusable) {
		if (unusable.id == id) {
			std::fprintf(stderr, "wayland-canvas-remote: %s\n", unusable.reason.c_str());
			return std::nullopt;
		}
	}
	std::fprintf(stderr, "wayland-canvas-remote: %s has no account %s\n", path.c_str(), id.c_str());
	return std::nullopt;
}

int connect(const std::string &id, bool force_one_screen) {
	std::optional<remote::Account> account = read_account(id);
	if (!account) {
		return 1;
	}
	if (force_one_screen) {
		account->windows = remote::WindowMode::one_screen;
	}
	const std::string directory = remote::runtime_directory();
	if (directory.empty()) {
		std::fprintf(stderr, "wayland-canvas-remote: XDG_RUNTIME_DIR is not set to an absolute path\n");
		return 1;
	}
	remote::SessionLock lock;
	switch (lock.take(directory, id)) {
	case remote::LockResult::taken:
		break;
	case remote::LockResult::held:
		// the account's session is running: it is not this one's to disturb
		return 0;
	case remote::LockResult::failed:
		std::fprintf(stderr, "wayland-canvas-remote: cannot lock %s in %s\n", id.c_str(), directory.c_str());
		return 1;
	}
	// a write to a connection that is gone must fail, not kill the session before it says why
	std::signal(SIGPIPE, SIG_IGN);
	const LoopPtr loop(g_main_loop_new(nullptr, FALSE));
	int status = 0;
	remote::Session session(*account, directory, [&loop, &status](int ended) {
		status = ended;
		g_main_loop_quit(loop.get());
	});
	for (const int signal : {SIGTERM, SIGINT, SIGHUP}) {
		g_unix_signal_add(signal, [](gpointer data) -> gboolean {
			static_cast<remote::Session *>(data)->disconnect();
			return G_SOURCE_CONTINUE;
		}, &session);
	}
	session.start();
	g_main_loop_run(loop.get());
	return status;
}

// Tries what a session with the account needs and prints each part on stdout as a JSON line; exits
// 0 when every part passed.
int check_account(const std::string &id) {
	const std::optional<remote::Account> account = read_account(id);
	if (!account) {
		return 1;
	}
	const std::string directory = remote::runtime_directory();
	if (directory.empty() || !remote::make_runtime_directory(directory)) {
		std::fprintf(stderr, "wayland-canvas-remote: no runtime directory: is XDG_RUNTIME_DIR set to an "
			"absolute path?\n");
		return 1;
	}
	// a write to a connection that is gone must fail, not kill the check
	std::signal(SIGPIPE, SIG_IGN);
	const LoopPtr loop(g_main_loop_new(nullptr, FALSE));
	int status = 0;
	remote::Check check(*account, directory, [&loop, &status](int ended) {
		status = ended;
		g_main_loop_quit(loop.get());
	});
	for (const int signal : {SIGTERM, SIGINT, SIGHUP}) {
		g_unix_signal_add(signal, [](gpointer data) -> gboolean {
			static_cast<remote::Check *>(data)->abort();
			return G_SOURCE_CONTINUE;
		}, &check);
	}
	check.start();
	g_main_loop_run(loop.get());
	return status;
}

} // namespace

int main(int argc, char **argv) {
	if (argc == 3 && std::string_view(argv[1]) == "connect") {
		return connect(argv[2], false);
	}
	// The shell passes this when windows one by one is not turned on, so a Mac the user
	// has set to it still connects: `docs/intents/apps/remote-desktops.md`, Accounts.
	if (argc == 4 && std::string_view(argv[1]) == "connect"
			&& std::string_view(argv[3]) == "--force-one-screen") {
		return connect(argv[2], true);
	}
	if (argc == 3 && std::string_view(argv[1]) == "check") {
		return check_account(argv[2]);
	}
	std::fprintf(stderr, "usage: wayland-canvas-remote connect|check <account id> [--force-one-screen]\n");
	return 2;
}
