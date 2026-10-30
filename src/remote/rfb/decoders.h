#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "remote/rfb/client.h"
#include "remote/rfb/inflater.h"

namespace remote::rfb {

// The pixel format the client asks the server for, and so the one every
// decoder reads: 32 bits, depth 24, little-endian, true colour.
namespace pixel_format {
constexpr std::uint8_t bits_per_pixel = 32;
constexpr std::uint8_t depth = 24;
constexpr std::uint16_t channel_max = 255;
constexpr std::uint8_t red_shift = 16;
constexpr std::uint8_t green_shift = 8;
constexpr std::uint8_t blue_shift = 0;
constexpr std::size_t bytes_per_pixel = bits_per_pixel / 8;
// ZRLE sends the 3 low bytes of such a pixel.
constexpr std::size_t bytes_per_cpixel = 3;
} // namespace pixel_format

enum class Encoding : std::int32_t {
	raw = 0,
	copy_rect = 1,
	zlib = 6,
	zrle = 16,
	cursor = -239,
	desktop_size = -223,
	last_rect = -224,
};

// What SetEncodings asks for, most preferred first.
constexpr std::array requested_encodings{Encoding::zrle, Encoding::zlib, Encoding::copy_rect,
	Encoding::raw, Encoding::cursor, Encoding::desktop_size, Encoding::last_rect};

// What a screen, a cursor and a compressed rectangle may be before the client
// refuses them. The screen is at most 8192 x 4320 pixels (142 MB). Whatever a
// server sends, the client's own buffers hold at most 3.2 screens (453 MB): the
// screen, and beside it either a ZRLE rectangle's compressed body with what it
// inflates to (3.17 screens), or the new screen of a DesktopSize (2 screens).
// A buffer is allocated once at the size it needs, and one kept from a message
// to the next is let go above `max_retained_bytes`. test_memory_bound in
// tests/test_remote_rfb.cpp counts what `operator new` hands out while a server
// sends the worst of each kind.
constexpr std::size_t max_screen_pixels = std::size_t{8192} * 4320;
constexpr int max_cursor_edge = 1024;
constexpr std::size_t max_retained_bytes = std::size_t{1} << 24;

// The compressed bytes a rectangle whose data inflates to at most `inflated`
// can take: deflate adds a few bytes to data it cannot shrink.
std::size_t compressed_limit(std::size_t inflated);

// Gives a buffer's memory back if it holds more than `max_retained_bytes`.
void release_if_large(std::vector<std::uint8_t> &buffer);

// What is known of a rectangle's body from the bytes that have arrived.
struct Framing {
	enum class State {
		incomplete, // `bytes` is how many bytes the body needs so far, more than arrived
		complete,   // `bytes` is the body's length
		refused,    // `reason` is the sentence
	};
	State state = State::incomplete;
	std::size_t bytes = 0;
	std::string reason;
};

// The rectangle encodings that draw pixels, with the zlib streams two of them
// keep for the whole connection.
class Decoders {
public:
	// How long the body of a rectangle in `encoding` is, from the `available`
	// bytes after its header. A pixel encoding's rectangle must lie within
	// `screen`; an encoding the client did not ask for is refused by number.
	Framing frame(const Framebuffer &screen, std::int32_t encoding, const Rect &rect,
		std::span<const std::uint8_t> available) const;

	// Draws a whole body of Raw, CopyRect, zlib or ZRLE into `screen`; the
	// sentence for a body that is damaged. Zlib and ZRLE keep their streams.
	std::expected<void, std::string> draw(Framebuffer &screen, Encoding encoding, const Rect &rect,
		std::span<const std::uint8_t> body);

private:
	// Inflates a compressed body into `inflated_` and draws it.
	std::expected<void, std::string> draw_compressed(Framebuffer &screen, Encoding encoding, const Rect &rect,
		std::span<const std::uint8_t> data);

	Inflater zlib_;
	Inflater zrle_;
	// What the last compressed rectangle inflated to, kept for its capacity.
	std::vector<std::uint8_t> inflated_;
};

// The Cursor pseudo-encoding: `rect`'s position is the hot spot, its size the
// cursor's; the body is the pixels, then a mask of one bit a pixel, each row
// padded to a byte, the first pixel in the high bit.
std::expected<Cursor, std::string> decode_cursor(const Rect &rect, std::span<const std::uint8_t> body);

// DesktopSize: the screen at the new size, the top-left part both sizes share
// kept and the rest black; the sentence for a size the client will not take.
std::expected<void, std::string> resize(Framebuffer &screen, int width, int height);

} // namespace remote::rfb
