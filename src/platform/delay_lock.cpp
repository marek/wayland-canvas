#include "platform/delay_lock.h"

#if CANVAS_HAVE_LOGIND

#include <unistd.h>

#include <cerrno>
#include <cstring>

#include <systemd/sd-bus.h>

#include "core/wlr.h"
#include "platform/logind_bus.h"

void DelayLock::EndCall::operator()(sd_bus_slot *call) const {
	sd_bus_slot_unref(call);
}

DelayLock::DelayLock(const char *what, const char *why) : what_(what), why_(why) {}

DelayLock::~DelayLock() {
	release();
}

void DelayLock::take(sd_bus *bus) {
	if (bus == nullptr || fd_ >= 0 || pending_) {
		return;
	}
	auto on_reply = [](sd_bus_message *reply, void *data, sd_bus_error *) {
		static_cast<DelayLock *>(data)->handle_reply(reply);
		return 0;
	};
	sd_bus_slot *slot = nullptr;
	int ret = sd_bus_call_method_async(bus, &slot, logind_bus::login1, logind_bus::manager_path,
		logind_bus::manager_iface, "Inhibit", on_reply, this, "ssss", what_, "wayland-canvas",
		why_, "delay");
	if (ret < 0) {
		wlr_log(WLR_ERROR, "cannot ask logind for a %s delay: %s", what_, std::strerror(-ret));
		return;
	}
	call_.reset(slot);
	pending_ = true;
}

void DelayLock::handle_reply(sd_bus_message *reply) {
	pending_ = false;
	if (const sd_bus_error *error = sd_bus_message_get_error(reply); error != nullptr) {
		wlr_log(WLR_ERROR, "logind refused a %s delay (%s)", what_,
			error->message != nullptr ? error->message : error->name);
		return;
	}
	int fd = -1;
	int ret = sd_bus_message_read(reply, "h", &fd);
	if (ret < 0 || fd < 0) {
		wlr_log(WLR_ERROR, "logind gave no %s delay to hold (%s)", what_, std::strerror(-ret));
		return;
	}
	fd_ = dup(fd); // the message owns the one it handed over
	if (fd_ < 0) {
		wlr_log(WLR_ERROR, "cannot keep the %s delay: %s", what_, std::strerror(errno));
	}
}

void DelayLock::release() {
	call_.reset(); // a grant still on its way is not wanted
	pending_ = false;
	if (fd_ >= 0) {
		close(fd_);
		fd_ = -1;
	}
}

#endif // CANVAS_HAVE_LOGIND
