// A client of src/remote/wayland/ for the scenarios: one remote_drawn or screen
// window with a known picture (remote-pattern.h), and a line on stdout for
// everything the library tells it.
//
//   --role remote_drawn|screen   the window's role (remote_drawn)
//   --size W,H                   the picture's size in pixels (320,200)
//   --scale N                    the picture's density, 1 or 2 (1)
//   --title TEXT                 the window's title (remote-window)
//   --background RRGGBB          the colour of the bars
//   --damage X,Y,W,H             SIGUSR1 repaints this rectangle of the picture
//   --popup X,Y,W,H              a left press in the window opens a popup of W x H
//                                logical pixels with its corner at X,Y
//   --cursor SIZE,HOT_X,HOT_Y,SCALE  the pointer's image over the window
//   --own TEXT                   makes TEXT the selection once the window has
//                                the keyboard
//   --print-selection            prints the text of every selection offered
//
// SIGUSR2 asks for fullscreen and, asked again, to leave it. SIGHUP closes the
// popup, as a chosen menu item does (POPUP CLOSED). SIGTERM ends it.
//
// Prints, one line each (a popup's carry the word POPUP first): CONFIGURE <w> <h>
// <fullscreen> <maximized> <activated>, CLOSE, ENTER <x> <y>, LEAVE, MOTION <x> <y>,
// BUTTON <code> <1|0> <serial>, SCROLL <vertical|horizontal> <steps>, KEYBOARD
// ENTER and, when keys are held as it comes in, KEYBOARD HELD <evdev codes>, KEYBOARD
// LEAVE <held>, KEY <code> <keysym> <1|0> <modifiers or none> each
// followed by STATE <code> <xkb code> <keysym> <modifiers or none> as the key's own
// xkb state has them, and a popup's DONE. Of the display: REPEAT <rate> <delay>,
// SELECTION OFFER <1|0>, SELECTION TEXT <text>, SELECTION OWNED, SELECTION LOST and
// LOST <reason>.
#include <array>
#include <charconv>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <glib-unix.h>
#include <glib.h>
#include <linux/input-event-codes.h>
#include <memory>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <vector>
#include <xkbcommon/xkbcommon.h>
#include "remote-pattern.h"
#include "remote/wayland/display.h"
#include "remote/wayland/popup.h"
#include "remote/wayland/window.h"

using namespace remote::wl;

namespace {

template <typename... Args>
void say(std::format_string<Args...> format, Args &&...args) {
	std::println(format, std::forward<Args>(args)...);
	std::fflush(stdout);
}

struct Options {
	Role role = Role::remote_drawn;
	Size size{320, 200};
	int scale = 1;
	std::string title = "remote-window";
	std::uint32_t background = 0;
	std::optional<Rect> damage;
	std::optional<Rect> popup;
	std::optional<std::array<int, 4>> cursor;
	std::optional<std::string> own;
	bool print_selection = false;
};

std::optional<std::vector<int>> numbers(std::string_view text, std::size_t count) {
	std::vector<int> values;
	while (!text.empty()) {
		int value = 0;
		auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
		if (error != std::errc{}) {
			return std::nullopt;
		}
		values.push_back(value);
		text.remove_prefix(static_cast<std::size_t>(end - text.data()));
		if (!text.empty() && text.front() != ',') {
			return std::nullopt;
		}
		text = text.substr(text.empty() ? 0 : 1);
	}
	return values.size() == count ? std::optional(values) : std::nullopt;
}

std::optional<Rect> rect_of(std::string_view text) {
	auto values = numbers(text, 4);
	if (!values) {
		return std::nullopt;
	}
	return Rect{(*values)[0], (*values)[1], (*values)[2], (*values)[3]};
}

std::optional<Options> parse(int argc, char **argv) {
	Options options;
	for (int i = 1; i < argc; i += 2) {
		std::string_view name = argv[i];
		if (name == "--print-selection") {
			options.print_selection = true;
			i--;
			continue;
		}
		if (i + 1 >= argc) {
			return std::nullopt;
		}
		std::string_view value = argv[i + 1];
		if (name == "--role") {
			if (value != "remote_drawn" && value != "screen") {
				return std::nullopt;
			}
			options.role = value == "screen" ? Role::screen : Role::remote_drawn;
		} else if (name == "--size") {
			auto values = numbers(value, 2);
			if (!values) {
				return std::nullopt;
			}
			options.size = {(*values)[0], (*values)[1]};
		} else if (name == "--scale") {
			options.scale = std::atoi(argv[i + 1]);
		} else if (name == "--title") {
			options.title = value;
		} else if (name == "--background") {
			options.background = static_cast<std::uint32_t>(std::strtoul(argv[i + 1], nullptr, 16));
		} else if (name == "--damage") {
			options.damage = rect_of(value);
			if (!options.damage) {
				return std::nullopt;
			}
		} else if (name == "--popup") {
			options.popup = rect_of(value);
			if (!options.popup) {
				return std::nullopt;
			}
		} else if (name == "--cursor") {
			auto values = numbers(value, 4);
			if (!values) {
				return std::nullopt;
			}
			options.cursor = {(*values)[0], (*values)[1], (*values)[2], (*values)[3]};
		} else if (name == "--own") {
			options.own = std::string(value);
		} else {
			return std::nullopt;
		}
	}
	if (options.size.width <= 0 || options.size.height <= 0 || options.scale < 1 || options.scale > 2) {
		return std::nullopt;
	}
	return options;
}

std::string modifiers_text(const Modifiers &modifiers) {
	std::string text;
	auto add = [&text](bool held, const char *name) {
		if (!held) {
			return;
		}
		text += text.empty() ? "" : "+";
		text += name;
	};
	add(modifiers.shift, "shift");
	add(modifiers.ctrl, "ctrl");
	add(modifiers.alt, "alt");
	add(modifiers.logo, "logo");
	add(modifiers.caps_lock, "caps");
	add(modifiers.num_lock, "num");
	return text.empty() ? "none" : text;
}

// The modifiers an xkb state holds, as the library reads them off the keyboard's.
Modifiers state_modifiers(xkb_state *state) {
	auto active = [state](const char *name) {
		return xkb_state_mod_name_is_active(state, name, XKB_STATE_MODS_EFFECTIVE) > 0;
	};
	return {
		.shift = active(XKB_MOD_NAME_SHIFT),
		.ctrl = active(XKB_MOD_NAME_CTRL),
		.alt = active(XKB_MOD_NAME_ALT),
		.logo = active(XKB_MOD_NAME_LOGO),
		.caps_lock = active(XKB_MOD_NAME_CAPS),
		.num_lock = active(XKB_MOD_NAME_NUM),
	};
}

// The seat's events of a window or of a popup, as lines.
template <typename Events>
class Reporting : public Events {
public:
	explicit Reporting(std::string prefix) : prefix_(std::move(prefix)) {
	}

	void pointer_enter(Point at) override {
		say("{}ENTER {:.1f} {:.1f}", prefix_, at.x, at.y);
	}
	void pointer_leave() override {
		say("{}LEAVE", prefix_);
	}
	void pointer_motion(Point at) override {
		say("{}MOTION {:.1f} {:.1f}", prefix_, at.x, at.y);
	}
	void pointer_button(std::uint32_t button, bool pressed, std::uint32_t serial) override {
		say("{}BUTTON {} {} {}", prefix_, button, pressed ? 1 : 0, serial);
	}
	void scroll(Axis axis, int steps) override {
		say("{}SCROLL {} {}", prefix_, axis == Axis::vertical ? "vertical" : "horizontal", steps);
	}
	void keyboard_enter(std::span<const std::uint32_t> held) override {
		say("{}KEYBOARD ENTER", prefix_);
		if (held.empty()) {
			return;
		}
		std::string codes;
		for (std::uint32_t code : held) {
			codes += std::format(" {}", code);
		}
		say("{}KEYBOARD HELD{}", prefix_, codes);
	}
	void keyboard_leave(std::span<const std::uint32_t> held) override {
		say("{}KEYBOARD LEAVE {}", prefix_, held.size());
	}
	void key(const Key &key) override {
		say("{}KEY {} 0x{:x} {} {}", prefix_, key.code, key.keysym, key.pressed ? 1 : 0,
			modifiers_text(key.modifiers));
		say("{}STATE {} {} 0x{:x} {}", prefix_, key.code, key.xkb_code,
			xkb_state_key_get_one_sym(key.state, key.xkb_code),
			modifiers_text(state_modifiers(key.state)));
	}

protected:
	std::string prefix_;
};

class App : public DisplayEvents {
public:
	App(Options options) :
		options_(std::move(options)),
		window_report_(*this),
		popup_report_(*this),
		loop_(g_main_loop_new(nullptr, false), g_main_loop_unref) {
	}

	int run() {
		auto display = Display::connect(*this);
		if (!display) {
			std::println(stderr, "remote-window-client: {}", display.error());
			return 1;
		}
		display_ = std::move(*display);
		open_window();
		g_unix_signal_add(SIGTERM, quit_on_signal, this);
		g_unix_signal_add(SIGUSR1, damage_on_signal, this);
		g_unix_signal_add(SIGUSR2, fullscreen_on_signal, this);
		g_unix_signal_add(SIGHUP, close_popup_on_signal, this);
		g_main_loop_run(loop_.get());
		popup_.reset();
		window_.reset();
		return exit_code_;
	}

	void connection_lost(std::string reason) override {
		say("LOST {}", reason);
		exit_code_ = 1;
		quit();
	}
	void repeat_info(int rate, int delay_ms) override {
		say("REPEAT {} {}", rate, delay_ms);
	}
	void selection_changed(bool offers_text) override {
		say("SELECTION OFFER {}", offers_text ? 1 : 0);
		if (!offers_text || !options_.print_selection) {
			return;
		}
		display_->read_clipboard([](std::optional<std::string> text) {
			say("SELECTION TEXT {}", text.value_or("<none>"));
		});
	}
	void selection_lost() override {
		say("SELECTION LOST");
	}

	void quit() {
		g_main_loop_quit(loop_.get());
	}

	void close_popup() {
		if (popup_) {
			popup_.reset();
			say("POPUP CLOSED");
		}
	}

	void window_pressed(std::uint32_t serial) {
		if (!options_.popup || popup_) {
			return;
		}
		const Rect &box = *options_.popup;
		popup_pixels_ = painted({box.width * options_.scale, box.height * options_.scale});
		popup_ = std::make_unique<Popup>(*display_, *window_,
			Point{static_cast<double>(box.x), static_cast<double>(box.y)}, popup_pixels_.image,
			options_.scale, popup_report_, serial);
	}

	void window_has_keyboard() {
		if (!options_.own || owned_) {
			return;
		}
		owned_ = true;
		display_->own_clipboard(*options_.own);
		say("SELECTION OWNED");
	}

	void popup_done() {
		popup_.reset();
	}

private:
	// The picture's pixels and the view of them the library takes.
	struct Painted {
		std::vector<std::uint32_t> pixels;
		Image image;
	};

	static Painted painted(Size size) {
		Painted painted;
		painted.pixels.resize(static_cast<std::size_t>(size.width) * size.height);
		for (int y = 0; y < size.height; y++) {
			for (int x = 0; x < size.width; x++) {
				painted.pixels[static_cast<std::size_t>(y) * size.width + x] =
					remote_pattern(x, y, size.width, size.height);
			}
		}
		painted.image = {painted.pixels.data(), size.width, size.height, 0};
		return painted;
	}

	class WindowReport : public Reporting<WindowEvents> {
	public:
		explicit WindowReport(App &app) : Reporting(""), app_(app) {
		}
		void configure(const Configure &configure) override {
			say("CONFIGURE {} {} {} {} {}", configure.size.width, configure.size.height,
				configure.fullscreen ? 1 : 0, configure.maximized ? 1 : 0,
				configure.activated ? 1 : 0);
		}
		void close() override {
			say("CLOSE");
			app_.quit();
		}
		void pointer_button(std::uint32_t button, bool pressed, std::uint32_t serial) override {
			Reporting::pointer_button(button, pressed, serial);
			if (pressed && button == BTN_LEFT) {
				app_.window_pressed(serial);
			}
		}
		void keyboard_enter(std::span<const std::uint32_t> held) override {
			Reporting::keyboard_enter(held);
			app_.window_has_keyboard();
		}

	private:
		App &app_;
	};

	class PopupReport : public Reporting<PopupEvents> {
	public:
		explicit PopupReport(App &app) : Reporting("POPUP "), app_(app) {
		}
		void configure(Rect placed) override {
			say("POPUP CONFIGURE {} {} {} {}", placed.x, placed.y, placed.width, placed.height);
		}
		void done() override {
			say("POPUP DONE");
			app_.popup_done();
		}

	private:
		App &app_;
	};

	static gboolean quit_on_signal(gpointer data) {
		static_cast<App *>(data)->quit();
		return G_SOURCE_REMOVE;
	}
	static gboolean damage_on_signal(gpointer data) {
		static_cast<App *>(data)->repaint();
		return G_SOURCE_CONTINUE;
	}
	static gboolean fullscreen_on_signal(gpointer data) {
		static_cast<App *>(data)->toggle_fullscreen();
		return G_SOURCE_CONTINUE;
	}
	static gboolean close_popup_on_signal(gpointer data) {
		static_cast<App *>(data)->close_popup();
		return G_SOURCE_CONTINUE;
	}

	void open_window() {
		window_ = std::make_unique<Window>(*display_, options_.role, window_report_);
		window_->set_title(options_.title);
		window_->set_app_id("remote-window-client");
		window_->set_background(options_.background);
		if (options_.cursor) {
			set_cursor(*options_.cursor);
		}
		Size size{options_.size.width, options_.size.height};
		picture_ = painted(size);
		if (!window_->show(picture_.image, options_.scale, {})) {
			std::println(stderr, "remote-window-client: no buffer for the picture");
			exit_code_ = 1;
			quit();
		}
	}

	// A square cursor of opaque red.
	void set_cursor(const std::array<int, 4> &shape) {
		auto [size, hot_x, hot_y, scale] = shape;
		cursor_pixels_.assign(static_cast<std::size_t>(size) * size, 0xffcc2222);
		display_->set_cursor({.width = size, .height = size, .hot_x = hot_x, .hot_y = hot_y,
			.scale = scale, .argb = cursor_pixels_});
	}

	void repaint() {
		if (!options_.damage) {
			return;
		}
		Rect rect = *options_.damage;
		for (int y = rect.y; y < rect.y + rect.height; y++) {
			for (int x = rect.x; x < rect.x + rect.width; x++) {
				picture_.pixels[static_cast<std::size_t>(y) * picture_.image.width + x] =
					remote_damage_colour;
			}
		}
		window_->show(picture_.image, options_.scale, std::span(&rect, 1));
		say("REPAINTED");
	}

	void toggle_fullscreen() {
		fullscreen_ = !fullscreen_;
		window_->set_fullscreen(fullscreen_);
	}

	Options options_;
	WindowReport window_report_;
	PopupReport popup_report_;
	std::unique_ptr<GMainLoop, void (*)(GMainLoop *)> loop_;
	std::unique_ptr<Display> display_;
	std::unique_ptr<Window> window_;
	std::unique_ptr<Popup> popup_;
	Painted picture_;
	Painted popup_pixels_;
	std::vector<std::uint32_t> cursor_pixels_;
	bool owned_ = false;
	bool fullscreen_ = false;
	int exit_code_ = 0;
};

} // namespace

int main(int argc, char **argv) {
	std::optional<Options> options = parse(argc, argv);
	if (!options) {
		std::println(stderr,
			"usage: remote-window-client [--role remote_drawn|screen] [--size W,H] [--scale N]"
			" [--title T] [--background RRGGBB] [--damage X,Y,W,H] [--popup X,Y,W,H]"
			" [--cursor SIZE,HOT_X,HOT_Y,SCALE] [--own TEXT] [--print-selection]");
		return 2;
	}
	return App(std::move(*options)).run();
}
