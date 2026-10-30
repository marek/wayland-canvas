// Unit test for src/remote/keyring.cpp against the Secret Service stand-in
// (tests/scenarios/remote-standins/secret_service.py) on a private session bus: what `secret-tool
// store` kept is found, and each way a password does not come gives its sentence. Needs
// dbus-daemon, secret-tool and the system python; meson registers it as skipped without them.
// Run via `meson test` (test 'remote-keyring').

#include <gio/gio.h>

#include <cstdio>
#include <cstdlib>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "harness/bus.h"
#include "harness/child.h"
#include "harness/files.h"
#include "remote/keyring.h"

namespace {

using unit::check;
using namespace remote;

constexpr int lookup_timeout_ms = 10000;
constexpr int standin_timeout_ms = 10000;
constexpr const char *application = "wayland-canvas-remote";

std::string standin_script, standin_python;
harness::Child standin;

// What the lookup of `account` gives, waiting on the default main context. Null when the
// callback did not come in time.
std::optional<Password> lookup(std::string_view account) {
	GMainLoop *loop = g_main_loop_new(nullptr, false);
	std::optional<Password> result;
	bool returned = false;
	bool before_return = false;
	Keyring keyring;
	keyring.lookup(account, [&](Password password) {
		before_return = !returned;
		result = std::move(password);
		g_main_loop_quit(loop);
	});
	returned = true;
	const guint timeout = g_timeout_add(lookup_timeout_ms, [](gpointer loop) -> gboolean {
		g_main_loop_quit(static_cast<GMainLoop *>(loop));
		return G_SOURCE_REMOVE;
	}, loop);
	g_main_loop_run(loop);
	g_source_remove(timeout);
	g_main_loop_unref(loop);
	check(!before_return, "the callback ran before lookup returned");
	return result;
}

void expect_password(std::string_view account, std::string_view expected, std::string_view note) {
	const std::optional<Password> got = lookup(account);
	check(got.has_value(), std::format("{}: no answer", note));
	if (!got.has_value()) {
		return;
	}
	check(got->has_value() && **got == expected, std::format("{}: {}", note,
		got->has_value() ? "the password is not the stored one"
			: std::string(sentence(got->error()))));
}

void expect_failure(std::string_view account, KeyringFailure failure, std::string_view note) {
	const std::optional<Password> got = lookup(account);
	check(got.has_value(), std::format("{}: no answer", note));
	if (!got.has_value()) {
		return;
	}
	check(!got->has_value() && got->error() == failure, std::format("{}: {}", note,
		got->has_value() ? "a password came" : std::string(sentence(got->error()))));
}

std::string single_quoted(std::string_view text) {
	std::string quoted = "'";
	for (const char c : text) {
		quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
	}
	return quoted + "'";
}

// `secret-tool store` as the Remote page runs it: the password on stdin.
bool store(std::string_view account, std::string_view password,
		std::string_view attribute = "application", std::string_view app = application) {
	const std::string command = std::format("secret-tool store --label={} {} {} account {}"
		" >/dev/null 2>&1", single_quoted(std::format("wayland-canvas remote: {}", account)),
		attribute, single_quoted(app), single_quoted(account));
	std::FILE *pipe = popen(command.c_str(), "w");
	if (pipe == nullptr) {
		return false;
	}
	std::fwrite(password.data(), 1, password.size(), pipe);
	return pclose(pipe) == 0;
}

bool clear(std::string_view account) {
	return std::system(std::format("secret-tool clear application {} account {} >/dev/null 2>&1",
		application, single_quoted(account)).c_str()) == 0;
}

// What `secret-tool lookup` prints, null when it finds nothing.
std::optional<std::string> tool_lookup(std::string_view account) {
	std::FILE *pipe = popen(std::format("secret-tool lookup application {} account {} 2>/dev/null",
		application, single_quoted(account)).c_str(), "r");
	if (pipe == nullptr) {
		return std::nullopt;
	}
	std::string text;
	char chunk[256];
	std::size_t n = 0;
	while ((n = std::fread(chunk, 1, sizeof chunk, pipe)) > 0) {
		text.append(chunk, n);
	}
	return pclose(pipe) == 0 ? std::optional{text} : std::nullopt;
}

bool start_standin(const std::vector<std::string> &options = {}) {
	std::vector<std::string> argv{standin_python, standin_script};
	argv.insert(argv.end(), options.begin(), options.end());
	if (!standin.start(argv) || !standin.prints("READY", standin_timeout_ms)) {
		std::fprintf(stderr, "the Secret Service stand-in did not start: %s\n",
			std::string(standin.said()).c_str());
		return false;
	}
	return true;
}

void stop_standin() {
	standin.stop();
}

// The Secret Service's own Lock call on the stand-in's collection.
bool lock_keyring() {
	GError *raw = nullptr;
	GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &raw);
	if (bus == nullptr) {
		g_clear_error(&raw);
		return false;
	}
	GVariant *reply = g_dbus_connection_call_sync(bus, "org.freedesktop.secrets",
		"/org/freedesktop/secrets", "org.freedesktop.Secret.Service", "Lock",
		g_variant_new_parsed("([objectpath '/org/freedesktop/secrets/collection/standin'],)"),
		nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, &raw);
	const bool locked = reply != nullptr;
	if (reply != nullptr) {
		g_variant_unref(reply);
	}
	g_clear_error(&raw);
	g_object_unref(bus);
	return locked;
}

void test_sentences() {
	check(sentence(KeyringFailure::no_service)
		== "No keyring answers: the Secret Service is not running");
	check(sentence(KeyringFailure::refused)
		== "The keyring is locked, or refused to give the password");
	check(sentence(KeyringFailure::no_password)
		== "No password is kept for this account: save one on the Remote page");
}

// No bus to speak to at all.
void test_no_bus() {
	const std::string address = std::format("unix:path={}/no-bus", harness::tmp_root());
	setenv("DBUS_SESSION_BUS_ADDRESS", address.c_str(), 1);
	expect_failure("mac-mini", KeyringFailure::no_service, "no session bus");
}

// A bus, and nobody on it.
void test_no_service() {
	expect_failure("mac-mini", KeyringFailure::no_service, "no Secret Service on the bus");
}

void test_lookup_finds_what_secret_tool_stored() {
	check(start_standin(), "the stand-in starts");
	expect_failure("mac-mini", KeyringFailure::no_password, "an empty keyring");

	check(store("mac-mini", "hunter2"), "secret-tool store");
	check(tool_lookup("mac-mini") == "hunter2", "secret-tool lookup agrees");
	expect_password("mac-mini", "hunter2", "the stored password");
	expect_failure("studio", KeyringFailure::no_password, "another account's");

	// the password is the bytes stored: spaces, UTF-8, quotes, no newline added
	check(store("studio", "p\xc3\xa4ss word 'q' \"d\" \\ $x"), "store with odd characters");
	expect_password("studio", "p\xc3\xa4ss word 'q' \"d\" \\ $x", "odd characters");
	expect_password("mac-mini", "hunter2", "the first account is unchanged");
	check(store("trailing", "line\n"), "store with a newline");
	expect_password("trailing", "line\n", "a trailing newline is the password's");

	// an item with the account but another application is not the account's password
	check(store("other-app", "wrong", "application", "something-else"), "store another application");
	expect_failure("other-app", KeyringFailure::no_password, "another application's item");
	// the attribute names are exact too
	check(store("mac-mini", "wrong", "service", application), "store another attribute");
	expect_password("mac-mini", "hunter2", "extra items change nothing");

	// storing again replaces
	check(store("mac-mini", "second"), "store again");
	expect_password("mac-mini", "second", "the replaced password");

	// a long password
	const std::string long_password(4000, 'x');
	check(store("long", long_password), "store a long password");
	expect_password("long", long_password, "a long password");
}

void test_cleared_item_gives_its_sentence() {
	check(store("mac-mini", "hunter2"), "store");
	expect_password("mac-mini", "hunter2", "before the clear");
	check(clear("mac-mini"), "secret-tool clear");
	expect_failure("mac-mini", KeyringFailure::no_password, "after the clear");
	check(!tool_lookup("mac-mini").has_value(), "secret-tool lookup agrees");
	check(store("mac-mini", "again"), "store after clear");
	expect_password("mac-mini", "again", "stored again");
}

void test_locked_keyring_gives_its_sentence() {
	check(store("mac-mini", "hunter2"), "store");
	expect_password("mac-mini", "hunter2", "before the lock");
	check(lock_keyring(), "the Lock call");
	expect_failure("mac-mini", KeyringFailure::refused, "a keyring locked while running");
	check(!store("studio", "x"), "a locked keyring takes no item");
	stop_standin();

	// started locked, holding the item
	check(start_standin({"--item", std::format("application={},account=mac-mini:hunter2", application),
		"--locked"}), "the locked stand-in starts");
	expect_failure("mac-mini", KeyringFailure::refused, "a keyring started locked");
	expect_failure("studio", KeyringFailure::no_password, "a locked keyring without the account");
	stop_standin();

	// the same item, unlocked
	check(start_standin({"--item", std::format("application={},account=mac-mini:hunter2", application)}),
		"the seeded stand-in starts");
	expect_password("mac-mini", "hunter2", "a seeded item");
	expect_failure("studio", KeyringFailure::no_password, "a seeded keyring without the account");
}

void test_service_gone() {
	expect_password("mac-mini", "hunter2", "while it runs");
	stop_standin();
	expect_failure("mac-mini", KeyringFailure::no_service, "the service gone");
	check(start_standin(), "the stand-in starts again");
	expect_failure("mac-mini", KeyringFailure::no_password, "the service back, empty");
}

// A Keyring that is gone never calls back, whatever the lookup was doing.
void test_destroyed_keyring_never_calls_back() {
	check(store("mac-mini", "hunter2"), "store");
	bool called = false;
	{
		Keyring keyring;
		keyring.lookup("mac-mini", [&](Password) { called = true; });
	}
	// the cancelled lookup's answers still come in: give them the time
	GMainLoop *loop = g_main_loop_new(nullptr, false);
	g_timeout_add(500, [](gpointer loop) -> gboolean {
		g_main_loop_quit(static_cast<GMainLoop *>(loop));
		return G_SOURCE_REMOVE;
	}, loop);
	g_main_loop_run(loop);
	g_main_loop_unref(loop);
	check(!called, "a destroyed Keyring called back");
	// and the next lookup is not affected
	expect_password("mac-mini", "hunter2", "after a cancelled lookup");
}

// Several lookups of one Keyring at once each answer.
void test_lookups_in_parallel() {
	check(store("one", "1"), "store one");
	check(store("two", "2"), "store two");
	GMainLoop *loop = g_main_loop_new(nullptr, false);
	int answered = 0;
	std::vector<std::string> got(3, "unset");
	Keyring keyring;
	const char *accounts[] = {"one", "two", "three"};
	for (int i = 0; i < 3; i++) {
		keyring.lookup(accounts[i], [&, i](Password password) {
			got[i] = password.has_value() ? *password : std::string(sentence(password.error()));
			if (++answered == 3) {
				g_main_loop_quit(loop);
			}
		});
	}
	const guint timeout = g_timeout_add(lookup_timeout_ms, [](gpointer loop) -> gboolean {
		g_main_loop_quit(static_cast<GMainLoop *>(loop));
		return G_SOURCE_REMOVE;
	}, loop);
	g_main_loop_run(loop);
	g_source_remove(timeout);
	g_main_loop_unref(loop);
	check(answered == 3, "every lookup answers");
	check(got[0] == "1" && got[1] == "2" && got[2] == sentence(KeyringFailure::no_password),
		std::format("{} / {} / {}", got[0], got[1], got[2]));
}

} // namespace

int main() {
	const char *script = std::getenv("CANVAS_SECRETS_STANDIN");
	const char *python = std::getenv("CANVAS_STANDIN_PYTHON");
	if (script == nullptr || *script == '\0' || python == nullptr || *python == '\0') {
		std::fprintf(stderr, "CANVAS_SECRETS_STANDIN or CANVAS_STANDIN_PYTHON is unset: "
			"run through meson test\n");
		return 1;
	}
	standin_script = script;
	standin_python = python;
	// the stand-in and secret-tool must never reach the user's own keyring
	unsetenv("DBUS_SESSION_BUS_ADDRESS");

	test_sentences();
	test_no_bus();
	harness::make_scratch("remote-keyring");
	// a bus folder of its own: scenarios running beside this test use <tmp_root>/sb
	if (!harness::start_private_buses(harness::tmp_root() + "/sb-rk")) {
		return 1;
	}
	test_no_service();
	test_lookup_finds_what_secret_tool_stored();
	test_cleared_item_gives_its_sentence();
	test_locked_keyring_gives_its_sentence();
	test_service_gone();
	test_destroyed_keyring_never_calls_back();
	test_lookups_in_parallel();

	stop_standin();
	harness::stop_private_buses();
	return unit::summary();
}
