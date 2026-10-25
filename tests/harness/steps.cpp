#include "harness/steps.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <print>
#include <ranges>

namespace harness {

namespace {

Sequencer *active = nullptr;

int at_least_one(int delay_ms) {
	return std::max(delay_ms, 1);
}

} // namespace

Sequencer &sequencer() {
	return *active;
}

std::vector<std::string> selected_steps() {
	std::vector<std::string> names;
	const char *value = std::getenv("CANVAS_STEPS");
	if (value == nullptr) {
		return names;
	}
	for (auto name : std::string_view{value} | std::views::split(',')) {
		std::string_view text{name.begin(), name.end()};
		text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
		text.remove_suffix(text.size() - std::min(text.find_last_not_of(' ') + 1, text.size()));
		if (!text.empty()) {
			names.emplace_back(text);
		}
	}
	return names;
}

std::vector<std::string> unknown_steps(const std::vector<Step> &steps,
		const std::vector<std::string> &selected) {
	std::vector<std::string> unknown;
	for (const std::string &name : selected) {
		if (std::ranges::find(steps, name, &Step::name) == steps.end()) {
			unknown.push_back(name);
		}
	}
	return unknown;
}

Sequencer::Sequencer(std::vector<Step> steps, std::vector<std::string> selected)
		: steps_(std::move(steps)), selected_(std::move(selected)) {
	active = this;
	index_ = next_running(0);
	done_ = index_ == steps_.size();
	finished_ = done_;
}

bool Sequencer::runs(std::size_t index) const {
	return selected_.empty() || steps_[index].setup
		|| std::ranges::find(selected_, steps_[index].name) != selected_.end();
}

std::size_t Sequencer::next_running(std::size_t index) const {
	while (index < steps_.size() && !runs(index)) {
		index++;
	}
	return index;
}

Sequencer::~Sequencer() {
	if (active == this) {
		active = nullptr;
	}
}

std::string_view Sequencer::current() const {
	return done_ ? std::string_view{} : steps_[index_].name;
}

void Sequencer::start_visit() {
	polls_.clear();
	acted_.clear();
}

Sequencer::Tick Sequencer::tick() {
	if (done_) {
		return {0, true};
	}
	Result result = steps_[index_].run();
	switch (result.kind) {
	case Result::Kind::again:
		return {at_least_one(result.delay_ms), false};
	case Result::Kind::finish:
		done_ = finished_ = true;
		return {0, true};
	case Result::Kind::after:
		index_ = next_running(index_ + 1);
		if (index_ == steps_.size()) {
			done_ = finished_ = true;
			return {0, true};
		}
		break;
	case Result::Kind::go_to: {
		auto target = std::ranges::find(steps_, result.target, &Step::name);
		if (target == steps_.end()) {
			error_ = std::format("step {} goes to {}, which is no step",
				steps_[index_].name, result.target);
			done_ = true;
			return {0, true};
		}
		index_ = static_cast<std::size_t>(target - steps_.begin());
		break;
	}
	}
	start_visit();
	return {at_least_one(result.delay_ms), false};
}

int Sequencer::polls_at(const std::source_location &where) const {
	auto found = polls_.find(key_of(where));
	return found == polls_.end() ? 0 : found->second;
}

std::optional<Result> Sequencer::wait_for(bool ready, Wait wait, std::source_location where) {
	if (ready) {
		return std::nullopt;
	}
	int allowed = std::max(wait.budget_ms / std::max(wait.poll_ms, 1), 1);
	int &made = polls_[key_of(where)];
	if (made < allowed) {
		made++;
		last_polls_ = made;
		return again(wait.poll_ms);
	}
	if (made == allowed) {
		made++;
		std::println(stderr, "  waited {} ms at {}:{} in step {}, and gave up",
			wait.budget_ms, where.file_name(), where.line(), current());
	}
	return std::nullopt;
}

} // namespace harness
