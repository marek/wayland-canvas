#include "remote/session_lock.h"

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <cerrno>

#include "remote/state_file.h"

namespace remote {

namespace {

constexpr mode_t lock_file_mode = 0600;

} // namespace

SessionLock::~SessionLock() {
	if (fd_ >= 0) {
		close(fd_);
	}
}

LockResult SessionLock::take(const std::string &directory, std::string_view id) {
	if (fd_ >= 0) {
		return LockResult::taken;
	}
	const std::string path = lock_path(directory, id);
	if (path.empty() || !make_runtime_directory(directory)) {
		return LockResult::failed;
	}
	const int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, lock_file_mode);
	if (fd < 0) {
		return LockResult::failed;
	}
	if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
		const int error = errno;
		close(fd);
		return error == EWOULDBLOCK ? LockResult::held : LockResult::failed;
	}
	fd_ = fd;
	return LockResult::taken;
}

} // namespace remote
