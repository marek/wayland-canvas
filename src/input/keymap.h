#pragma once

#include <memory>
#include <string>
#include <xkbcommon/xkbcommon.h>

#include "core/settings.h"

// The keymap the [input] keyboard names ask for (docs/intents/input/
// config-file.md). Pure xkbcommon: the compositor's keyboards take the keymap
// from Input, the unit tests compile the same names.
namespace keymap {

// The four keyboard rows of [input]; empty is xkbcommon's default, which
// honours $XKB_DEFAULT_LAYOUT and the like.
struct Names {
	std::string layout, variant, model, options;

	static Names of(const settings::Resolved &conf);

	friend bool operator==(const Names &, const Names &) = default;
};

struct Release {
	void operator()(xkb_context *context) const { xkb_context_unref(context); }
	void operator()(xkb_keymap *keymap) const { xkb_keymap_unref(keymap); }
};
using ContextPtr = std::unique_ptr<xkb_context, Release>;
using KeymapPtr = std::unique_ptr<xkb_keymap, Release>;

ContextPtr new_context();

// The keymap of `names`, null when xkbcommon cannot compile it.
KeymapPtr compile(xkb_context *context, const Names &names);

// The row of `names` xkbcommon stops at when it cannot compile them — the
// first, in the order layout, variant, model, options, that a keymap of the
// names up to it cannot be compiled with. Null when they compile, and when
// the failure is not in a name the file gave.
const settings::Field *uncompilable(xkb_context *context, const Names &names);

} // namespace keymap
