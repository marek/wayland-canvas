#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <utility>

#include "remote/glib_async.h"
#include "remote/off_screen_windows.h"

namespace remote {

// The restore's second on the main loop, one timer for each window.
class TimerRestoreClock : public RestoreClock {
public:
	void after(std::int64_t window, unsigned ms, std::function<void()> function) override {
		timers_[window].after(ms, std::move(function));
	}
	void cancel(std::int64_t window) override { timers_.erase(window); }

private:
	std::map<std::int64_t, Timer> timers_;
};

} // namespace remote
