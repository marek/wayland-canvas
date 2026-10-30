#include "remote/rfb/decoders.h"

#include <algorithm>
#include <cstring>
#include <format>

#include "remote/rfb/wire.h"
#include "remote/rfb/zrle.h"

namespace remote::rfb {

namespace {

constexpr std::size_t length_prefix_bytes = 4;
constexpr std::size_t copy_source_bytes = 4;
constexpr std::size_t mask_row_alignment = 8;
constexpr std::uint32_t pixel_mask = 0x00FFFFFF;
constexpr std::uint32_t opaque = 0xFF000000;

constexpr std::string_view outside_screen = "Screen Sharing sent a picture outside its screen";
constexpr std::string_view damaged = "Screen Sharing sent a damaged picture";
constexpr std::string_view compressed_too_long = "Screen Sharing sent a compressed picture larger than its rectangle";
constexpr std::string_view cursor_too_large = "Screen Sharing sent a mouse cursor larger than this session accepts";
constexpr std::string_view screen_too_large = "Screen Sharing's screen is larger than this session can show";
constexpr std::string_view screen_without_size = "Screen Sharing reports a screen of no size";

std::unexpected<std::string> fail(std::string_view reason) {
	return std::unexpected{std::string{reason}};
}

std::string unreadable(std::int32_t encoding) {
	return std::format("Screen Sharing sent a picture in encoding {}, which this session cannot read", encoding);
}

bool within(const Framebuffer &screen, const Rect &rect) {
	return rect.x >= 0 && rect.y >= 0 && rect.width >= 0 && rect.height >= 0
		&& rect.x + rect.width <= screen.width && rect.y + rect.height <= screen.height;
}

std::size_t area(const Rect &rect) {
	return static_cast<std::size_t>(rect.width) * static_cast<std::size_t>(rect.height);
}

Framing incomplete(std::size_t needed) {
	return {Framing::State::incomplete, needed, {}};
}

Framing complete(std::size_t length) {
	return {Framing::State::complete, length, {}};
}

Framing refused(std::string reason) {
	return {Framing::State::refused, 0, std::move(reason)};
}

// Whether `available` holds `needed` bytes.
Framing body_of(std::size_t needed, std::span<const std::uint8_t> available) {
	return available.size() < needed ? incomplete(needed) : complete(needed);
}

// A compressed rectangle: a 4-byte length, then that many bytes.
Framing compressed_body(std::span<const std::uint8_t> available) {
	if (available.size() < length_prefix_bytes) {
		return incomplete(length_prefix_bytes);
	}
	return body_of(length_prefix_bytes + wire::u32(available, 0), available);
}

// Raw pixels, `rect`'s worth, from `bytes`.
void draw_pixels(Framebuffer &screen, const Rect &rect, std::span<const std::uint8_t> bytes) {
	std::size_t at = 0;
	for (int y = 0; y < rect.height; y++) {
		std::uint32_t *row = screen.pixels.data()
			+ static_cast<std::size_t>(rect.y + y) * static_cast<std::size_t>(screen.width)
			+ static_cast<std::size_t>(rect.x);
		for (int x = 0; x < rect.width; x++) {
			row[x] = wire::u32le(bytes, at) & pixel_mask;
			at += pixel_format::bytes_per_pixel;
		}
	}
}

// The part of the screen at (`source_x`, `source_y`) copied to `rect`, as if
// the whole source were read first: rows run towards the source's far side,
// and each row moves as one block.
void copy_rect(Framebuffer &screen, const Rect &rect, int source_x, int source_y) {
	const std::size_t stride = static_cast<std::size_t>(screen.width);
	const std::size_t row_bytes = static_cast<std::size_t>(rect.width) * sizeof(std::uint32_t);
	const bool upwards = rect.y > source_y;
	for (int i = 0; i < rect.height; i++) {
		const std::size_t row = static_cast<std::size_t>(upwards ? rect.height - 1 - i : i);
		std::memmove(screen.pixels.data() + (static_cast<std::size_t>(rect.y) + row) * stride + static_cast<std::size_t>(rect.x),
			screen.pixels.data() + (static_cast<std::size_t>(source_y) + row) * stride + static_cast<std::size_t>(source_x),
			row_bytes);
	}
}

} // namespace

std::size_t compressed_limit(std::size_t inflated) {
	return inflated + inflated / 8 + 1024;
}

void release_if_large(std::vector<std::uint8_t> &buffer) {
	if (buffer.capacity() > max_retained_bytes) {
		std::vector<std::uint8_t>{}.swap(buffer);
	}
}

Framing Decoders::frame(const Framebuffer &screen, std::int32_t encoding, const Rect &rect,
		std::span<const std::uint8_t> available) const {
	switch (static_cast<Encoding>(encoding)) {
	case Encoding::raw:
		if (!within(screen, rect)) {
			return refused(std::string{outside_screen});
		}
		return body_of(area(rect) * pixel_format::bytes_per_pixel, available);
	case Encoding::copy_rect: {
		if (!within(screen, rect)) {
			return refused(std::string{outside_screen});
		}
		Framing source = body_of(copy_source_bytes, available);
		if (source.state != Framing::State::complete) {
			return source;
		}
		const Rect from{wire::u16(available, 0), wire::u16(available, 2), rect.width, rect.height};
		return within(screen, from) ? source : refused(std::string{outside_screen});
	}
	case Encoding::zlib:
	case Encoding::zrle: {
		if (!within(screen, rect)) {
			return refused(std::string{outside_screen});
		}
		const std::size_t inflated = encoding == static_cast<std::int32_t>(Encoding::zlib)
			? area(rect) * pixel_format::bytes_per_pixel : zrle_limit(rect);
		Framing framing = compressed_body(available);
		if (framing.bytes - length_prefix_bytes > compressed_limit(inflated)) {
			return refused(std::string{compressed_too_long});
		}
		return framing;
	}
	case Encoding::cursor:
		if (rect.width > max_cursor_edge || rect.height > max_cursor_edge) {
			return refused(std::string{cursor_too_large});
		}
		return body_of(area(rect) * pixel_format::bytes_per_pixel
			+ (static_cast<std::size_t>(rect.width) + mask_row_alignment - 1) / mask_row_alignment
				* static_cast<std::size_t>(rect.height), available);
	case Encoding::desktop_size:
	case Encoding::last_rect:
		return complete(0);
	}
	return refused(unreadable(encoding));
}

std::expected<void, std::string> Decoders::draw(Framebuffer &screen, Encoding encoding,
		const Rect &rect, std::span<const std::uint8_t> body) {
	if (!within(screen, rect)) {
		return fail(outside_screen);
	}
	switch (encoding) {
	case Encoding::raw:
		if (body.size() != area(rect) * pixel_format::bytes_per_pixel) {
			return fail(damaged);
		}
		draw_pixels(screen, rect, body);
		return {};
	case Encoding::copy_rect: {
		if (body.size() != copy_source_bytes) {
			return fail(damaged);
		}
		const int source_x = wire::u16(body, 0);
		const int source_y = wire::u16(body, 2);
		if (!within(screen, {source_x, source_y, rect.width, rect.height})) {
			return fail(outside_screen);
		}
		copy_rect(screen, rect, source_x, source_y);
		return {};
	}
	case Encoding::zlib:
	case Encoding::zrle: {
		if (body.size() < length_prefix_bytes || body.size() - length_prefix_bytes != wire::u32(body, 0)) {
			return fail(damaged);
		}
		std::expected<void, std::string> drawn = draw_compressed(screen, encoding, rect, body.subspan(length_prefix_bytes));
		release_if_large(inflated_);
		return drawn;
	}
	case Encoding::cursor:
	case Encoding::desktop_size:
	case Encoding::last_rect:
		break;
	}
	return std::unexpected{unreadable(static_cast<std::int32_t>(encoding))};
}

std::expected<void, std::string> Decoders::draw_compressed(Framebuffer &screen, Encoding encoding,
		const Rect &rect, std::span<const std::uint8_t> data) {
	if (encoding == Encoding::zlib) {
		const std::size_t size = area(rect) * pixel_format::bytes_per_pixel;
		std::expected<void, std::string> inflated = zlib_.inflate(data, size, inflated_);
		if (!inflated) {
			return inflated;
		}
		if (inflated_.size() != size) {
			return fail(damaged);
		}
		draw_pixels(screen, rect, inflated_);
		return {};
	}
	std::expected<void, std::string> inflated = zrle_.inflate(data, zrle_limit(rect), inflated_);
	if (!inflated) {
		return inflated;
	}
	return decode_zrle(screen, rect, inflated_);
}

std::expected<Cursor, std::string> decode_cursor(const Rect &rect, std::span<const std::uint8_t> body) {
	if (rect.width < 0 || rect.height < 0 || rect.width > max_cursor_edge || rect.height > max_cursor_edge) {
		return fail(cursor_too_large);
	}
	const std::size_t pixels_bytes = area(rect) * pixel_format::bytes_per_pixel;
	const std::size_t mask_row_bytes = (static_cast<std::size_t>(rect.width) + mask_row_alignment - 1) / mask_row_alignment;
	if (body.size() != pixels_bytes + mask_row_bytes * static_cast<std::size_t>(rect.height)) {
		return fail(damaged);
	}
	Cursor cursor{rect.width, rect.height, rect.x, rect.y, std::vector<std::uint32_t>(area(rect))};
	for (std::size_t y = 0; y < static_cast<std::size_t>(rect.height); y++) {
		for (std::size_t x = 0; x < static_cast<std::size_t>(rect.width); x++) {
			const std::uint8_t mask = body[pixels_bytes + y * mask_row_bytes + x / mask_row_alignment];
			const bool shown = ((mask >> (mask_row_alignment - 1 - x % mask_row_alignment)) & 1) != 0;
			const std::size_t pixel = y * static_cast<std::size_t>(rect.width) + x;
			cursor.argb[pixel] = shown
				? opaque | (wire::u32le(body, pixel * pixel_format::bytes_per_pixel) & pixel_mask) : 0;
		}
	}
	return cursor;
}

std::expected<void, std::string> resize(Framebuffer &screen, int width, int height) {
	if (width <= 0 || height <= 0) {
		return fail(screen_without_size);
	}
	if (static_cast<std::size_t>(width) * static_cast<std::size_t>(height) > max_screen_pixels) {
		return fail(screen_too_large);
	}
	if (width == screen.width && height == screen.height) {
		return {};
	}
	std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
	const int shared_width = std::min(width, screen.width);
	const int shared_height = std::min(height, screen.height);
	for (int y = 0; y < shared_height; y++) {
		std::copy_n(screen.pixels.begin() + static_cast<std::ptrdiff_t>(y) * screen.width, shared_width,
			pixels.begin() + static_cast<std::ptrdiff_t>(y) * width);
	}
	screen = {width, height, std::move(pixels)};
	return {};
}

} // namespace remote::rfb
