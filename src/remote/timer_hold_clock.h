#pragma once

#include <functional>
#include <utility>

#include "remote/glib_async.h"
#include "remote/input_hold.h"

namespace remote {

// The hold's timeout on the main loop.
class TimerHoldClock : public HoldClock {
public:
	void after(unsigned ms, std::function<void()> function) override {
		timer_.after(ms, std::move(function));
	}
	void cancel() override { timer_.cancel(); }

private:
	Timer timer_;
};

} // namespace remote
