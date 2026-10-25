#include "input/keymap.h"

#include <array>

namespace keymap {

Names Names::of(const settings::Resolved &conf) {
	return {.layout = conf.keyboard_layout, .variant = conf.keyboard_variant,
		.model = conf.keyboard_model, .options = conf.keyboard_options};
}

ContextPtr new_context() {
	return ContextPtr{xkb_context_new(XKB_CONTEXT_NO_FLAGS)};
}

KeymapPtr compile(xkb_context *context, const Names &names) {
	// A null name is xkbcommon's default.
	auto name = [](const std::string &text) { return text.empty() ? nullptr : text.c_str(); };
	xkb_rule_names rmlvo{.model = name(names.model), .layout = name(names.layout),
		.variant = name(names.variant), .options = name(names.options)};
	return KeymapPtr{xkb_keymap_new_from_names(context, &rmlvo, XKB_KEYMAP_COMPILE_NO_FLAGS)};
}

const settings::Field *uncompilable(xkb_context *context, const Names &names) {
	struct Step {
		const settings::Field &field;
		std::string Names::*name;
	};
	const std::array<Step, 4> steps = {{
		{settings::keyboard_layout, &Names::layout},
		{settings::keyboard_variant, &Names::variant},
		{settings::keyboard_model, &Names::model},
		{settings::keyboard_options, &Names::options},
	}};
	// Names are added one by one, in an order each can be meant on its own
	// (a variant is a layout's): the first to break the keymap is the one.
	Names so_far;
	for (const Step &step : steps) {
		so_far.*step.name = names.*step.name;
		if ((names.*step.name).empty()) {
			continue;
		}
		if (compile(context, so_far) == nullptr) {
			return &step.field;
		}
	}
	return nullptr;
}

} // namespace keymap
