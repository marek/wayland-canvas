#pragma once

#include "core/util.h"

class Output;
class Server;

// wlr-output-management-v1: what the outputs are now, told to the clients
// that watch (wlr-randr, kanshi, wdisplays), and the configurations they ask
// for, applied through Output so an output's state has one owner
// (docs/intents/platform/outputs.md).
class OutputConfig {
public:
	explicit OutputConfig(Server &server);
	~OutputConfig();
	OutputConfig(const OutputConfig &) = delete;
	OutputConfig &operator=(const OutputConfig &) = delete;

	void init();
	void finish();

	// Something an output reports changed (hotplug, power, layout, mode,
	// scale): the current configuration is sent to the clients once the
	// events in hand are done, however many changes there were.
	void changed();

private:
	void publish();
	// Applies, or only tests, a client's configuration and answers it.
	void handle_request(wlr_output_configuration_v1 *config, bool only_test);
	void handle_apply(wlr_output_configuration_v1 *config) { handle_request(config, false); }
	void handle_test(wlr_output_configuration_v1 *config) { handle_request(config, true); }
	static void handle_idle(void *data);

	Server &server_;
	wlr_output_manager_v1 *manager_ = nullptr;
	wl_event_source *idle_ = nullptr; // a publish is waiting for the loop
	Listener apply_, test_;
};
