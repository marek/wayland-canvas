// The stand-in Mac (tests/scenarios/remote-standins/mac.py) against the RFB
// client over a real socket: Apple's login, which the stand-in does without
// our code, so a block the client makes that the stand-in cannot read shows
// here, and so does the reverse.
// Run via `meson test` (test 'remote-mac-standin').

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "check.h"
#include "harness/files.h"
#include "remote/rfb/client.h"

extern char **environ;

namespace {

using namespace remote::rfb;
using unit::check;

using namespace std::chrono_literals;

constexpr auto patience = 10s;

constexpr auto login_patience = 5s;

std::string standin_script;
std::string standin_python;

// How a process ended: its exit status.
struct Exit {
	bool exited = false;
	int status = -1;
};

// A stand-in Mac serving the world file in its scratch folder.
class Standin {
public:
	explicit Standin(std::string_view name) : dir_(harness::scratch_dir(name)) {}
	~Standin() { stop(); }
	Standin(const Standin &) = delete;
	Standin &operator=(const Standin &) = delete;

	std::string world_path() const { return dir_ + "/world.json"; }
	std::string said() const { return harness::read_text(dir_ + "/said.log"); }

	void write_world(std::string_view json) const {
		const std::string scratch = world_path() + ".new";
		check(harness::write_file(scratch, json), "the world is written");
		check(std::rename(scratch.c_str(), world_path().c_str()) == 0, "the world is put in place");
	}

	// Runs mac.py on the world file; true once it listens.
	bool start() {
		pid_ = spawn(world_path());
		if (pid_ < 0) {
			check(false, "mac.py starts");
			return false;
		}
		const auto limit = std::chrono::steady_clock::now() + patience;
		while (std::chrono::steady_clock::now() < limit) {
			const std::string port = harness::read_text(dir_ + "/port");
			if (!port.empty() && port.back() == '\n') {
				port_ = std::stoi(port);
				return true;
			}
			if (finished(false).exited) {
				return false;
			}
			std::this_thread::sleep_for(20ms);
		}
		check(false, std::format("mac.py listens: {}", said()));
		return false;
	}

	int port() const { return port_; }

	// Runs mac.py on the world file and waits for it to end, as a scenario's start does.
	Exit run_to_end() {
		pid_ = spawn(world_path());
		return pid_ < 0 ? Exit{} : finished(true);
	}

	// SIGTERM and the wait for a stand-in that is still running.
	void stop() {
		if (pid_ <= 0) {
			return;
		}
		kill(pid_, SIGTERM);
		finished(true);
	}

private:
	pid_t spawn(const std::string &world) {
		posix_spawn_file_actions_t actions;
		posix_spawn_file_actions_init(&actions);
		posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
		const std::string log = dir_ + "/said.log";
		posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, log.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
		posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
		const std::string port_file = dir_ + "/port";
		const std::string input_log = dir_ + "/input.jsonl";
		std::vector<std::string> args{standin_python, standin_script, "--world", world, "--port-file", port_file,
			"--log", input_log};
		std::vector<char *> argv;
		for (std::string &arg : args) {
			argv.push_back(arg.data());
		}
		argv.push_back(nullptr);
		pid_t pid = -1;
		const int result = posix_spawn(&pid, standin_python.c_str(), &actions, nullptr, argv.data(), environ);
		posix_spawn_file_actions_destroy(&actions);
		return result == 0 ? pid : -1;
	}

	// Whether the process has ended; with `wait`, waits until it has.
	Exit finished(bool wait) {
		if (pid_ <= 0) {
			return {};
		}
		int status = 0;
		const auto limit = std::chrono::steady_clock::now() + patience;
		for (;;) {
			const pid_t got = waitpid(pid_, &status, WNOHANG);
			if (got == pid_) {
				pid_ = -1;
				return {true, WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status)};
			}
			if (!wait || std::chrono::steady_clock::now() >= limit) {
				break;
			}
			std::this_thread::sleep_for(10ms);
		}
		if (wait) {
			kill(pid_, SIGKILL);
			waitpid(pid_, nullptr, 0);
			pid_ = -1;
		}
		return {};
	}

	std::string dir_;
	pid_t pid_ = -1;
	int port_ = 0;
};

// Stops at the first of the screen coming up and the client failing.
class Outcome final : public Events {
public:
	void ready(const Framebuffer &screen, std::string_view name) override {
		this->screen = std::format("{}x{} {}", screen.width, screen.height, name);
	}
	void resized(const Framebuffer &) override {}
	void updated(const Framebuffer &, std::span<const Rect>) override {}
	void cursor(const Cursor &) override {}
	void cut_text(std::string_view) override {}
	void bell() override {}
	void failed(std::string reason) override { failure = std::move(reason); }

	bool done() const { return !screen.empty() || !failure.empty(); }

	std::string screen;
	std::string failure;
};

// The client logging in to the stand-in on `port` over a real socket.
Outcome log_in(int port, std::string user, std::string password) {
	Outcome outcome;
	Client client{Credentials{std::move(user), std::move(password)}, outcome};
	const int fd = socket(AF_INET, SOCK_STREAM, 0);
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_port = htons(static_cast<std::uint16_t>(port));
	inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
	if (fd < 0 || connect(fd, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) {
		check(false, "the client connects to the stand-in");
		if (fd >= 0) {
			close(fd);
		}
		return outcome;
	}
	const auto limit = std::chrono::steady_clock::now() + login_patience;
	while (!outcome.done() && std::chrono::steady_clock::now() < limit) {
		pollfd waiting{fd, POLLIN, 0};
		if (poll(&waiting, 1, 100) <= 0) {
			continue;
		}
		std::uint8_t buffer[65536];
		const ssize_t got = read(fd, buffer, sizeof(buffer));
		if (got <= 0) {
			break;
		}
		client.receive({buffer, static_cast<std::size_t>(got)});
		const std::vector<std::uint8_t> out = client.take_output();
		for (std::size_t sent = 0; sent < out.size();) {
			const ssize_t wrote = write(fd, out.data() + sent, out.size() - sent);
			if (wrote <= 0) {
				break;
			}
			sent += static_cast<std::size_t>(wrote);
		}
	}
	close(fd);
	return outcome;
}

std::string world_of(std::string_view user, std::string_view password) {
	return std::format(R"({{"user": "{}", "password": "{}", "screen": {{"width": 64, "height": 48}}}})", user, password);
}

// The stand-in takes the longest user name and password the login carries, and a wrong one is refused.
void test_login() {
	Standin standin{"login"};
	const std::string longest_user(63, 'u');
	const std::string longest_password(63, 'p');
	standin.write_world(world_of(longest_user, longest_password));
	if (!standin.start()) {
		check(false, standin.said());
		return;
	}

	const Outcome good = log_in(standin.port(), longest_user, longest_password);
	check(good.screen == "64x48 Stand-in Mac", std::format("a user name and a password of 63 bytes log in: {} {}", good.screen, good.failure));

	const Outcome wrong = log_in(standin.port(), longest_user, "wrong");
	check(wrong.screen.empty() && wrong.failure == login_refused, std::format("a wrong password is refused: {}", wrong.failure));

	// a name of two-byte characters is 63 bytes of UTF-8 as well, its NUL on the last byte of its field
	std::string wide;
	for (int i = 0; i < 31; i++) {
		wide += "\xC3\xBF";
	}
	wide += 'x';
	standin.write_world(world_of(wide, wide));
	// the stand-in takes the changed world within its poll
	Outcome changed;
	const auto limit = std::chrono::steady_clock::now() + patience;
	while (changed.screen.empty() && std::chrono::steady_clock::now() < limit) {
		std::this_thread::sleep_for(50ms);
		changed = log_in(standin.port(), wide, wide);
	}
	check(changed.screen == "64x48 Stand-in Mac", std::format("two-byte characters log in: {}", changed.failure));
}

// A world that cannot be read ends the stand-in at its start: exit status 2 and the reason on stderr.
void test_unreadable_world() {
	const auto refused = [](std::string_view name, std::string_view reason, std::string_view world) {
		Standin standin{name};
		if (world == "a folder") {
			harness::scratch_dir(std::format("{}/world.json", name));
		} else if (!world.empty()) {
			standin.write_world(world);
		}
		const Exit ended = standin.run_to_end();
		const std::string said = standin.said();
		check(ended.exited && ended.status == 2, std::format("{}: mac.py exits 2, not {}: {}", name, ended.status, said));
		check(said.find(reason) != std::string::npos, std::format("{}: mac.py says why: {}", name, said));
	};
	refused("world-missing", "No such file or directory", "");
	refused("world-a-folder", "Is a directory", "a folder");
	refused("world-not-json", "is not JSON yet", "{");
	refused("world-not-a-world", "not a JSON object", "[]");
	refused("world-unknown-group", "dh-group must be one of", R"({"dh-group": 2048})");
}

// A world naming the 4096-bit group is served in it, with 512-byte keys and generator 5.
void test_login_4096() {
	Standin standin{"login-4096"};
	standin.write_world(
		R"({"user": "marek", "password": "secret", "dh-group": 4096, "screen": {"width": 64, "height": 48}})");
	if (!standin.start()) {
		check(false, standin.said());
		return;
	}
	const Outcome good = log_in(standin.port(), "marek", "secret");
	check(good.screen == "64x48 Stand-in Mac", std::format("the 4096-bit group logs in: {} {}", good.screen, good.failure));
	const Outcome wrong = log_in(standin.port(), "marek", "wrong");
	check(wrong.screen.empty() && wrong.failure == login_refused,
		std::format("a wrong password in the 4096-bit group is refused: {}", wrong.failure));
}

} // namespace

int main() {
	const char *script = std::getenv("CANVAS_MAC_STANDIN");
	const char *python = std::getenv("CANVAS_STANDIN_PYTHON");
	if (script == nullptr || *script == '\0' || python == nullptr || *python == '\0') {
		std::fprintf(stderr, "CANVAS_MAC_STANDIN or CANVAS_STANDIN_PYTHON is unset: run through meson test\n");
		return 1;
	}
	standin_script = script;
	standin_python = python;
	harness::make_scratch("remote-mac-standin");

	test_login();
	test_login_4096();
	test_unreadable_world();
	return unit::summary();
}
