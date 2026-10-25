#include "platform/output_power.h"

#include <algorithm>
#include <memory>

#include "core/config.h"
#include "core/process.h"
#include "core/server.h"
#include "platform/output.h"

using output_power::Reason;

OutputPower::OutputPower(Server &server) : server_(server) {}

OutputPower::~OutputPower() = default;

void OutputPower::init() {
	idle_timer_.reset(wl_event_loop_add_timer(server_.loop, handle_idle_timeout, this));
	last_activity_ms_ = now_ms();
	arm_idle_timer();
	manager_ = wlr_output_power_manager_v1_create(server_.display);
	set_mode_.connect<&OutputPower::handle_set_mode>(manager_->events.set_mode, this);
}

void OutputPower::finish() {
	set_mode_.disconnect();
	idle_timer_.reset();
}

bool OutputPower::idle_off() const {
	return std::ranges::any_of(server_.outputs, [](const std::unique_ptr<Output> &output) {
		return output->held_off_by(Reason::idle);
	});
}

bool OutputPower::any_on_for_idle() const {
	return std::ranges::any_of(server_.outputs, [](const std::unique_ptr<Output> &output) {
		return !output->held_off_by(Reason::idle);
	});
}

int OutputPower::idle_delay_ms() const {
	return output_power::idle_delay_ms(server_.conf.resolved.screen_off_idle_minutes,
		server_.lock.locked(), config::screen_off_locked_ms);
}

// Runs for every input event, so it only reads the clock; the countdown is
// set again by the timer when it finds input came since.
void OutputPower::notice_activity() {
	last_activity_ms_ = now_ms();
	if (!idle_off()) {
		return;
	}
	for (const std::unique_ptr<Output> &output : server_.outputs) {
		output->set_off(Reason::idle, false);
	}
	arm_idle_timer();
}

void OutputPower::settings_changed() {
	arm_idle_timer();
}

void OutputPower::set_idle_inhibited(bool inhibited) {
	idle_inhibited_ = inhibited;
	arm_idle_timer();
}

void OutputPower::lock_changed() {
	arm_idle_timer();
}

// The countdown runs only while a screen is on for it to turn off and
// nothing holds it off: an idle inhibitor (a video player) keeps the screens
// awake.
void OutputPower::arm_idle_timer() {
	if (idle_timer_ == nullptr) {
		return;
	}
	int delay = idle_delay_ms();
	idle_armed_ = delay > 0 && !idle_inhibited_ && any_on_for_idle();
	if (!idle_armed_) {
		wl_event_source_timer_update(idle_timer_.get(), 0);
		return;
	}
	long long elapsed = static_cast<long long>(now_ms() - last_activity_ms_);
	wl_event_source_timer_update(idle_timer_.get(),
		output_power::idle_remaining_ms(delay, elapsed));
}

void OutputPower::idle_timer_fired() {
	if (!idle_armed_) {
		return;
	}
	double elapsed = now_ms() - last_activity_ms_;
	if (elapsed < idle_delay_ms()) {
		arm_idle_timer(); // input came since the countdown was set
		return;
	}
	idle_elapsed();
}

int OutputPower::handle_idle_timeout(void *data) {
	static_cast<OutputPower *>(data)->idle_timer_fired();
	return 0;
}

void OutputPower::idle_elapsed() {
	if (!idle_armed_) {
		return; // an inhibitor took the countdown away before it fired
	}
	wlr_log(WLR_INFO, "the screens turn off (the idle timeout)");
	bool all_off = true;
	for (const std::unique_ptr<Output> &output : server_.outputs) {
		all_off = output->set_off(Reason::idle, true) && all_off;
	}
	if (!all_off) {
		last_activity_ms_ = now_ms(); // a screen refused: try again after another full delay
	}
	arm_idle_timer(); // with all off nothing is left to turn off: stands down until input
}

// A client's off holds the screen off until a client turns it on; the idle
// policy and the lid are reasons of their own, so none of the three undoes
// another. An on is a wake-up: it also ends the idle policy's off, which
// only input did until now. The lid's off stays: the panel is shut.
void OutputPower::handle_set_mode(wlr_output_power_v1_set_mode_event *event) {
	auto *output = static_cast<Output *>(event->output->data);
	if (output == nullptr) {
		return;
	}
	if (event->mode == ZWLR_OUTPUT_POWER_V1_MODE_OFF) {
		output->set_off(Reason::client, true);
		return;
	}
	last_activity_ms_ = now_ms(); // the countdown starts from this wake-up
	output->set_off(Reason::client, false);
	output->set_off(Reason::idle, false);
	arm_idle_timer();
}

void OutputPower::lid_changed(bool closed) {
	if (closed == lid_closed_) {
		return;
	}
	lid_closed_ = closed;
	wlr_log(WLR_INFO, "the lid is %s", closed ? "closed" : "open");
	apply_lid();
}

void OutputPower::outputs_changed() {
	apply_lid();
	arm_idle_timer();
}

// The panels the closed lid parks, per output_power::lid_parks. Those that
// come back are lit first, so there is never a moment with no screen in the
// layout.
void OutputPower::apply_lid() {
	std::vector<Output *> outputs;
	std::vector<std::string_view> connectors;
	for (const std::unique_ptr<Output> &output : server_.outputs) {
		outputs.push_back(output.get());
		connectors.push_back(output->wlr->name);
	}
	std::vector<bool> parks = output_power::lid_parks(lid_closed_, connectors);
	for (std::size_t i = 0; i < outputs.size(); i++) {
		if (!parks[i]) {
			outputs[i]->set_off(Reason::lid, false);
		}
	}
	for (std::size_t i = 0; i < outputs.size(); i++) {
		if (parks[i]) {
			outputs[i]->set_off(Reason::lid, true);
		}
	}
}
