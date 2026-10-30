#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>

#include "remote/rfb/client.h"

namespace remote::rfb {

// The most bytes the tiles of a ZRLE rectangle can come to when inflated: a
// tile's kind byte and palette, and at worst 4 bytes for a pixel (plain RLE,
// one pixel to a run).
std::size_t zrle_limit(const Rect &rect);

// Draws the inflated tiles of a ZRLE rectangle (RFC 6143 7.7.6: 64 by 64
// pixel tiles in reading order, each in one of the TRLE kinds but a reused
// palette; a pixel is the 3 low bytes of the client's pixel format) into
// `screen`. The sentence for tiles that are damaged, cut short, or followed
// by bytes they do not use.
std::expected<void, std::string> decode_zrle(Framebuffer &screen, const Rect &rect,
	std::span<const std::uint8_t> tiles);

} // namespace remote::rfb
