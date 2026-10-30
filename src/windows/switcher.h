#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>
#include <xkbcommon/xkbcommon.h>
#include "apps/icons.h"
#include "core/util.h"
#include "input/ui_layer.h"
#include "render/cached_texture.h"
#include "windows/switcher_layout.h"

class Output;
class Server;
class View;

// The Alt+Tab window switcher (docs/intents/windows/switcher.md): a centred
// panel of every window, most recently used first, that the chord's modifiers
// held keep open and their release closes by going to the selected one.
// The chords, the keys, the pointer and any gesture share the verbs `step`,
// `move`, `go` and `cancel`.
class Switcher final : public UiLayer {
public:
	explicit Switcher(Server &server);
	~Switcher();
	Switcher(const Switcher &) = delete;
	Switcher &operator=(const Switcher &) = delete;

	// The switch chord ran on `output` with `held` modifiers down. Closed:
	// opens with the previously used window selected, or the least recently
	// used one for a negative `delta`; with no other window to go to nothing
	// happens. Open: moves the selection by `delta` windows. The modifiers
	// held that keep the panel open are the chord's Ctrl, Alt and Super; with
	// none it stays until Return, Escape or a click.
	void step(Output *output, int delta, uint32_t held);
	// Moves the selection a column and a row at a time; sideways wraps.
	void move(int dx, int dy);
	// Goes to the selected window through View::activate and closes.
	void go();
	// Closes and stays where it was.
	void cancel();
	// `view` is going: it leaves the entries.
	void forget(View &view);
	// `view`'s icon changed: a panel that is open draws it again.
	void window_changed(View &view);

	bool active() const { return active_; }
	// The panel is on screen: false while a quick Alt+Tab is still within
	// config::switcher_delay_ms.
	bool shown() const { return shown_; }
	// The selected window; nullptr when closed.
	View *selected_view() const;

	bool owns_keyboard() const override { return active_; }
	void key(const KeyPress &press) override;
	bool allows_tap() const override { return false; }
	void modifiers(uint32_t held) override;

	bool takes_pointer_at(const Output &output, double ox, double oy) const override;
	bool pointer_motion(Output &output, double ox, double oy) override;
	bool pointer_button(Output &output, double ox, double oy, uint32_t button,
		bool pressed) override;
	bool pointer_axis(Output &output, double ox, double oy,
		wl_pointer_axis orientation, double delta) override;
	bool blocks_gestures() const override { return active_; }
	const char *cursor_image() const override { return "default"; }

	void draw(const RenderCtx &ctx) override;
	void output_gone(Output &output) override;
	void finish() override;

private:
	Server &server_;
	Icons icons_;

	bool active_ = false;
	bool shown_ = false;
	Output *output_ = nullptr;
	uint32_t hold_ = 0; // the modifiers whose release goes; 0 stays open
	std::vector<View *> entries_; // Focus::cycle_order() as it was at opening
	std::size_t selected_ = 0;
	std::size_t first_row_ = 0;
	std::size_t pressed_tile_ = static_cast<std::size_t>(-1);

	EventSourcePtr timer_;
	CachedTexture<wlr_box> panel_;

	static int handle_timer(void *data);
	void show();
	void close();
	bool react(xkb_keysym_t sym, uint32_t mods);
	SwitcherLayout layout_on(const Output &output) const;
	TexturePtr draw_panel(const Output &output, const SwitcherLayout &layout);
};
