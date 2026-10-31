#include "platform/output_config.h"

#include <cstddef>
#include <memory>
#include <span>
#include <vector>

#include "core/server.h"
#include "platform/output.h"

OutputConfig::OutputConfig(Server &server) : server_(server) {}

OutputConfig::~OutputConfig() = default;

void OutputConfig::init() {
	manager_ = wlr_output_manager_v1_create(server_.display);
	apply_.connect<&OutputConfig::handle_apply>(manager_->events.apply, this);
	test_.connect<&OutputConfig::handle_test>(manager_->events.test, this);
	publish();
}

void OutputConfig::finish() {
	apply_.disconnect();
	test_.disconnect();
	if (idle_ != nullptr) {
		wl_event_source_remove(idle_);
		idle_ = nullptr;
	}
	manager_ = nullptr; // the outputs the backend destroys after this publish nothing
}

void OutputConfig::changed() {
	if (manager_ == nullptr || idle_ != nullptr) {
		return;
	}
	idle_ = wl_event_loop_add_idle(server_.loop, handle_idle, this);
}

void OutputConfig::handle_idle(void *data) {
	auto *self = static_cast<OutputConfig *>(data);
	self->idle_ = nullptr; // an idle source goes once it has run
	self->publish();
}

// An output is enabled in the configuration while nothing holds it off: an
// output dark for the idle policy or a client is reported as such, and the
// lid's panel as disabled, so a watcher sees what the screens are doing.
void OutputConfig::publish() {
	wlr_output_configuration_v1 *config = wlr_output_configuration_v1_create();
	for (const std::unique_ptr<Output> &output : server_.outputs) {
		wlr_output_configuration_head_v1 *head =
			wlr_output_configuration_head_v1_create(config, output->wlr);
		head->state.enabled = !output->off();
		head->state.x = output->lx;
		head->state.y = output->ly;
	}
	wlr_output_manager_v1_set_configuration(manager_, config);
}

void OutputConfig::handle_request(wlr_output_configuration_v1 *config, bool only_test) {
	std::vector<wlr_output_configuration_head_v1 *> heads;
	wlr_output_configuration_head_v1 *head;
	wl_list_for_each(head, &config->heads, link) {
		if (head->state.output != nullptr && head->state.output->data != nullptr) {
			heads.push_back(head);
		}
	}
	auto output_of = [](const wlr_output_configuration_head_v1 *head) {
		return static_cast<Output *>(head->state.output->data);
	};

	// The canvas keeps a screen: refused when no output would be left in the
	// layout. An output the configuration does not name keeps its state.
	std::size_t count = server_.outputs.size();
	auto on_after = std::make_unique<bool[]>(count);
	std::size_t index = 0;
	for (const std::unique_ptr<Output> &output : server_.outputs) {
		bool on = !output->parked();
		for (wlr_output_configuration_head_v1 *named : heads) {
			if (output_of(named) != output.get()) {
				continue;
			}
			switch (output_power::head_power(named->state.enabled, output->off())) {
			case output_power::HeadPower::wake:
				on = !output->held_off_by(output_power::Reason::lid);
				break;
			case output_power::HeadPower::config_off:
				on = false;
				break;
			case output_power::HeadPower::keep:
				break;
			}
		}
		on_after[index++] = on;
	}
	bool ok = output_power::leaves_a_screen(std::span<const bool>(on_after.get(), count));
	if (!ok) {
		wlr_log(WLR_INFO, "output configuration refused: it would leave no screen");
	}
	for (wlr_output_configuration_head_v1 *named : heads) {
		if (!ok || !named->state.enabled) {
			continue;
		}
		wlr_output_state state;
		wlr_output_state_init(&state);
		wlr_output_head_v1_state_apply(&named->state, &state);
		ok = wlr_output_test_state(named->state.output, &state);
		wlr_output_state_finish(&state);
		if (!ok) {
			wlr_log(WLR_INFO, "output configuration refused: %s cannot take it",
				named->state.output->name);
		}
	}
	if (ok && !only_test) {
		for (wlr_output_configuration_head_v1 *named : heads) {
			ok = output_of(named)->apply_head(named->state) && ok;
		}
		server_.output_power.outputs_changed(); // a screen woken or gone re-arms the countdown
		server_.outputs_changed();
	}
	if (ok) {
		wlr_output_configuration_v1_send_succeeded(config);
	} else {
		wlr_output_configuration_v1_send_failed(config);
	}
	wlr_output_configuration_v1_destroy(config);
	changed();
}
