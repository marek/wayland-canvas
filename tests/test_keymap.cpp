// Unit tests for the keymap the [input] keyboard names compile to
// (src/input/keymap.cpp): what compiles, which name stops one that does not,
// and the layouts the compiled keymap holds. Run via `meson test` (test
// 'keymap').

#include <cstdio>
#include <string>
#include <xkbcommon/xkbcommon.h>

#include "core/settings.h"
#include "input/keymap.h"

namespace {

int failures = 0;

void check(bool condition, const std::string &what) {
	if (!condition) {
		++failures;
		std::printf("FAIL %s\n", what.c_str());
	}
}

// xkbcommon logs what it cannot compile; the tests that expect that need not
// print it.
keymap::ContextPtr quiet_context() {
	keymap::ContextPtr context = keymap::new_context();
	xkb_context_set_log_level(context.get(), XKB_LOG_LEVEL_CRITICAL);
	return context;
}

// The names in the file become the names xkbcommon compiles.
void names_come_from_the_settings() {
	settings::Resolved conf;
	check(keymap::Names::of(conf) == keymap::Names{}, "the defaults are no names at all");
	conf.keyboard_layout = "us,ru";
	conf.keyboard_variant = "dvorak";
	conf.keyboard_model = "pc105";
	conf.keyboard_options = "grp:alt_shift_toggle";
	keymap::Names names = keymap::Names::of(conf);
	check(names.layout == "us,ru" && names.variant == "dvorak" && names.model == "pc105"
			&& names.options == "grp:alt_shift_toggle",
		"each name is its row's");
}

void names_compile_to_their_layouts() {
	keymap::ContextPtr context = quiet_context();
	keymap::KeymapPtr empty = keymap::compile(context.get(), {});
	check(empty != nullptr, "no names compile to xkbcommon's default keymap");
	keymap::KeymapPtr two = keymap::compile(context.get(), {.layout = "us,ru"});
	check(two != nullptr && xkb_keymap_num_layouts(two.get()) == 2,
		"us,ru compiles to a keymap of two layouts");
	keymap::KeymapPtr full = keymap::compile(context.get(), {.layout = "us,ru",
		.options = "grp:alt_shift_toggle,caps:escape"});
	check(full != nullptr, "layouts with options compile");
	keymap::KeymapPtr dvorak = keymap::compile(context.get(),
		{.layout = "us", .variant = "dvorak"});
	check(dvorak != nullptr, "a layout with its variant compiles");
	check(keymap::compile(context.get(), {.layout = "no-such-layout"}) == nullptr,
		"a layout no file holds does not compile");
	check(keymap::compile(context.get(), {.layout = "us", .variant = "no-such-variant"})
			== nullptr,
		"a variant the layout does not have does not compile");
}

// The row to blame is the first name a keymap of the names up to it cannot be
// compiled with.
void the_name_that_breaks_the_keymap_is_found() {
	keymap::ContextPtr context = quiet_context();
	check(keymap::uncompilable(context.get(), {}) == nullptr,
		"no names break nothing");
	check(keymap::uncompilable(context.get(), {.layout = "us,ru"}) == nullptr,
		"names that compile break nothing");
	check(keymap::uncompilable(context.get(), {.layout = "no-such-layout"})
			== &settings::keyboard_layout,
		"a layout that does not compile is the layout");
	check(keymap::uncompilable(context.get(),
			{.layout = "us", .variant = "no-such-variant", .options = "caps:escape"})
			== &settings::keyboard_variant,
		"a variant that does not compile is the variant");
	check(keymap::uncompilable(context.get(),
			{.layout = "no-such-layout", .variant = "no-such-variant"})
			== &settings::keyboard_layout,
		"the layout is blamed before the variant");
}

} // namespace

int main() {
	names_come_from_the_settings();
	names_compile_to_their_layouts();
	the_name_that_breaks_the_keymap_is_found();

	if (failures == 0) {
		std::printf("ALL PASSED\n");
		return 0;
	}
	std::printf("%d failure(s)\n", failures);
	return 1;
}
