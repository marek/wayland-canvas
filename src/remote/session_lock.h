#pragma once

#include <string>
#include <string_view>

namespace remote {

enum class LockResult { taken, held, failed };

// The one session an account may have: an exclusive flock on `<directory>/<id>.lock`, held
// for the object's life and released with it, or by the kernel when the process dies. The
// descriptor is not inherited by what the session runs, so a child that outlives it never
// keeps the account locked.
class SessionLock {
public:
	SessionLock() = default;
	~SessionLock();
	SessionLock(const SessionLock &) = delete;
	SessionLock &operator=(const SessionLock &) = delete;

	// Takes the account's lock, making `directory` (remote::make_runtime_directory) when it is
	// missing. `held` at once, without waiting, when another holds it, this process's other
	// SessionLock included; `failed` when `id` is no valid account id or the file cannot be
	// made. Taking a lock this object already holds gives `taken`.
	LockResult take(const std::string &directory, std::string_view id);

private:
	int fd_ = -1;
};

} // namespace remote
