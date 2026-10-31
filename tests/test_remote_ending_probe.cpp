// Unit test for src/remote/ending_probe.cpp: whether the compositor says its session is ending,
// asked of a control socket stood in for by a server of its own. Run via `meson test` (test
// 'remote-ending-probe').
#include <glib.h>
#include <gio/gio.h>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "check.h"
#include "remote/ending_probe.h"

namespace {

using unit::check;
using namespace remote;
namespace fsys = std::filesystem;

constexpr int wait_ms = 10000;
// longer than the probe gives a socket to answer
constexpr int silence_ms = 3500;

// Runs the default main context until `done` holds; false when it does not in time. Polls rather
// than blocks: with nothing under way no source would ever wake the loop to see the deadline.
bool wait_for(const std::function<bool()> &done, int timeout_ms = wait_ms) {
	const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
	while (!done() && std::chrono::steady_clock::now() < until) {
		if (!g_main_context_iteration(nullptr, FALSE)) {
			g_usleep(1000);
		}
	}
	return done();
}

// What the stand-in compositor does with a request line.
struct Behaviour {
	std::mutex lock;
	std::string reply;     // the line it answers with; none when `silent`
	bool silent = false;   // reads the request and holds the connection without answering
	std::string requested; // the last request line it read
};

// A control socket that reads one request line and answers as `behaviour` says.
class Compositor {
public:
	explicit Compositor(const std::string &path) : service_(g_threaded_socket_service_new(4)) {
		const std::unique_ptr<GSocketAddress, decltype(&g_object_unref)> address(
			g_unix_socket_address_new(path.c_str()), g_object_unref);
		GError *error = nullptr;
		listening_ = g_socket_listener_add_address(G_SOCKET_LISTENER(service_), address.get(),
			G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_DEFAULT, nullptr, nullptr, &error);
		if (error != nullptr) {
			g_error_free(error);
		}
		g_signal_connect(service_, "run", G_CALLBACK(serve), &behaviour);
		g_socket_service_start(G_SOCKET_SERVICE(service_));
	}
	~Compositor() {
		g_socket_service_stop(G_SOCKET_SERVICE(service_));
		g_socket_listener_close(G_SOCKET_LISTENER(service_));
		g_object_unref(service_);
	}
	Compositor(const Compositor &) = delete;
	Compositor &operator=(const Compositor &) = delete;

	bool listening() const { return listening_; }

	Behaviour behaviour;

private:
	static gboolean serve(GThreadedSocketService *, GSocketConnection *connection, GObject *,
			gpointer data) {
		auto *behaviour = static_cast<Behaviour *>(data);
		GDataInputStream *lines = g_data_input_stream_new(
			g_io_stream_get_input_stream(G_IO_STREAM(connection)));
		char *line = g_data_input_stream_read_line(lines, nullptr, nullptr, nullptr);
		std::string reply;
		bool silent = false;
		{
			const std::lock_guard<std::mutex> guard(behaviour->lock);
			behaviour->requested = line != nullptr ? line : "";
			reply = behaviour->reply + "\n";
			silent = behaviour->silent;
		}
		g_free(line);
		if (silent) {
			g_usleep(silence_ms * 1000);
		} else {
			g_output_stream_write_all(g_io_stream_get_output_stream(G_IO_STREAM(connection)),
				reply.data(), reply.size(), nullptr, nullptr, nullptr);
		}
		g_object_unref(lines);
		return TRUE;
	}

	GSocketService *service_;
	bool listening_ = false;
};

std::string root;

std::string socket_path(const char *name) {
	return root + "/" + name + ".sock";
}

// What the probe answered to one ask: nullopt when it never did.
std::optional<bool> asked(EndingProbe &probe, int timeout_ms = wait_ms) {
	std::optional<bool> answer;
	probe.ask([&answer](bool ending) { answer = ending; });
	wait_for([&answer] { return answer.has_value(); }, timeout_ms);
	return answer;
}

void test_the_socket_says_the_session_is_ending() {
	Compositor compositor(socket_path("ending"));
	check(compositor.listening(), "the stand-in compositor listens");
	compositor.behaviour.reply = R"({"id":1,"result":{"windows":[],"restore":{"active":false},"ending":true}})";
	EndingProbe probe(socket_path("ending"));
	check(asked(probe) == std::optional<bool>{true}, "ending true is told");
	check(compositor.behaviour.requested == R"({"id":1,"method":"state"})",
		"it asks the state method: " + compositor.behaviour.requested);
}

void test_the_socket_says_it_is_not() {
	Compositor compositor(socket_path("not"));
	compositor.behaviour.reply = R"({"id":1,"result":{"ending":false}})";
	EndingProbe probe(socket_path("not"));
	check(asked(probe) == std::optional<bool>{false}, "ending false is told");
	check(asked(probe) == std::optional<bool>{false}, "and again on the next ask");
}

void test_each_ask_reads_the_state_of_its_moment() {
	Compositor compositor(socket_path("moment"));
	EndingProbe probe(socket_path("moment"));
	compositor.behaviour.reply = R"({"id":1,"result":{"ending":false}})";
	check(asked(probe) == std::optional<bool>{false});
	compositor.behaviour.reply = R"({"id":1,"result":{"ending":true}})";
	check(asked(probe) == std::optional<bool>{true}, "a session that began ending is told so");
}

void test_several_asks_at_once_each_get_an_answer() {
	Compositor compositor(socket_path("several"));
	compositor.behaviour.reply = R"({"id":1,"result":{"ending":true}})";
	EndingProbe probe(socket_path("several"));
	int answered = 0;
	int ending = 0;
	for (int i = 0; i < 3; i++) {
		probe.ask([&](bool value) {
			answered++;
			ending += value ? 1 : 0;
		});
	}
	check(wait_for([&] { return answered == 3; }) && ending == 3, "three asks, three answers");
}

void test_no_socket_is_not_an_ending() {
	EndingProbe probe("");
	bool called = false;
	std::optional<bool> answer;
	probe.ask([&](bool ending) {
		called = true;
		answer = ending;
	});
	check(!called, "the answer never comes before ask returns");
	wait_for([&] { return called; });
	check(answer == std::optional<bool>{false}, "with no socket a close is a close");
}

void test_an_unreachable_socket_is_not_an_ending() {
	EndingProbe probe(socket_path("nobody-listens"));
	check(asked(probe) == std::optional<bool>{false}, "nobody listening is not an ending");
}

void test_an_answer_that_is_no_state_is_not_an_ending() {
	Compositor compositor(socket_path("garbage"));
	EndingProbe probe(socket_path("garbage"));
	for (const char *reply : {"not json", R"({"id":1,"error":"unknown method"})",
			R"({"id":1,"result":{"ending":"yes"}})", R"({"id":1,"result":{}})", R"([true])"}) {
		compositor.behaviour.reply = reply;
		check(asked(probe) == std::optional<bool>{false}, std::string("not an ending: ") + reply);
	}
}

void test_a_silent_socket_is_not_an_ending_for_long() {
	Compositor compositor(socket_path("silent"));
	compositor.behaviour.silent = true;
	EndingProbe probe(socket_path("silent"));
	check(asked(probe, silence_ms + 3000) == std::optional<bool>{false},
		"a socket that does not answer in time is not an ending");
}

void test_a_probe_destroyed_with_an_ask_under_way_never_answers() {
	Compositor compositor(socket_path("gone"));
	compositor.behaviour.reply = R"({"id":1,"result":{"ending":true}})";
	bool called = false;
	{
		EndingProbe probe(socket_path("gone"));
		probe.ask([&called](bool) { called = true; });
	}
	wait_for([&called] { return called; }, 1000);
	check(!called, "no answer after the probe is gone");

	{
		EndingProbe probe("");
		probe.ask([&called](bool) { called = true; });
	}
	wait_for([&called] { return called; }, 500);
	check(!called, "nor with no socket");
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/remote-ending-probe";
	std::error_code ec;
	fsys::remove_all(root, ec);
	fsys::create_directories(root, ec);

	test_the_socket_says_the_session_is_ending();
	test_the_socket_says_it_is_not();
	test_each_ask_reads_the_state_of_its_moment();
	test_several_asks_at_once_each_get_an_answer();
	test_no_socket_is_not_an_ending();
	test_an_unreachable_socket_is_not_an_ending();
	test_an_answer_that_is_no_state_is_not_an_ending();
	test_a_silent_socket_is_not_an_ending_for_long();
	test_a_probe_destroyed_with_an_ask_under_way_never_answers();
	return unit::summary();
}
