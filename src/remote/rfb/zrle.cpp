#include "remote/rfb/zrle.h"

#include <algorithm>
#include <format>
#include <vector>

#include "remote/rfb/decoders.h"

namespace remote::rfb {

namespace {

constexpr int tile_edge = 64;

// A tile's first byte: 0 raw, 1 solid, 2 to 16 a packed palette of that size,
// 128 plain RLE, 130 to 255 a palette RLE of the size less 128. 127 and 129
// (a palette reused from the last tile) are not allowed in ZRLE.
constexpr std::uint8_t kind_raw = 0;
constexpr std::uint8_t kind_solid = 1;
constexpr std::uint8_t kind_packed_last = 16;
constexpr std::uint8_t kind_plain_rle = 128;
constexpr std::uint8_t kind_palette_rle_first = 130;
constexpr std::uint8_t run_flag = 0x80;
constexpr std::uint8_t run_continues = 255;

constexpr std::size_t max_palette_bytes = 127 * pixel_format::bytes_per_cpixel;
// kind byte and palette, for a tile of any kind
constexpr std::size_t max_tile_overhead = 1 + max_palette_bytes;
// a plain RLE run of one pixel: the pixel and a length byte
constexpr std::size_t max_pixel_bytes = pixel_format::bytes_per_cpixel + 1;

constexpr std::string_view damaged = "Screen Sharing sent a damaged picture";

std::unexpected<std::string> fail(std::string_view reason) {
	return std::unexpected{std::string{reason}};
}

// The tile's bytes, which a read past the end of marks as short instead of
// reading.
class Reader {
public:
	explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

	bool ok() const { return ok_; }
	std::size_t left() const { return bytes_.size() - at_; }

	std::uint8_t u8() {
		if (left() < 1) {
			ok_ = false;
			return 0;
		}
		return bytes_[at_++];
	}

	// The next `count` bytes, or none when fewer are left.
	std::span<const std::uint8_t> take(std::size_t count) {
		if (left() < count) {
			ok_ = false;
			at_ = bytes_.size();
			return {};
		}
		std::span<const std::uint8_t> taken = bytes_.subspan(at_, count);
		at_ += count;
		return taken;
	}

	// A run's length: one more than the sum of the bytes up to the first that
	// is not 255.
	std::size_t run_length() {
		std::size_t length = 1;
		std::uint8_t byte = run_continues;
		while (byte == run_continues && ok_) {
			byte = u8();
			length += byte;
		}
		return length;
	}

private:
	std::span<const std::uint8_t> bytes_;
	std::size_t at_ = 0;
	bool ok_ = true;
};

// The 3 bytes of a pixel, low byte first.
std::uint32_t cpixel(std::span<const std::uint8_t> bytes, std::size_t at) {
	return static_cast<std::uint32_t>(bytes[at]) | static_cast<std::uint32_t>(bytes[at + 1]) << 8
		| static_cast<std::uint32_t>(bytes[at + 2]) << 16;
}

std::vector<std::uint32_t> read_palette(Reader &reader, std::size_t size) {
	std::span<const std::uint8_t> bytes = reader.take(size * pixel_format::bytes_per_cpixel);
	std::vector<std::uint32_t> palette;
	if (!reader.ok()) {
		return palette;
	}
	palette.reserve(size);
	for (std::size_t i = 0; i < size; i++) {
		palette.push_back(cpixel(bytes, i * pixel_format::bytes_per_cpixel));
	}
	return palette;
}

// One tile's place in the screen.
class Tile {
public:
	Tile(Framebuffer &screen, const Rect &rect, int x, int y) :
		width_(static_cast<std::size_t>(std::min(tile_edge, rect.width - x))),
		height_(static_cast<std::size_t>(std::min(tile_edge, rect.height - y))),
		stride_(static_cast<std::size_t>(screen.width)),
		origin_(screen.pixels.data() + static_cast<std::size_t>(rect.y + y) * stride_
			+ static_cast<std::size_t>(rect.x + x)) {}

	std::size_t width() const { return width_; }
	std::size_t height() const { return height_; }
	std::size_t pixels() const { return width_ * height_; }
	std::uint32_t *row(std::size_t y) { return origin_ + y * stride_; }

	// `count` pixels of `pixel`, in reading order from the pixel at `from`.
	void fill(std::size_t from, std::size_t count, std::uint32_t pixel) {
		std::size_t y = from / width_;
		std::size_t x = from % width_;
		while (count > 0) {
			const std::size_t run = std::min(count, width_ - x);
			std::fill_n(row(y) + x, run, pixel);
			count -= run;
			y++;
			x = 0;
		}
	}

private:
	std::size_t width_;
	std::size_t height_;
	std::size_t stride_;
	std::uint32_t *origin_;
};

void decode_raw(Reader &reader, Tile &tile) {
	std::span<const std::uint8_t> bytes = reader.take(tile.pixels() * pixel_format::bytes_per_cpixel);
	if (!reader.ok()) {
		return;
	}
	std::size_t at = 0;
	for (std::size_t y = 0; y < tile.height(); y++) {
		std::uint32_t *row = tile.row(y);
		for (std::size_t x = 0; x < tile.width(); x++) {
			row[x] = cpixel(bytes, at);
			at += pixel_format::bytes_per_cpixel;
		}
	}
}

bool decode_packed(Reader &reader, Tile &tile, std::size_t palette_size) {
	const std::vector<std::uint32_t> palette = read_palette(reader, palette_size);
	const std::size_t bits = palette_size == 2 ? 1 : palette_size <= 4 ? 2 : 4;
	const std::size_t row_bytes = (tile.width() * bits + 7) / 8;
	std::span<const std::uint8_t> packed = reader.take(row_bytes * tile.height());
	if (!reader.ok()) {
		return true;
	}
	const unsigned mask = (1U << bits) - 1;
	for (std::size_t y = 0; y < tile.height(); y++) {
		std::uint32_t *row = tile.row(y);
		for (std::size_t x = 0; x < tile.width(); x++) {
			const std::size_t bit = x * bits;
			const unsigned index = (packed[y * row_bytes + bit / 8] >> (8 - bits - bit % 8)) & mask;
			if (index >= palette_size) {
				return false;
			}
			row[x] = palette[index];
		}
	}
	return true;
}

bool decode_plain_rle(Reader &reader, Tile &tile) {
	std::size_t done = 0;
	while (done < tile.pixels() && reader.ok()) {
		std::span<const std::uint8_t> pixel = reader.take(pixel_format::bytes_per_cpixel);
		const std::size_t length = reader.run_length();
		if (!reader.ok()) {
			return true;
		}
		if (length > tile.pixels() - done) {
			return false;
		}
		tile.fill(done, length, cpixel(pixel, 0));
		done += length;
	}
	return true;
}

bool decode_palette_rle(Reader &reader, Tile &tile, std::size_t palette_size) {
	const std::vector<std::uint32_t> palette = read_palette(reader, palette_size);
	std::size_t done = 0;
	while (done < tile.pixels() && reader.ok()) {
		const std::uint8_t entry = reader.u8();
		const std::size_t index = entry & ~run_flag;
		const std::size_t length = entry & run_flag ? reader.run_length() : 1;
		if (!reader.ok()) {
			return true;
		}
		if (index >= palette_size || length > tile.pixels() - done) {
			return false;
		}
		tile.fill(done, length, palette[index]);
		done += length;
	}
	return true;
}

// The sentence for a tile that is damaged; a tile cut short is the caller's,
// from the reader.
std::expected<void, std::string> decode_tile(Reader &reader, Tile &tile) {
	const std::uint8_t kind = reader.u8();
	bool sound = true;
	if (!reader.ok()) {
		return {};
	}
	if (kind == kind_raw) {
		decode_raw(reader, tile);
	} else if (kind == kind_solid) {
		std::span<const std::uint8_t> pixel = reader.take(pixel_format::bytes_per_cpixel);
		if (reader.ok()) {
			tile.fill(0, tile.pixels(), cpixel(pixel, 0));
		}
	} else if (kind <= kind_packed_last) {
		sound = decode_packed(reader, tile, kind);
	} else if (kind == kind_plain_rle) {
		sound = decode_plain_rle(reader, tile);
	} else if (kind >= kind_palette_rle_first) {
		sound = decode_palette_rle(reader, tile, kind - kind_plain_rle);
	} else {
		return fail(std::format("Screen Sharing sent a picture tile of kind {}, which this session cannot read", kind));
	}
	if (!sound) {
		return fail(damaged);
	}
	return {};
}

} // namespace

std::size_t zrle_limit(const Rect &rect) {
	const std::size_t columns = (static_cast<std::size_t>(rect.width) + tile_edge - 1) / tile_edge;
	const std::size_t rows = (static_cast<std::size_t>(rect.height) + tile_edge - 1) / tile_edge;
	return columns * rows * max_tile_overhead
		+ static_cast<std::size_t>(rect.width) * static_cast<std::size_t>(rect.height) * max_pixel_bytes;
}

std::expected<void, std::string> decode_zrle(Framebuffer &screen, const Rect &rect,
		std::span<const std::uint8_t> tiles) {
	Reader reader{tiles};
	for (int y = 0; y < rect.height; y += tile_edge) {
		for (int x = 0; x < rect.width; x += tile_edge) {
			Tile tile{screen, rect, x, y};
			std::expected<void, std::string> decoded = decode_tile(reader, tile);
			if (!decoded) {
				return decoded;
			}
			if (!reader.ok()) {
				return fail(damaged);
			}
		}
	}
	if (reader.left() != 0) {
		return fail(damaged);
	}
	return {};
}

} // namespace remote::rfb
