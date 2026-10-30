#include "windows/switcher.h"

#include <cairo.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>

#include "canvas/overview_chrome.h"
#include "core/config.h"
#include "core/server.h"
#include "platform/output.h"
#include "render/draw.h"
#include "render/pass.h"
#include "windows/view.h"

namespace {

constexpr uint32_t hold_mods = WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO;
constexpr std::size_t no_tile = static_cast<std::size_t>(-1);

const char *title_of(const View &view) {
	const char *title = view.shell_title();
	if (title != nullptr && title[0] != '\0') {
		return title;
	}
	const char *app_id = view.shell_app_id();
	return app_id != nullptr && app_id[0] != '\0' ? app_id : "Window";
}

// The icon a tile draws, and whether it is the window's own buffer, which is
// scaled to the icon's square where a theme's icon is drawn as it is.
struct TileIcon {
	cairo_surface_t *surface = nullptr;
	bool own_buffer = false;
};

// The first of these that gives one (docs/intents/windows/switcher.md): the
// window's own icon, by its buffer nearest the drawn size or else by its name;
// the desktop entry's icon; the theme's icon named by the app id, as written
// or in lower case. What a client chose (its icon's name, its app id) is looked
// up as a name only; the entry's icon may be a path, as its file gives it.
TileIcon tile_icon(Icons &icons, const EntryLookup &entries, const View &view, int device) {
	if (const ToplevelIcon *own = view.icon.get()) {
		if (cairo_surface_t *buffer = own->nearest(device)) {
			return {buffer, true};
		}
		if (cairo_surface_t *named = icons.lookup_name(own->name(), device)) {
			return {named, false};
		}
	}
	const char *app_id = view.shell_app_id();
	if (app_id == nullptr || app_id[0] == '\0') {
		return {};
	}
	if (const App *entry = entries.find(app_id)) {
		if (cairo_surface_t *entry_icon = icons.lookup(entry->icon, device)) {
			return {entry_icon, false};
		}
	}
	if (cairo_surface_t *by_id = icons.lookup_name(app_id, device)) {
		return {by_id, false};
	}
	std::string lower = app_id;
	std::ranges::transform(lower, lower.begin(),
		[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return {icons.lookup_name(lower, device), false};
}

// The tile's icon, else a square with the title's first letter.
void draw_window_icon(cairo_t *cr, Icons &icons, const EntryLookup &entries, const View &view,
		double x, double y, float scale, const config::Palette &pal) {
	int device = static_cast<int>(config::switcher_icon * scale + 0.5f);
	TileIcon icon = tile_icon(icons, entries, view, device);
	if (icon.surface != nullptr) {
		int dw = cairo_image_surface_get_width(icon.surface);
		int dh = cairo_image_surface_get_height(icon.surface);
		if (dw > 0 && dh > 0) {
			double square = config::switcher_icon * scale;
			double zoom = icon.own_buffer ? square / std::max(dw, dh) : 1.0;
			// The cr is scaled by `scale`; counter-scale so the icon's device
			// pixels map 1:1, centred in the logical square.
			cairo_save(cr);
			cairo_translate(cr, x, y);
			cairo_scale(cr, 1.0 / scale, 1.0 / scale);
			cairo_translate(cr, (square - dw * zoom) / 2.0, (square - dh * zoom) / 2.0);
			cairo_scale(cr, zoom, zoom);
			cairo_set_source_surface(cr, icon.surface, 0, 0);
			cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
			cairo_paint(cr);
			cairo_restore(cr);
			return;
		}
	}
	rounded_path(cr, x, y, config::switcher_icon, config::switcher_icon, 4);
	set_source_rgba32(cr, pal.launcher_selected);
	cairo_fill(cr);
	char letter[2] = {static_cast<char>(std::toupper(static_cast<unsigned char>(
		title_of(view)[0]))), '\0'};
	paint_text(cr, letter, config::ui_font_bold, pal.accent_text,
		x + config::switcher_icon / 2.0, y + config::switcher_icon / 2.0, TextAnchor::centre);
}

} // namespace

Switcher::Switcher(Server &server)
	: server_(server), panel_(server.text_cache) {
}

Switcher::~Switcher() {
	finish();
}

SwitcherLayout Switcher::layout_on(const Output &output) const {
	return switcher_layout(entries_.size(), output.width, output.height, first_row_);
}

View *Switcher::selected_view() const {
	return active_ && selected_ < entries_.size() ? entries_[selected_] : nullptr;
}

void Switcher::step(Output *output, int delta, uint32_t held) {
	if (active_) {
		move(delta, 0);
		return;
	}
	if (output == nullptr) {
		return;
	}
	std::vector<View *> order = server_.focus.cycle_order();
	bool front_focused = !order.empty() && order.front() == server_.focus.focused_view();
	std::optional<std::size_t> start = switcher_start(order.size(), front_focused, delta < 0);
	if (!start.has_value()) {
		return;
	}
	entries_ = std::move(order);
	selected_ = *start;
	output_ = output;
	hold_ = held & hold_mods;
	first_row_ = 0;
	pressed_tile_ = no_tile;
	active_ = true;
	first_row_ = switcher_first_row(layout_on(*output), selected_);
	if (hold_ == 0) {
		show();
		return;
	}
	// Released within the delay, the chord goes without the panel flashing.
	if (timer_ == nullptr) {
		timer_.reset(wl_event_loop_add_timer(server_.loop, &Switcher::handle_timer, this));
	}
	if (timer_ != nullptr) {
		wl_event_source_timer_update(timer_.get(), config::switcher_delay_ms);
	}
}

int Switcher::handle_timer(void *data) {
	auto *self = static_cast<Switcher *>(data);
	if (self->active_ && !self->shown_) {
		self->show();
	}
	return 0;
}

void Switcher::show() {
	shown_ = true;
	if (timer_ != nullptr) {
		wl_event_source_timer_update(timer_.get(), 0);
	}
	panel_.invalidate(*output_);
}

void Switcher::move(int dx, int dy) {
	if (!active_) {
		return;
	}
	SwitcherLayout layout = layout_on(*output_);
	selected_ = switcher_step(entries_.size(), layout.columns, selected_, dx, dy);
	first_row_ = switcher_first_row(layout, selected_);
	if (!shown_) {
		show();
		return;
	}
	panel_.invalidate(*output_);
}

void Switcher::go() {
	View *target = selected_view();
	close();
	if (target != nullptr) {
		target->activate();
	}
}

void Switcher::cancel() {
	close();
}

void Switcher::close() {
	Output *output = output_;
	active_ = false;
	shown_ = false;
	output_ = nullptr;
	entries_.clear();
	if (timer_ != nullptr) {
		wl_event_source_timer_update(timer_.get(), 0);
	}
	panel_.drop();
	if (output != nullptr) {
		output->damage();
	}
}

void Switcher::window_changed(View &view) {
	if (shown_ && std::ranges::contains(entries_, &view)) {
		panel_.invalidate(*output_);
	}
}

void Switcher::forget(View &view) {
	auto it = std::ranges::find(entries_, &view);
	if (it == entries_.end()) {
		return;
	}
	std::size_t index = static_cast<std::size_t>(it - entries_.begin());
	entries_.erase(it);
	if (entries_.empty()) {
		close();
		return;
	}
	if (index < selected_ || selected_ >= entries_.size()) {
		selected_ = std::min(selected_ > 0 ? selected_ - 1 : 0, entries_.size() - 1);
	}
	first_row_ = switcher_first_row(layout_on(*output_), selected_);
	if (shown_) {
		panel_.invalidate(*output_);
	}
}

bool Switcher::react(xkb_keysym_t sym, uint32_t mods) {
	switch (sym) {
	case XKB_KEY_Escape:
		cancel();
		return true;
	case XKB_KEY_Return:
	case XKB_KEY_KP_Enter:
		go();
		return true;
	case XKB_KEY_Tab:
		move((mods & WLR_MODIFIER_SHIFT) != 0 ? -1 : 1, 0);
		return true;
	case XKB_KEY_ISO_Left_Tab:
		move(-1, 0);
		return true;
	case XKB_KEY_Left:
		move(-1, 0);
		return true;
	case XKB_KEY_Right:
		move(1, 0);
		return true;
	case XKB_KEY_Up:
		move(0, -1);
		return true;
	case XKB_KEY_Down:
		move(0, 1);
		return true;
	default:
		break;
	}
	// The chords that open it step on while it is open, whatever they were
	// rebound to.
	int direction = server_.bindings.switcher_chord(sym, mods);
	if (direction != 0) {
		move(direction, 0);
		return true;
	}
	return false;
}

void Switcher::key(const KeyPress &press) {
	press.syms.any([&](xkb_keysym_t sym) { return react(sym, press.mods); });
}

void Switcher::modifiers(uint32_t held) {
	if (active_ && hold_ != 0 && (held & hold_) != hold_) {
		go();
	}
}

bool Switcher::takes_pointer_at(const Output &output, double, double) const {
	return shown_ && output_ == &output;
}

bool Switcher::pointer_motion(Output &output, double ox, double oy) {
	if (!shown_ || output_ != &output) {
		return false;
	}
	SwitcherLayout layout = layout_on(output);
	if (!wlr_box_contains_point(&layout.panel, ox, oy)) {
		return false;
	}
	std::optional<std::size_t> tile = layout.tile_at(ox, oy);
	if (tile.has_value() && *tile != selected_) {
		selected_ = *tile;
		panel_.invalidate(output);
	}
	return true;
}

bool Switcher::pointer_button(Output &output, double ox, double oy, uint32_t, bool pressed) {
	if (!shown_ || output_ != &output) {
		return false;
	}
	SwitcherLayout layout = layout_on(output);
	bool inside = wlr_box_contains_point(&layout.panel, ox, oy);
	std::optional<std::size_t> tile = inside ? layout.tile_at(ox, oy) : std::nullopt;
	if (pressed) {
		if (!inside) {
			cancel();
			return true;
		}
		pressed_tile_ = tile.value_or(no_tile);
		return true;
	}
	if (tile.has_value() && *tile == pressed_tile_) {
		selected_ = *tile;
		go();
		return true;
	}
	pressed_tile_ = no_tile;
	return true;
}

bool Switcher::pointer_axis(Output &output, double ox, double oy, wl_pointer_axis, double delta) {
	if (!shown_ || output_ != &output) {
		return false;
	}
	SwitcherLayout layout = layout_on(output);
	if (!wlr_box_contains_point(&layout.panel, ox, oy)) {
		return false;
	}
	if (delta != 0) {
		move(delta > 0 ? 1 : -1, 0);
	}
	return true;
}

TexturePtr Switcher::draw_panel(const Output &output, const SwitcherLayout &layout) {
	float scale = output.wlr->scale;
	const wlr_box &box = layout.panel;
	int dev_w = std::max(static_cast<int>(std::ceil(box.width * scale)), 1);
	int dev_h = std::max(static_cast<int>(std::ceil(box.height * scale)), 1);
	CairoSurfacePtr surf(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, dev_w, dev_h));
	CairoPtr cr_owner(cairo_create(surf.get()));
	cairo_t *cr = cr_owner.get();
	cairo_scale(cr, scale, scale);
	// The layout's boxes are output-local; the picture starts at the card.
	cairo_translate(cr, -box.x, -box.y);
	const config::Palette &pal = server_.theme.colors();

	rounded_path(cr, box.x, box.y, box.width, box.height, 8);
	set_source_rgba32(cr, pal.launcher);
	cairo_fill(cr);
	rounded_path(cr, box.x + 0.5, box.y + 0.5, box.width - 1, box.height - 1, 7.5);
	set_source_rgba32(cr, pal.launcher_border);
	cairo_set_line_width(cr, 1.0);
	cairo_stroke(cr);

	for (const SwitcherTile &tile : layout.tiles) {
		const View &view = *entries_[tile.index];
		const wlr_box &tb = tile.box;
		rounded_path(cr, tb.x, tb.y, tb.width, tb.height, 6);
		set_source_rgba32(cr, pal.launcher_search);
		cairo_fill(cr);
		if (tile.index == selected_) {
			rounded_path(cr, tb.x + 1, tb.y + 1, tb.width - 2, tb.height - 2, 5);
			set_source_rgba32(cr, pal.accent);
			cairo_set_line_width(cr, 2.0);
			cairo_stroke(cr);
		}
		double icon_x = tile.header.x + 8;
		double icon_y = tile.header.y + (tile.header.height - config::switcher_icon) / 2.0;
		draw_window_icon(cr, icons_, server_.desktop_entries, view, icon_x, icon_y, scale, pal);
		double text_x = icon_x + config::switcher_icon + 8;
		int avail = tile.header.x + tile.header.width - 8 - static_cast<int>(text_x);
		paint_text(cr, title_of(view), config::ui_font,
			view.minimized ? pal.launcher_dim_text : pal.launcher_text, text_x,
			tile.header.y + tile.header.height / 2.0, TextAnchor::middle_left, avail);
	}
	return texture_from_cairo(server_.renderer, surf.get());
}

void Switcher::draw(const RenderCtx &ctx) {
	Output &output = *ctx.output;
	if (!shown_ || output_ != &output) {
		return;
	}
	SwitcherLayout layout = layout_on(output);
	wlr_texture *texture = panel_.get(output.wlr->scale, layout.panel,
		[&] { return draw_panel(output, layout); });
	if (texture == nullptr) {
		return;
	}
	draw_logical_rect(ctx, 0, 0, output.width, output.height,
		color_rgba(server_.theme.colors().launcher_backdrop));
	const wlr_box &panel = layout.panel;
	draw_ui_texture(ctx, texture, panel.x, panel.y, panel.width, panel.height, 1.0);
	for (const SwitcherTile &tile : layout.tiles) {
		draw_view_thumbnail(ctx, *entries_[tile.index], tile.thumb);
	}
}

void Switcher::output_gone(Output &output) {
	if (active_ && output_ == &output) {
		cancel();
	}
}

void Switcher::finish() {
	timer_.reset();
	active_ = false;
	shown_ = false;
	output_ = nullptr;
	entries_.clear();
	panel_.drop();
	icons_.clear();
}
