#include "remote/mac_windows.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <expected>
#include <format>

#include "remote/check_text.h"
#include "remote/mac/icon_cache.h"
#include "remote/mac/scripts.h"
#include "remote/sentences.h"

namespace remote {

namespace {

// The first line takes the Mac a second or two; a script that has printed none by now is not
// going to.
constexpr unsigned first_line_ms = 20000;

} // namespace

MacWindows::MacWindows(Children &children, MacShell &shell, const SshTarget &target, wl::Display &display,
		wl::AppSession *app_session, std::string account_id, RfbLink &link, Keys keys,
		EndingProbe &ending, MacWindowsEvents &events)
	: account_id_(std::move(account_id)), display_(display), app_session_(app_session), link_(link),
	  keys_(keys), ending_(ending), events_(events),
	  icons_(mac::icon_cache_directory(account_id_),
		[&shell](std::string command, std::string input, mac::AppIcons::Reply reply) {
			shell.run(std::move(command), std::move(input), std::move(reply));
		}),
	  hold_(link_, *this, clock_), off_screen_(*this, restore_clock_), commands_(shell, *this),
	  popups_(display_, cut_, RemotePopupInput{hold_, pointer_, keys_, events_}, [this](std::int64_t id) -> const wl::Window * {
		const RemoteWindow *open = window(id);
		return open != nullptr ? &open->window() : nullptr;
	}) {
	deadline_.after(first_line_ms, [this] { lose("the window list script printed nothing in time"); });
	const mac::Command script = mac::window_list_command();
	command_ = std::make_unique<LineCommand>(children, command_argv(target, script.line), script.input, *this);
}

MacWindows::~MacWindows() {
	release_surfaces();
}

RemoteWindow *MacWindows::window(std::int64_t id) const {
	const auto found = windows_.find(id);
	return found != windows_.end() ? found->second.get() : nullptr;
}

// An empty line is the script saying it is still there.
void MacWindows::line(std::string text) {
	if (lost_ || text.empty()) {
		return;
	}
	std::expected<mac::WindowList, mac::Refused> list = mac::parse_window_list(text);
	if (!list) {
		lose("the window list was refused: " + list.error().reason);
		return;
	}
	deadline_.cancel();
	list_ = std::move(*list);
	classes_ = mac::classify(*list_);
	popups_.listed(*list_, classes_);
	if (picture_seen_) {
		apply();
	}
	if (!lost_) {
		hold_.list_changed();
	}
}

void MacWindows::ended(std::string error_text, int exit_status) {
	if (lost_) {
		return;
	}
	const std::string detail = !error_text.empty() ? error_text
		: exit_status > 0 ? std::format("it exited with status {}", exit_status) : "it was ended";
	lose("the window list script ended: " + detail);
}

bool MacWindows::in_front(std::int64_t window) const {
	if (!list_ || classes_.windows.empty()) {
		return false;
	}
	return list_->windows[classes_.windows.front()].id == window;
}

// A window the Mac no longer lists cannot be raised: the hold is told so once the call is over.
// The raise is for the hold's wait, so it runs only while the hold still waits for it.
void MacWindows::raise(std::int64_t window) {
	const RemoteWindow *open = this->window(window);
	if (open == nullptr) {
		gone_.after(0, [this, window] { hold_.raised(window, false); });
		return;
	}
	commands_.raise(open->pid(), window, [this, window] { return hold_.waiting_for(window); });
}

void MacWindows::raise_answered(std::int64_t window, bool worked) {
	hold_.raised(window, worked);
	off_screen_.raise_answered(window, worked);
}

void MacWindows::activation_told(std::int64_t window, bool activated) {
	off_screen_.configured(window, activated);
}

void MacWindows::minimize(std::int64_t window) {
	if (RemoteWindow *open = this->window(window); open != nullptr) {
		open->minimize();
	}
}

void MacWindows::show_again(std::int64_t window) {
	if (RemoteWindow *open = this->window(window); open != nullptr) {
		open->activate(display_.last_serial());
	}
}

// The same raise the hold asks for, which brings a minimized window back as well. No wait ends it:
// it runs whenever its turn comes.
void MacWindows::restore_on_mac(std::int64_t window) {
	if (const RemoteWindow *open = this->window(window); open != nullptr) {
		commands_.raise(open->pid(), window);
	}
}

void MacWindows::close_requested(std::int64_t window) {
	const auto entry = std::ranges::find(wanted_, window, &Entry::id);
	if (entry == wanted_.end() || entry->menu_bar || !closing_.insert(window).second) {
		return;
	}
	ending_.ask([this, token = life_.token(), window](bool ending) {
		if (token.expired()) {
			return;
		}
		if (ending) {
			closing_.erase(window);
			events_.windows_ending();
			return;
		}
		close_on_mac(window);
	});
}

// The window may be gone by the time the compositor has answered: the Mac has closed it already.
void MacWindows::close_on_mac(std::int64_t window) {
	const auto entry = std::ranges::find(wanted_, window, &Entry::id);
	if (entry == wanted_.end()) {
		closing_.erase(window);
		return;
	}
	commands_.close(entry->pid, window);
}

// A refusal for a window that is no longer here is the Mac having closed it already.
void MacWindows::close_answered(std::int64_t window, const mac::Reply &reply) {
	closing_.erase(window);
	if (reply.ok) {
		return;
	}
	std::fprintf(stderr, "wayland-canvas-remote: %s: the Mac did not close window %lld: %s\n",
		account_id_.c_str(), static_cast<long long>(window), bounded_line(reply.reason, max_reason_bytes).c_str());
	if (!list_ || this->window(window) == nullptr) {
		return;
	}
	const auto listed = std::ranges::find(list_->windows, window, &mac::Window::id);
	if (listed == list_->windows.end()) {
		return;
	}
	events_.close_refused(close_refused_sentence(window_words(listed->app, listed->title), reply.reason));
}

void MacWindows::resize_requested(std::int64_t window, int width, int height) {
	const auto entry = std::ranges::find(wanted_, window, &Entry::id);
	if (entry == wanted_.end() || entry->menu_bar) {
		return;
	}
	Resize &resize = resizes_[window];
	if (resize.in_flight) {
		resize.pending = wl::Size{width, height};
		return;
	}
	resize.in_flight = true;
	commands_.resize(entry->pid, window, width, height);
}

// A refused size takes the window back to the Mac's, and drops the size that waited.
void MacWindows::resize_answered(std::int64_t window, const mac::Reply &reply) {
	const auto found = resizes_.find(window);
	if (found == resizes_.end()) {
		return;
	}
	const std::optional<wl::Size> next = found->second.pending;
	resizes_.erase(found);
	if (!reply.ok) {
		std::fprintf(stderr, "wayland-canvas-remote: %s: the Mac did not resize window %lld: %s\n",
			account_id_.c_str(), static_cast<long long>(window), bounded_line(reply.reason, max_reason_bytes).c_str());
		if (RemoteWindow *open = this->window(window); open != nullptr) {
			open->use_mac_size();
		}
		return;
	}
	if (next) {
		resize_requested(window, next->width, next->height);
	}
}

void MacWindows::lose(std::string why) {
	if (lost_) {
		return;
	}
	lost_ = true;
	deadline_.cancel();
	release_surfaces();
	// the command's own callback may be what called, and it may be destroyed there
	command_.reset();
	events_.windows_lost(std::move(why));
}

// The popups go top down and then the windows, each letting go of the keys and buttons it holds;
// what the hold kept back goes after them, as nothing is left to be waited for.
void MacWindows::release_surfaces() {
	popups_.close_all();
	windows_.clear();
	hold_.flush();
}

void MacWindows::picture(const rfb::Framebuffer &screen, std::span<const rfb::Rect> damage) {
	if (lost_) {
		return;
	}
	if (!picture_seen_) {
		picture_seen_ = true;
		if (list_) {
			apply();
		}
		return;
	}
	if (list_) {
		show(cut_.update(screen, damage, std::chrono::steady_clock::now()));
	}
}

std::vector<MacWindows::Entry> MacWindows::entries_of(const mac::WindowList &list,
		const mac::Classification &classes) const {
	std::vector<Entry> entries;
	for (const std::size_t index : classes.windows) {
		const mac::Window &window = list.windows[index];
		entries.push_back({window.id, window.pid, window_identity(account_id_, window),
			{window.bundle, window.app, window.pid}, false, false});
	}
	for (const std::size_t index : classes.hidden) {
		const mac::Window &window = list.windows[index];
		entries.push_back({window.id, window.pid, window_identity(account_id_, window),
			{window.bundle, window.app, window.pid}, false, true});
	}
	if (classes.menu_bar.has_value()) {
		const int pid = list.windows[classes.menu_bar->windows.front()].pid;
		entries.push_back({classes.menu_bar->id, pid, menu_bar_identity(account_id_), {}, true});
	}
	return entries;
}

// A list that has no display to cut from, or whose main display is not the picture, is no list
// the windows can be cut by: the screen shows as one window and says why. A locked Mac is shown
// as the screen whatever the list says of its displays.
void MacWindows::apply() {
	const rfb::Framebuffer &screen = link_.screen();
	const std::expected<int, std::string> scale = picture_scale(*list_, screen);
	if (!scale && !classes_.locked) {
		lose("the window list was refused: " + scale.error());
		return;
	}
	if (scale) {
		events_.windows_scale(*scale);
	}
	const std::vector<WindowChange> changes = cut_.arrange(*list_, classes_, screen, std::chrono::steady_clock::now());
	wanted_ = entries_of(*list_, classes_);
	prune();
	if (classes_.locked) {
		tell_off_screen();
		if (verdict_ != Verdict::locked) {
			verdict_ = Verdict::locked;
			events_.windows_locked();
		}
		return;
	}
	if (verdict_ != Verdict::windows) {
		verdict_ = Verdict::windows;
		events_.windows_shown();
	}
	for (const Entry &entry : wanted_) {
		if (RemoteWindow *open = window(entry.id); open != nullptr) {
			open->retitle(entry.identity.title);
		}
	}
	show(changes);
	tell_off_screen();
}

void MacWindows::show(std::span<const WindowChange> changes) {
	for (const WindowChange &change : changes) {
		if (popups_.show(change)) {
			continue;
		}
		const auto entry = std::ranges::find(wanted_, change.window, &Entry::id);
		const WindowImage *image = cut_.image(change.window);
		if (entry == wanted_.end() || image == nullptr) {
			continue;
		}
		window_of(*entry).show(*image, change);
	}
	prune();
}

// A window is open while the Mac lists it as one and the screen shows some of it, and the popups
// that hang on it close before it does.
void MacWindows::prune() {
	popups_.apply();
	std::erase_if(windows_, [this](const auto &open) {
		return cut_.image(open.first) == nullptr || !std::ranges::contains(wanted_, open.first, &Entry::id);
	});
}

void MacWindows::tell_off_screen() {
	std::vector<WindowStanding> standing;
	for (const Entry &entry : wanted_) {
		if (!entry.menu_bar && window(entry.id) != nullptr) {
			standing.push_back({entry.id, entry.hidden});
		}
	}
	off_screen_.list(standing);
}

RemoteWindow &MacWindows::window_of(const Entry &entry) {
	std::unique_ptr<RemoteWindow> &open = windows_[entry.id];
	if (open == nullptr) {
		const RemoteWindowInput input{
			.hold = hold_, .pointer = pointer_, .keys = keys_, .requests = *this, .raises = !entry.menu_bar};
		const wl::Identity identity{.title = entry.identity.title, .app_id = entry.identity.app_id,
			.session = app_session_, .name = entry.identity.name};
		open = std::make_unique<RemoteWindow>(display_, entry.id, entry.pid, identity, cut_, input, events_);
		if (!entry.menu_bar) {
			ask_for_icon(entry);
		}
	}
	return *open;
}

void MacWindows::ask_for_icon(const Entry &entry) {
	icons_.icons_for(entry.app, [this, id = entry.id](std::shared_ptr<const mac::IconSet> icons) {
		RemoteWindow *open = window(id);
		if (icons != nullptr && open != nullptr) {
			open->set_icon(icons->icons());
		}
	});
}

} // namespace remote
