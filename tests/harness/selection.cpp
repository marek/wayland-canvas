#include "harness/selection.h"

#include <fcntl.h>
#include <unistd.h>

#include <cstring>
#include <utility>

#include "core/server.h"
#include "core/wlr.h"
#include "harness/run.h"

// wlroots' own initializer for a data source the compositor itself offers (see
// apps/clipboard_image.cpp).
void wlr_data_source_init(wlr_data_source *source, const wlr_data_source_impl *impl);

namespace harness {

namespace {

// What the compositor offers as the selection that is not a client's.
struct OwnText {
	wlr_data_source base{};
	std::string text;
};
OwnText *own_text = nullptr;

int sends_asked = 0;
int answer_fd = -1;
std::string answer;

void send(wlr_data_source *source, const char *, int32_t fd) {
	auto *own = reinterpret_cast<OwnText *>(source);
	sends_asked++;
	if (write(fd, own->text.data(), own->text.size()) < 0) {
		// the reader went; nothing to say
	}
	close(fd);
}

void destroy(wlr_data_source *source) {
	delete reinterpret_cast<OwnText *>(source);
	own_text = nullptr;
}

} // namespace

void own_selection_text(std::string text) {
	static const wlr_data_source_impl impl = {.send = &send, .accept = nullptr, .destroy = &destroy};
	auto *own = new OwnText{};
	own->text = std::move(text);
	wlr_data_source_init(&own->base, &impl);
	for (const char *mime : {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain"}) {
		*static_cast<char **>(wl_array_add(&own->base.mime_types, sizeof(char *))) = strdup(mime);
	}
	own_text = own;
	wlr_seat_set_selection(server->seat, &own->base, wl_display_next_serial(server->display));
}

int selection_sends() {
	return sends_asked;
}

bool selection_is_own() {
	return own_text != nullptr && server->seat->selection_source == &own_text->base;
}

bool selection_is_a_clients() {
	return server->seat->selection_source != nullptr && !selection_is_own();
}

void ask_selection() {
	int fds[2];
	if (server->seat->selection_source == nullptr || pipe2(fds, O_CLOEXEC) != 0) {
		return;
	}
	fcntl(fds[0], F_SETFL, O_NONBLOCK);
	answer_fd = fds[0];
	answer.clear();
	wlr_data_source_send(server->seat->selection_source, "text/plain;charset=utf-8", fds[1]);
}

bool selection_read() {
	char buffer[256];
	while (answer_fd >= 0) {
		ssize_t n = read(answer_fd, buffer, sizeof buffer);
		if (n > 0) {
			answer.append(buffer, static_cast<std::size_t>(n));
		} else if (n == 0) {
			close(answer_fd);
			answer_fd = -1;
		} else {
			return false;
		}
	}
	return true;
}

const std::string &selection_text() {
	return answer;
}

} // namespace harness
