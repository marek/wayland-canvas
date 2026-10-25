#pragma once

#include "core/util.h"

class Output;
class Server;

// The policy behind which screens are on (docs/intents/platform/outputs.md).
// Each Output holds the reasons it is off (Output::set_off); this decides
// when each reason is set and cleared: the idle countdown and the input that
// ends it, a client asking over wlr-output-power-management, and the closed
// lid.
class OutputPower {
public:
	explicit OutputPower(Server &server);
	~OutputPower();
	OutputPower(const OutputPower &) = delete;
	OutputPower &operator=(const OutputPower &) = delete;

	void init();
	void finish();

	// Input of any kind: the screens the idle policy turned off come back,
	// and the countdown starts again. Called wherever the idle notifier is
	// told of activity.
	void notice_activity();
	// The countdown ran out: turns every screen off unless something holds
	// it off.
	void idle_elapsed();
	// Whether the idle countdown is running at all.
	bool idle_armed() const { return idle_armed_; }
	// Whether the idle policy has turned the screens off.
	bool idle_off() const;
	// How long the countdown runs from the last input, in the state it is
	// in now; 0 is never.
	int idle_delay_ms() const;
	// canvas.conf changed: the idle time may have.
	void settings_changed();
	// An idle inhibitor came or went: the countdown stands down while one
	// is alive (a video player holding the screen awake).
	void set_idle_inhibited(bool inhibited);
	// The session locked or unlocked: the countdown runs the locked time.
	void lock_changed();

	// The lid opened or closed (logind's LidClosed).
	void lid_changed(bool closed);
	// A screen came or went: which of them the closed lid parks may differ.
	void outputs_changed();
	bool lid_closed() const { return lid_closed_; }

private:
	// Restarts (or stops) the idle countdown from the settings in force.
	void arm_idle_timer();
	// The timer ran out: the countdown restarts for what is left of it when
	// input came since it was set, else the screens go off.
	void idle_timer_fired();
	// Whether some screen is not yet off for the idle policy.
	bool any_on_for_idle() const;
	static int handle_idle_timeout(void *data);

	// Parks or brings back the built-in panels for the lid as it is.
	void apply_lid();
	void handle_set_mode(wlr_output_power_v1_set_mode_event *event);

	Server &server_;
	EventSourcePtr idle_timer_;
	double last_activity_ms_ = 0; // now_ms() of the last input
	bool idle_armed_ = false;
	bool idle_inhibited_ = false;
	bool lid_closed_ = false;
	wlr_output_power_manager_v1 *manager_ = nullptr;
	Listener set_mode_;
};
