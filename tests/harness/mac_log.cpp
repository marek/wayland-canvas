#include "harness/mac_log.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <set>
#include <string_view>
#include "harness/files.h"

namespace harness {

namespace {

bool truth(const char *word) {
	return std::string_view(word) == "true";
}

std::optional<MacEvent> parse_line(const std::string &line) {
	MacEvent event;
	char flag[8] = {};
	if (std::sscanf(line.c_str(), "{\"type\": \"pointer\", \"x\": %d, \"y\": %d, \"buttons\": %d}", &event.x,
			&event.y, &event.buttons) == 3) {
		return event;
	}
	if (std::sscanf(line.c_str(), "{\"type\": \"key\", \"keysym\": %u, \"down\": %7[a-z]}", &event.keysym, flag) == 2) {
		event.kind = MacEvent::Kind::key;
		event.down = truth(flag);
		return event;
	}
	if (std::sscanf(line.c_str(), "{\"type\": \"raise\", \"pid\": %d, \"window\": %d, \"ok\": %7[a-z]}", &event.pid,
			&event.window, flag) == 3) {
		event.kind = MacEvent::Kind::raise;
		event.ok = truth(flag);
		return event;
	}
	if (std::sscanf(line.c_str(), "{\"type\": \"close\", \"pid\": %d, \"window\": %d, \"ok\": %7[a-z]}", &event.pid,
			&event.window, flag) == 3) {
		event.kind = MacEvent::Kind::close;
		event.ok = truth(flag);
		return event;
	}
	if (std::sscanf(line.c_str(),
			"{\"type\": \"resize\", \"pid\": %d, \"window\": %d, \"width\": %d, \"height\": %d, \"ok\": %7[a-z]}",
			&event.pid, &event.window, &event.width, &event.height, flag) == 5) {
		event.kind = MacEvent::Kind::resize;
		event.ok = truth(flag);
		return event;
	}
	return std::nullopt;
}

} // namespace

std::vector<MacEvent> mac_events(const std::string &path) {
	std::vector<MacEvent> events;
	const std::string text = read_text(path);
	std::string_view rest = text;
	while (!rest.empty()) {
		const std::size_t end = rest.find('\n');
		const std::string line(rest.substr(0, end));
		rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
		if (std::optional<MacEvent> event = parse_line(line)) {
			events.push_back(*event);
		}
	}
	return events;
}

bool keys_hold(const std::vector<MacEvent> &events, std::size_t from, const KeyRun &run) {
	KeyRun keys;
	for (std::size_t i = from; i < events.size(); i++) {
		if (events[i].kind == MacEvent::Kind::key) {
			keys.emplace_back(events[i].keysym, events[i].down);
		}
	}
	for (std::size_t at = 0; at + run.size() <= keys.size(); at++) {
		if (std::equal(run.begin(), run.end(), keys.begin() + static_cast<std::ptrdiff_t>(at))) {
			return true;
		}
	}
	return false;
}

bool pointer_was(const std::vector<MacEvent> &events, std::size_t from, int x, int y, int buttons, int slack) {
	for (std::size_t i = from; i < events.size(); i++) {
		const MacEvent &event = events[i];
		if (event.kind == MacEvent::Kind::pointer && std::abs(event.x - x) <= slack && std::abs(event.y - y) <= slack
				&& event.buttons == buttons) {
			return true;
		}
	}
	return false;
}

bool pointer_then(const std::vector<MacEvent> &events, std::size_t from, int x, int y, int held, int then) {
	for (std::size_t i = from; i < events.size(); i++) {
		const MacEvent &event = events[i];
		if (event.kind == MacEvent::Kind::pointer && event.buttons == held && std::abs(event.x - x) <= 1
				&& std::abs(event.y - y) <= 1) {
			return pointer_was(events, i + 1, x, y, then);
		}
	}
	return false;
}

bool all_let_go(const std::vector<MacEvent> &events, std::size_t from) {
	std::set<unsigned> down;
	int buttons = 0;
	for (std::size_t i = from; i < events.size(); i++) {
		const MacEvent &event = events[i];
		if (event.kind == MacEvent::Kind::pointer) {
			buttons = event.buttons;
		} else if (event.kind == MacEvent::Kind::key) {
			if (event.down) {
				down.insert(event.keysym);
			} else {
				down.erase(event.keysym);
			}
		}
	}
	return down.empty() && buttons == 0;
}

int pointers_with(const std::vector<MacEvent> &events, std::size_t from, int buttons) {
	int count = 0;
	for (std::size_t i = from; i < events.size(); i++) {
		count += events[i].kind == MacEvent::Kind::pointer && events[i].buttons == buttons;
	}
	return count;
}

bool pointers_all_at(const std::vector<MacEvent> &events, std::size_t from, int x, int y, int slack) {
	for (std::size_t i = from; i < events.size(); i++) {
		const MacEvent &event = events[i];
		if (event.kind == MacEvent::Kind::pointer && (std::abs(event.x - x) > slack || std::abs(event.y - y) > slack)) {
			return false;
		}
	}
	return true;
}

} // namespace harness
