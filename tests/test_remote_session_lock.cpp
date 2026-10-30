// Unit tests for src/remote/session_lock.cpp: one session per account, taken at once or not
// at all. Files live under $CANVAS_TMP/unit/remote-session-lock. Run via `meson test`
// (test 'remote-session-lock').

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

#include "check.h"
#include "remote/session_lock.h"
#include "remote/state_file.h"

namespace {

using unit::check;
using namespace remote;
namespace fsys = std::filesystem;

std::string root;

void test_take_and_release() {
	const std::string directory = root + "/basic";
	auto first = std::make_unique<SessionLock>();
	check(first->take(directory, "mac-mini") == LockResult::taken);
	check(fsys::is_directory(directory), "the directory is made");
	struct stat info{};
	check(stat(directory.c_str(), &info) == 0 && (info.st_mode & 07777) == 0700);
	check(fsys::exists(lock_path(directory, "mac-mini")));

	// a second take fails at once, from this process too
	SessionLock second;
	const auto started = std::chrono::steady_clock::now();
	check(second.take(directory, "mac-mini") == LockResult::held);
	check(std::chrono::steady_clock::now() - started < std::chrono::seconds(1), "it must not wait");
	// the failed take took nothing: another id is free
	check(second.take(directory, "studio") == LockResult::taken);
	// and the object that holds one account keeps it
	check(second.take(directory, "mac-mini") == LockResult::taken);
	SessionLock third;
	check(third.take(directory, "studio") == LockResult::held);

	// the lock lives with the object
	first.reset();
	SessionLock fourth;
	check(fourth.take(directory, "mac-mini") == LockResult::taken, "released by the destructor");
	check(first == nullptr);

	// the file stays: the lock is on it, not its presence
	check(fsys::exists(lock_path(directory, "mac-mini")));
}

void test_taking_twice() {
	const std::string directory = root + "/twice";
	SessionLock lock;
	check(lock.take(directory, "a") == LockResult::taken);
	check(lock.take(directory, "a") == LockResult::taken);
	check(lock.take(directory, "b") == LockResult::taken, "the object keeps its first account");
	SessionLock other;
	check(other.take(directory, "a") == LockResult::held);
	check(other.take(directory, "b") == LockResult::taken, "the second id was never locked");
}

void test_bad_requests() {
	const std::string directory = root + "/bad";
	for (const char *id : {"", "../a", "a/b", "A", "a b"}) {
		SessionLock lock;
		check(lock.take(directory, id) == LockResult::failed, id);
	}
	// no directory can be made under a file
	fsys::create_directories(root + "/bad-parent");
	const std::string file = root + "/bad-parent/file";
	check(std::system(("touch " + file).c_str()) == 0);
	SessionLock lock;
	check(lock.take(file + "/run", "a") == LockResult::failed);
	// and a folder that the user cannot write into
	if (geteuid() != 0) {
		const std::string closed = root + "/closed";
		fsys::create_directories(closed);
		chmod(closed.c_str(), 0500);
		check(lock.take(closed + "/run", "a") == LockResult::failed);
		chmod(closed.c_str(), 0700);
	}
}

// Another process holds it: this one is refused, and has it the moment that one is gone.
void test_another_process() {
	const std::string directory = root + "/process";
	int ready[2];
	check(pipe(ready) == 0);
	const pid_t child = fork();
	if (child == 0) {
		SessionLock lock;
		const char word = lock.take(directory, "a") == LockResult::taken ? 'y' : 'n';
		check(write(ready[1], &word, 1) == 1);
		pause();
		_exit(0);
	}
	char word = 0;
	check(read(ready[0], &word, 1) == 1 && word == 'y', "the child took the lock");
	close(ready[0]);
	close(ready[1]);

	SessionLock lock;
	check(lock.take(directory, "a") == LockResult::held, "held by the other process");
	kill(child, SIGKILL);
	waitpid(child, nullptr, 0);
	// a killed holder lets go: the kernel closes its descriptor
	check(lock.take(directory, "a") == LockResult::taken, "the kernel released it");
}

// What the session runs does not keep the account locked after the session is gone.
void test_not_inherited() {
	const std::string directory = root + "/inherit";
	auto lock = std::make_unique<SessionLock>();
	check(lock->take(directory, "a") == LockResult::taken);
	// a close-on-exec pipe reads end of file once the child has exec'd: the lock's descriptor is
	// the child's until then, whatever it is marked as
	int exec_pipe[2];
	check(pipe2(exec_pipe, O_CLOEXEC) == 0);
	const pid_t child = fork();
	if (child == 0) {
		execlp("sleep", "sleep", "30", static_cast<char *>(nullptr));
		_exit(127);
	}
	check(child > 0);
	close(exec_pipe[1]);
	char byte = 0;
	check(read(exec_pipe[0], &byte, 1) == 0, "the child exec'd");
	close(exec_pipe[0]);
	lock.reset();
	SessionLock again;
	check(again.take(directory, "a") == LockResult::taken, "a child outlived the session's lock");
	kill(child, SIGKILL);
	waitpid(child, nullptr, 0);
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/remote-session-lock";
	std::error_code ec;
	fsys::remove_all(root, ec);
	fsys::create_directories(root, ec);

	test_take_and_release();
	test_taking_twice();
	test_bad_requests();
	test_another_process();
	test_not_inherited();
	return unit::summary();
}
