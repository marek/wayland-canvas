// Unit tests for src/remote/window_identity.cpp: the app id and the title the compositor is told
// for the screen as one window, a window one by one and the Mac's menu bar. Run via `meson test`
// (test 'remote-identity').

#include <string>
#include <string_view>

#include "check.h"
#include "remote/window_identity.h"

namespace {

using unit::check;
using namespace remote;

mac::Window window(std::string app, std::string bundle, std::string title) {
	mac::Window made;
	made.id = 7;
	made.pid = 400;
	made.app = std::move(app);
	made.bundle = std::move(bundle);
	made.title = std::move(title);
	return made;
}

bool slug_characters_only(std::string_view slugged) {
	for (const char letter : slugged) {
		const bool lower = letter >= 'a' && letter <= 'z';
		const bool digit = letter >= '0' && letter <= '9';
		if (!lower && !digit && letter != '-') {
			return false;
		}
	}
	return true;
}

void the_screen_as_one_window() {
	const WindowIdentity identity = screen_identity("mac-mini", "Mac mini");
	check(identity.app_id == "wayland-canvas-remote.mac-mini", "the screen's app id names the account");
	check(identity.title == "Mac mini", "the screen takes the account's name as its title");
}

void a_window_of_an_app_with_a_bundle_id() {
	const WindowIdentity identity = window_identity("mac-mini", window("Safari", "com.apple.Safari", "Apple"));
	check(identity.app_id == "wayland-canvas-remote.mac-mini.com.apple.Safari",
		"the bundle id is the app, as it is written");
	check(identity.title == "Apple", "the title is the window's");
}

void two_accounts_never_share_an_app() {
	const mac::Window safari = window("Safari", "com.apple.Safari", "Apple");
	check(window_identity("one", safari).app_id != window_identity("two", safari).app_id,
		"the same app of two accounts is two apps");
	check(window_identity("one", safari).app_id != "com.apple.Safari", "never a local app's id");
}

void an_app_with_no_bundle_id_is_slugged() {
	check(window_identity("m", window("Visual Studio Code", "", "t")).app_id
			== "wayland-canvas-remote.m.visual-studio-code", "lower case, a dash between words");
	check(window_identity("m", window("  Foo  --  Bar!! ", "", "t")).app_id
			== "wayland-canvas-remote.m.foo-bar", "a run of other characters is one dash, none at the ends");
	check(window_identity("m", window("Ünïcode App2", "", "t")).app_id
			== "wayland-canvas-remote.m.n-code-app2", "what is not ASCII is dropped like punctuation");
	check(window_identity("m", window("iTerm2", "", "t")).app_id == "wayland-canvas-remote.m.iterm2",
		"digits stay");
}

void a_slug_is_never_empty() {
	for (const char *app : {"", " ", "!!!", "日本語", "---"}) {
		const std::string id = window_identity("m", window(app, "", "t")).app_id;
		const std::string_view prefix = "wayland-canvas-remote.m.";
		check(id.starts_with(prefix) && id.size() > prefix.size(), std::string("not empty for '") + app + "'");
		check(slug_characters_only(id.substr(prefix.size())), std::string("only a-z, 0-9 and dashes for '") + app + "'");
	}
}

void a_slug_has_only_the_allowed_characters() {
	const std::string id = window_identity("m", window("Äpp_(beta) v1.2 / ß", "", "t")).app_id;
	check(slug_characters_only(id.substr(std::string_view("wayland-canvas-remote.m.").size())), "allowed characters: " + id);
}

void the_title_is_the_windows_else_the_apps_name() {
	check(window_identity("m", window("Notes", "com.apple.Notes", "Shopping")).title == "Shopping", "the window's title");
	check(window_identity("m", window("Notes", "com.apple.Notes", "")).title == "Notes", "no title: the app's name");
	check(!window_identity("m", window("", "", "")).title.empty(), "a window with neither still has a title");
}

void the_menu_bar() {
	const WindowIdentity identity = menu_bar_identity("mac-mini");
	check(identity.app_id == "wayland-canvas-remote.mac-mini.menubar", "the menu bar's app id");
	check(identity.title == "Menu bar", "the menu bar's title");
	check(identity.name == "menubar", "the menu bar is named menubar in the session");
}

void a_window_is_named_by_its_app_and_the_macs_id() {
	check(screen_identity("mac-mini", "Mac mini").name == "screen", "the screen is named screen in the session");
	check(window_identity("m", window("Safari", "com.apple.Safari", "Apple")).name == "com.apple.Safari:7",
		"a window of an app with a bundle id: the bundle id, a colon and the Mac's window id");
	check(window_identity("m", window("Visual Studio Code", "", "t")).name == "visual-studio-code:7",
		"an app with none: its slug, as in its app id");
	check(window_identity("m", window("Notes", "com.apple.Notes", "One")).name
			== window_identity("m", window("Notes", "com.apple.Notes", "Another")).name,
		"a retitled window keeps its name");
	mac::Window other = window("Notes", "com.apple.Notes", "t");
	other.id = 8;
	check(window_identity("m", window("Notes", "com.apple.Notes", "t")).name != window_identity("m", other).name,
		"two windows of one app have two names");
}

void the_macs_text_is_bounded_at_a_character() {
	const std::string prefix = "wayland-canvas-remote.m.";
	const std::string huge(10000, 'x');

	const WindowIdentity titled = window_identity("m", window("Notes", "com.apple.Notes", huge));
	check(titled.title == std::string(max_title_bytes, 'x'), "a 10000-byte title is cut to max_title_bytes");
	const std::string almost(max_title_bytes - 1, 'x');
	check(window_identity("m", window("Notes", "com.apple.Notes", almost + "\xc3\xa9" "tail")).title == almost,
		"a character straddling the cut goes whole");
	check(window_identity("m", window(huge, "", "")).title == std::string(max_title_bytes, 'x'),
		"an app's name taken as the title is cut too");
	check(screen_identity("m", huge).title == std::string(max_title_bytes, 'x'), "and so is the screen's");

	const WindowIdentity bundled = window_identity("m", window("Notes", std::string(10000, 'b'), "t"));
	check(bundled.app_id == prefix + std::string(max_app_bytes, 'b'), "a 10000-byte bundle id is cut in the app id");
	check(bundled.name == std::string(max_app_bytes, 'b') + ":7", "and in the name, which keeps the Mac's window id");
	const std::string bundle_almost(max_app_bytes - 1, 'b');
	check(window_identity("m", window("Notes", bundle_almost + "\xe6\x97\xa5", "t")).app_id == prefix + bundle_almost,
		"a bundle id's character straddling the cut goes whole");

	check(window_identity("m", window(huge, "", "t")).app_id == prefix + std::string(max_app_bytes, 'x'),
		"a slug is cut to max_app_bytes");
	check(window_identity("m", window(std::string(max_app_bytes - 1, 'a') + " b", "", "t")).app_id
			== prefix + std::string(max_app_bytes - 1, 'a'),
		"a slug cut after its dash has no dash at the end");

	const WindowIdentity both = window_identity("account", window(huge, huge, huge));
	check(both.title.size() + both.app_id.size() + both.name.size() < 4096,
		"what is told the compositor stays under a Wayland message");
}

} // namespace

int main() {
	the_screen_as_one_window();
	a_window_of_an_app_with_a_bundle_id();
	two_accounts_never_share_an_app();
	an_app_with_no_bundle_id_is_slugged();
	a_slug_is_never_empty();
	a_slug_has_only_the_allowed_characters();
	the_title_is_the_windows_else_the_apps_name();
	a_window_is_named_by_its_app_and_the_macs_id();
	the_macs_text_is_bounded_at_a_character();
	the_menu_bar();
	return unit::summary();
}
