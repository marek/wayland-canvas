// Unit tests for the protocol's sessions (src/restore/app_sessions.h,
// app_session_store.h, session_holders.h): the JSON round trip and the checks
// on reading it back, a file that cannot be read set aside, the bounds that
// drop the least recently used, remove and remove_toplevel, and who holds a
// session: the same client asking twice is wrong, another client takes it
// over.
// Files live under $CANVAS_TMP/unit/app-sessions. Run via `meson test` (test
// 'app-sessions').

#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "check.h"
#include "core/config.h"
#include "core/fs.h"
#include "restore/app_session_store.h"
#include "restore/app_sessions.h"
#include "restore/session_holders.h"

namespace {

using unit::check;
using restore::AppSession;
using restore::AppSessions;
using restore::AppSessionStore;
using restore::SavedWindow;
using restore::SessionHolders;

std::string root;
int case_count = 0;

// A directory no earlier case wrote in.
std::string fresh_directory() {
	return std::format("{}/case-{}", root, ++case_count);
}

bool exists(const std::string &path) {
	return std::filesystem::exists(path);
}

SavedWindow window_at(int x, WindowMode mode = WindowMode::normal) {
	SavedWindow window;
	window.app_id = "org.example.App";
	window.box = {x, 20, 900, 500};
	window.mode = mode;
	return window;
}

AppSessions example() {
	AppSessions sessions;
	sessions.use("older");
	sessions.set_toplevel("older", "main", window_at(10));
	SavedWindow tiled = window_at(-300);
	tiled.seat = restore::SavedSeat{.desktop = 2, .slice = {0, 0, 0.5, 1}};
	sessions.set_toplevel("older", "tiled \"win\" \xc3\xa9", tiled);
	sessions.use("newer");
	SavedWindow minimized = window_at(40, WindowMode::fullscreen);
	minimized.minimized = true;
	sessions.set_toplevel("newer", "player", minimized);
	sessions.set_toplevel("newer", "maximized", window_at(0, WindowMode::maximized));
	return sessions;
}

std::string fault_of(std::string_view text) {
	std::expected<AppSessions, std::string> read = restore::app_sessions_from_json(text);
	return read.has_value() ? std::string{} : read.error();
}

std::string altered(std::string good, std::string_view from, std::string_view to) {
	std::size_t at = good.find(from);
	check(at != std::string::npos, std::format("the example holds '{}'", from));
	if (at != std::string::npos) {
		good.replace(at, from.size(), to);
	}
	return good;
}

void test_round_trip() {
	AppSessions sessions = example();
	std::expected<AppSessions, std::string> read =
		restore::app_sessions_from_json(restore::to_json(sessions));
	check(read.has_value(), read.has_value() ? "" : read.error());
	check(read.has_value() && *read == sessions,
		"the sessions read back as they were written, in their order of use");

	AppSessions empty;
	read = restore::app_sessions_from_json(restore::to_json(empty));
	check(read.has_value() && *read == empty, "no sessions read back too");

	AppSessionStore store(fresh_directory());
	check(store.load() == AppSessions{}, "no file holds no sessions");
	check(!exists(store.directory()), "and loading it makes nothing");
	check(store.save(sessions), "the sessions are written");
	check(store.load() == sessions, "and the file brings them back");
	check(exists(store.path()) && !exists(store.path() + ".tmp"),
		"whole, renamed into place");
	std::filesystem::path wanted = std::filesystem::path(store.directory()) / config::app_sessions_file;
	check(store.path() == wanted.string(), "the file is app-sessions.json in the state directory");
}

void test_fields_are_checked() {
	std::string good = restore::to_json(example());
	check(fault_of(good).empty(), "the example reads");
	check(!fault_of("").empty(), "an empty file does not");
	check(!fault_of("[]").empty(), "a document that is no object does not");
	check(fault_of(altered(good, "\"version\" : 1", "\"version\" : 2")).find("version")
			!= std::string::npos,
		"another version is named");
	check(fault_of(altered(good, "\"mode\" : \"maximized\"", "\"mode\" : \"huge\"")).find("mode")
			!= std::string::npos,
		"a mode that is none is named");
	check(!fault_of(altered(good, "\"id\" : \"older\"", "\"id\" : \"\"")).empty(),
		"a session id with nothing in it is refused");
	check(!fault_of(altered(good, "\"id\" : \"newer\"", "\"id\" : \"older\"")).empty(),
		"two sessions with one id are refused");
	check(fault_of(altered(good, "\"name\" : \"player\"", "\"name\" : \"main\"")).empty(),
		"one name in two sessions is two windows");
	check(!fault_of(altered(good, "\"name\" : \"player\"", "\"name\" : \"maximized\"")).empty(),
		"two windows of a session with one name are refused");
	check(!fault_of(altered(good, "\"width\" : 900", "\"width\" : \"wide\"")).empty(),
		"a box member of the wrong type is refused");
}

void test_unreadable_file_is_set_aside() {
	std::string dir = fresh_directory();
	AppSessionStore store(dir);
	std::filesystem::create_directories(dir);
	fs::write_text_atomic(store.path(), "{\"version\": 1, \"sessions\": ");
	check(store.load() == AppSessions{}, "a file that cannot be read holds no sessions");
	check(!exists(store.path()) && exists(store.path() + config::set_aside_suffix),
		"it is renamed beside itself, with the suffix");
	check(fs::read_text_file(store.path() + config::set_aside_suffix)
			== std::optional<std::string>{"{\"version\": 1, \"sessions\": "},
		"and kept as it was");

	// A field wrong, not the syntax: the same.
	fs::write_text_atomic(store.path(),
		altered(restore::to_json(example()), "\"mode\" : \"maximized\"", "\"mode\" : \"huge\""));
	check(store.load() == AppSessions{}, "a file with a field wrong holds none either");
	check(!exists(store.path()), "and is set aside");
}

void test_sessions_are_bounded() {
	AppSessions sessions;
	for (std::size_t i = 0; i < config::app_sessions_max; i++) {
		sessions.use(std::format("session-{}", i));
	}
	check(sessions.all().size() == config::app_sessions_max, "the bound is reached");
	// The oldest is used again: it is now the newest, and the next one goes.
	sessions.use("session-0");
	sessions.use("one-more");
	check(sessions.all().size() == config::app_sessions_max, "a session more does not grow it");
	check(sessions.find("session-0") != nullptr, "the session used again stays");
	check(sessions.find("session-1") == nullptr, "the least recently used goes");
	check(sessions.find("session-2") != nullptr, "and only that one");
	check(sessions.all().back().id == "one-more", "the newest is last");

	// Setting a window is a use of its session as well.
	sessions.set_toplevel("session-2", "main", window_at(1));
	check(sessions.all().back().id == "session-2", "setting a window makes its session the newest");
	sessions.use("another");
	check(sessions.find("session-2") != nullptr && sessions.find("session-3") == nullptr,
		"so the one dropped is the next unused");

	// A file with more than the bound is cut when it is read.
	std::vector<AppSession> many;
	for (std::size_t i = 0; i < config::app_sessions_max + 3; i++) {
		many.push_back({.id = std::format("file-{}", i), .toplevels = {}});
	}
	AppSessions cut(many);
	check(cut.all().size() == config::app_sessions_max, "a longer list is cut to the bound");
	check(cut.find("file-0") == nullptr && cut.find("file-2") == nullptr
			&& cut.find("file-3") != nullptr,
		"from the least recently used end");

	AppSessions names;
	for (std::size_t i = 0; i < config::app_session_toplevels_max + 2; i++) {
		names.set_toplevel("one", std::format("window-{}", i), window_at(static_cast<int>(i)));
	}
	check(names.find("one")->toplevels.size() == config::app_session_toplevels_max,
		"a session keeps names up to the bound");
	check(names.find_toplevel("one", "window-0") == nullptr
			&& names.find_toplevel("one", "window-1") == nullptr
			&& names.find_toplevel("one", "window-2") != nullptr,
		"the least recently set name goes first");
	names.set_toplevel("one", "window-2", window_at(99));
	names.set_toplevel("one", "window-new", window_at(100));
	check(names.find_toplevel("one", "window-2") != nullptr
			&& names.find_toplevel("one", "window-3") == nullptr,
		"a name set again is the most recent");
}

void test_bounds_survive_a_round_trip() {
	std::string dir = fresh_directory();
	AppSessionStore store(dir);
	AppSessions sessions;
	for (std::size_t i = 0; i < config::app_sessions_max + 5; i++) {
		sessions.use(std::format("login-{}", i));
	}
	check(store.save(sessions), "written");
	AppSessions back = store.load();
	check(back == sessions && back.all().size() == config::app_sessions_max,
		"what is written is already within the bound");
}

void test_remove() {
	AppSessions sessions = example();
	check(!sessions.remove("unknown"), "a session never known is not removed");
	check(sessions.remove("older") && sessions.find("older") == nullptr,
		"remove forgets the session");
	check(sessions.find("newer") != nullptr, "and no other");
	check(!sessions.remove("older"), "once");

	check(!sessions.remove_toplevel("unknown", "player"), "no window of a session never known");
	check(!sessions.remove_toplevel("newer", "unknown"), "nor of a name never set");
	check(sessions.remove_toplevel("newer", "player"), "remove_toplevel forgets the name");
	check(sessions.find_toplevel("newer", "player") == nullptr
			&& sessions.find_toplevel("newer", "maximized") != nullptr,
		"and only that name");
	check(sessions.find("newer") != nullptr, "the session stays");

	AppSessionStore store(fresh_directory());
	check(store.save(sessions) && store.load() == sessions, "what was forgotten stays forgotten");
}

void test_set_and_rename() {
	AppSessions sessions;
	check(sessions.set_toplevel("one", "main", window_at(1)), "a new name is a change");
	check(!sessions.set_toplevel("one", "main", window_at(1)), "the same state again is none");
	check(sessions.set_toplevel("one", "main", window_at(2)), "another state is");
	check(sessions.find_toplevel("one", "main")->window.box.x == 2, "and replaces the first");

	sessions.set_toplevel("one", "other", window_at(3));
	check(sessions.rename_toplevel("one", "main", "primary"), "a rename is a change");
	check(sessions.find_toplevel("one", "main") == nullptr
			&& sessions.find_toplevel("one", "primary")->window.box.x == 2,
		"the state goes by the new name");
	check(sessions.rename_toplevel("one", "primary", "other")
			&& sessions.find_toplevel("one", "other")->window.box.x == 2
			&& sessions.find("one")->toplevels.size() == 1,
		"a name taken loses what it held");
	check(!sessions.rename_toplevel("one", "other", "other"), "the same name is no change");
	check(!sessions.rename_toplevel("none", "a", "b"), "a session never known changes nothing");
	check(sessions.rename_toplevel("one", "never-recorded", "other")
			&& sessions.find_toplevel("one", "other") == nullptr,
		"a window never recorded only clears the name it takes");
}

void test_text_and_ids() {
	check(restore::valid_text("main"), "a name is text");
	check(restore::valid_text("fen\xc3\xaatre"), "UTF-8 is");
	check(!restore::valid_text(""), "nothing is not");
	check(!restore::valid_text("\xff\xfe"), "bytes that are not UTF-8 are not");
	check(restore::valid_text(std::string(config::app_session_text_max_bytes, 'a')),
		"the longest allowed is");
	check(!restore::valid_text(std::string(config::app_session_text_max_bytes + 1, 'a')),
		"one more is not");

	std::set<std::string> ids;
	for (int i = 0; i < 64; i++) {
		std::string id = restore::new_session_id();
		check(restore::valid_text(id) && id.size() >= 32, "a new id is text of a length nobody guesses");
		ids.insert(id);
	}
	check(ids.size() == 64, "and no two are alike");
}

void test_holders() {
	SessionHolders holders;
	int first_client = 0;
	int second_client = 0;
	int first_session = 0;
	int second_session = 0;
	int third_session = 0;

	SessionHolders::Claim claim = holders.claim("app", {&first_client, &first_session});
	check(!claim.in_use && !claim.replaced.has_value(), "a session nobody holds is taken");
	check(holders.holder("app") == SessionHolders::Holder(&first_client, &first_session),
		"and held");

	claim = holders.claim("app", {&first_client, &second_session});
	check(claim.in_use && !claim.replaced.has_value(),
		"the same client asking again is the in_use error, not a takeover");
	check(holders.holder("app") == SessionHolders::Holder(&first_client, &first_session),
		"and the hold is the first's still");

	claim = holders.claim("app", {&second_client, &third_session});
	check(!claim.in_use && claim.replaced.has_value()
			&& *claim.replaced == SessionHolders::Holder(&first_client, &first_session),
		"another client takes it, and the one that held it is replaced");
	check(holders.holder("app") == SessionHolders::Holder(&second_client, &third_session),
		"the newer holds it");

	holders.release("app", &first_session);
	check(holders.holder("app").has_value(),
		"the replaced session going does not free what another holds");
	holders.release("app", &third_session);
	check(!holders.holder("app").has_value(), "the holder going frees it");
	claim = holders.claim("app", {&first_client, &first_session});
	check(!claim.in_use && !claim.replaced.has_value(), "and anyone may take it again");

	holders.claim("other", {&first_client, &second_session});
	check(holders.claim("other", {&second_client, &third_session}).replaced.has_value()
			&& !holders.claim("app", {&second_client, &third_session}).in_use,
		"sessions are held one by one: a client may hold any number");
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/app-sessions";
	std::error_code ec;
	std::filesystem::remove_all(root, ec);
	std::filesystem::create_directories(root, ec);

	test_round_trip();
	test_fields_are_checked();
	test_unreadable_file_is_set_aside();
	test_sessions_are_bounded();
	test_bounds_survive_a_round_trip();
	test_remove();
	test_set_and_rename();
	test_text_and_ids();
	test_holders();

	std::filesystem::remove_all(root, ec);
	return unit::summary();
}
