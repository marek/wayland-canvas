// Unit tests for src/remote/rfb/: the RFB client of a Mac's Screen Sharing.
// Apple's login runs against vectors made outside our code, each decoder
// against rectangles encoded outside it, and the client against a scripted
// server fed in pieces of every size. tests/remote_rfb_fixtures.py makes
// tests/remote_rfb_fixtures.h.
// Run via `meson test` (test 'remote-rfb').

#include <zlib.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <functional>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "remote/rfb/apple_login.h"
#include "remote/rfb/client.h"
#include "remote/rfb/decoders.h"
#include "remote/rfb/latin1.h"
#include "remote/rfb/zrle.h"
#include "remote_rfb_fixtures.h"

namespace {

// The heap bytes the test holds through `operator new`, and the most it has held
// since `peak` was last set: test_memory_bound reads them around a hostile server.
namespace heap {
constexpr std::size_t header = alignof(std::max_align_t);
std::size_t live = 0;
std::size_t peak = 0;
} // namespace heap

} // namespace

void *operator new(std::size_t size) {
	void *block = std::malloc(size + heap::header);
	if (block == nullptr) {
		std::abort();
	}
	*static_cast<std::size_t *>(block) = size;
	heap::live += size;
	heap::peak = std::max(heap::peak, heap::live);
	return static_cast<char *>(block) + heap::header;
}

void operator delete(void *pointer) noexcept {
	if (pointer == nullptr) {
		return;
	}
	void *block = static_cast<char *>(pointer) - heap::header;
	heap::live -= *static_cast<std::size_t *>(block);
	std::free(block);
}

void operator delete(void *pointer, std::size_t) noexcept {
	operator delete(pointer);
}

namespace {

using namespace remote::rfb;
using unit::check;

using Bytes = std::vector<std::uint8_t>;

// What the server sends, or the client is expected to send, built by hand.
class Wire {
public:
	Wire &u8(unsigned value) {
		bytes_.push_back(static_cast<std::uint8_t>(value));
		return *this;
	}
	Wire &u16(unsigned value) { return u8(value >> 8).u8(value); }
	Wire &u32(std::uint32_t value) { return u16(value >> 16).u16(value & 0xFFFF); }
	Wire &s32(std::int32_t value) { return u32(static_cast<std::uint32_t>(value)); }
	Wire &pad(std::size_t count) {
		bytes_.insert(bytes_.end(), count, 0);
		return *this;
	}
	Wire &bytes(std::span<const std::uint8_t> data) {
		bytes_.insert(bytes_.end(), data.begin(), data.end());
		return *this;
	}
	Wire &text(std::string_view data) {
		bytes_.insert(bytes_.end(), data.begin(), data.end());
		return *this;
	}
	Wire &wire(const Wire &other) { return bytes(other.bytes_); }
	const Bytes &data() const { return bytes_; }

private:
	Bytes bytes_;
};

Wire rect_header(int x, int y, int width, int height, std::int32_t encoding) {
	return Wire{}.u16(x).u16(y).u16(width).u16(height).s32(encoding);
}

Wire update_header(unsigned rectangles) {
	return Wire{}.u8(0).pad(1).u16(rectangles);
}

Wire rectangle(const fixtures::Rectangle &rect) {
	return rect_header(rect.x, rect.y, rect.width, rect.height, rect.encoding).bytes(rect.body);
}

// --- pictures

std::vector<std::uint32_t> expand(std::span<const fixtures::Run> runs) {
	std::vector<std::uint32_t> pixels;
	for (const fixtures::Run &run : runs) {
		pixels.insert(pixels.end(), run.count, run.pixel);
	}
	return pixels;
}

Framebuffer black(int width, int height) {
	return {width, height, std::vector<std::uint32_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height))};
}

// The screen `rect` covers is the rectangle's picture, pixel for pixel.
void check_region(const Framebuffer &screen, const fixtures::Rectangle &rect, std::string_view what) {
	const std::vector<std::uint32_t> expected = expand(rect.pixels);
	check(expected.size() == static_cast<std::size_t>(rect.width * rect.height), std::format("{}: fixture size", what));
	check(rect.x + rect.width <= screen.width && rect.y + rect.height <= screen.height,
		std::format("{}: inside the screen", what));
	if (expected.size() != static_cast<std::size_t>(rect.width * rect.height)
		|| rect.x + rect.width > screen.width || rect.y + rect.height > screen.height) {
		return;
	}
	for (int y = 0; y < rect.height; y++) {
		for (int x = 0; x < rect.width; x++) {
			const std::uint32_t got = screen.pixels[static_cast<std::size_t>((rect.y + y) * screen.width + rect.x + x)];
			const std::uint32_t want = expected[static_cast<std::size_t>(y * rect.width + x)];
			if (got != want) {
				check(false, std::format("{}: pixel ({}, {}) is {:06x}, expected {:06x}", what, x, y, got, want));
				return;
			}
		}
	}
}

void paint(Framebuffer &reference, const fixtures::Rectangle &rect) {
	const std::vector<std::uint32_t> pixels = expand(rect.pixels);
	for (int y = 0; y < rect.height; y++) {
		for (int x = 0; x < rect.width; x++) {
			reference.pixels[static_cast<std::size_t>((rect.y + y) * reference.width + rect.x + x)] =
				pixels[static_cast<std::size_t>(y * rect.width + x)];
		}
	}
}

std::uint64_t fnv(std::span<const std::uint32_t> pixels) {
	std::uint64_t hash = 1469598103934665603ULL;
	for (std::uint32_t pixel : pixels) {
		hash = (hash ^ pixel) * 1099511628211ULL;
	}
	return hash;
}

bool contains(std::string_view text, std::string_view part) {
	return text.find(part) != std::string_view::npos;
}

// --- Apple's login

// The random source of a fixed vector: asked for the private key, then the filler.
struct Fixed {
	const fixtures::Login &login;
	int calls = 0;

	void operator()(std::span<std::uint8_t> out) {
		const std::span<const std::uint8_t> source = calls == 0 ? login.private_key : login.filler;
		check(calls < 2 && out.size() == source.size(),
			std::format("random asked for {} bytes as call {}", out.size(), calls));
		if (calls < 2 && out.size() == source.size()) {
			std::ranges::copy(source, out.begin());
		}
		calls++;
	}
};

apple_login::Group group_of(const fixtures::Login &login) {
	return {login.generator, login.prime, login.server_key};
}

void login_matches(const fixtures::Login &login, std::string_view what) {
	Fixed fixed{login};
	const auto reply = apple_login::reply(group_of(login), login.user, login.password, std::ref(fixed));
	check(reply.has_value(), std::format("{}: {}", what, reply ? "" : reply.error()));
	check(fixed.calls == 2, std::format("{}: random called {} times", what, fixed.calls));
	if (!reply) {
		return;
	}
	check(reply->size() == apple_login::block_bytes + login.prime.size(), std::format("{}: reply size", what));
	check(std::ranges::equal(*reply, login.expected), std::format("{}: ciphertext and public key", what));
}

void test_login_vectors() {
	login_matches(fixtures::login_1024, "1024-bit group");
	// keys whose big-endian bytes start with zero keep their full length; the user name and the
	// password fill their 63 bytes, so the NUL of the user's lands on the last byte of its field
	login_matches(fixtures::login_1536_short_keys, "1536-bit group, keys with a leading zero byte, 63-byte credentials");
	// the longest key the client takes: 512 bytes, on a generator other than 2
	check(fixtures::login_4096.prime.size() == apple_login::max_key_bytes, "the 4096-bit group is the longest key");
	login_matches(fixtures::login_4096, "4096-bit group, generator 5");
}

void test_login_refusals() {
	const fixtures::Login &login = fixtures::login_1024;
	const auto refused = [&](const apple_login::Group &group, std::string_view user, std::string_view password,
							 std::string_view part) {
		Fixed fixed{login};
		const auto reply = apple_login::reply(group, user, password, std::ref(fixed));
		check(!reply.has_value(), std::format("a login with {} is refused", part));
		check(!reply && contains(reply.error(), part), reply ? "" : reply.error());
		check(fixed.calls == 0, std::format("no key is made for {}", part));
	};
	const Bytes huge(apple_login::max_key_bytes + 1, 0x55);
	refused({2, huge, huge}, login.user, login.password, "key size");
	refused({2, {}, {}}, login.user, login.password, "key size");
	refused({2, login.prime, std::span{login.server_key}.first(64)}, login.user, login.password, "key size");
	// a field holds 63 bytes of text and its NUL: a 64th byte is refused, never cut off
	refused(group_of(login), std::string(64, 'u'), "secret", "at most 63 bytes");
	refused(group_of(login), "marek", std::string(64, 'p'), "at most 63 bytes");
	// the limit counts bytes, not characters: 32 two-byte characters are 64
	std::string wide;
	for (int i = 0; i < 32; i++) {
		wide += "\xC3\xBF";
	}
	refused(group_of(login), wide, "secret", "at most 63 bytes");
	refused(group_of(login), "marek", wide, "at most 63 bytes");

	// 63 bytes are taken, in either field and in both
	const struct {
		std::size_t user, password;
	} longest[] = {{63, 6}, {5, 63}, {63, 63}};
	for (const auto &size : longest) {
		Fixed fixed{login};
		const auto reply = apple_login::reply(group_of(login), std::string(size.user, 'u'),
			std::string(size.password, 'p'), std::ref(fixed));
		check(reply.has_value(), std::format("a user name of {} bytes and a password of {}", size.user, size.password));
	}
}

void test_system_random() {
	Bytes first(32);
	Bytes second(32);
	system_random(first);
	system_random(second);
	check(first != second, "two draws of the system's random differ");
	check(std::ranges::any_of(first, [](std::uint8_t byte) { return byte != 0; }), "a draw is not all zero");

	// a real draw makes a login whose public key is the group's size
	const fixtures::Login &login = fixtures::login_1024;
	const auto a = apple_login::reply(group_of(login), login.user, login.password, system_random);
	const auto b = apple_login::reply(group_of(login), login.user, login.password, system_random);
	check(a && b && a->size() == b->size() && *a != *b, "two logins with the system's random differ");
}

// --- the decoders

Rect rect_of(const fixtures::Rectangle &rect) {
	return {rect.x, rect.y, rect.width, rect.height};
}

void test_raw() {
	Decoders decoders;
	Framebuffer screen = black(8, 6);
	// pixels are B, G, R and a padding byte that is not part of the colour
	const Bytes body{0x03, 0x02, 0x01, 0xAA, 0x06, 0x05, 0x04, 0x00, 0x09, 0x08, 0x07, 0xFF,
		0x0C, 0x0B, 0x0A, 0x00, 0x0F, 0x0E, 0x0D, 0x00, 0x12, 0x11, 0x10, 0x00};
	check(decoders.draw(screen, Encoding::raw, {2, 1, 3, 2}, body).has_value(), "a raw rectangle is drawn");
	const std::uint32_t expected[] = {0x010203, 0x040506, 0x070809, 0x0A0B0C, 0x0D0E0F, 0x101112};
	for (int i = 0; i < 6; i++) {
		check(screen.pixels[static_cast<std::size_t>((1 + i / 3) * 8 + 2 + i % 3)] == expected[i],
			std::format("raw pixel {}", i));
	}
	check(std::ranges::count(screen.pixels, 0U) == 8 * 6 - 6, "a raw rectangle draws nothing outside itself");

	const auto short_body = decoders.draw(screen, Encoding::raw, {2, 1, 3, 2}, std::span{body}.first(20));
	check(!short_body && contains(short_body.error(), "damaged"), "a raw body of the wrong length is damaged");
	const auto outside = decoders.draw(screen, Encoding::raw, {6, 5, 3, 2}, body);
	check(!outside && contains(outside.error(), "outside its screen"), "a raw rectangle outside the screen");
}

void test_copy_rect() {
	Decoders decoders;
	// every pixel its own, so a wrong source shows
	const auto numbered = [] {
		Framebuffer screen = black(12, 10);
		for (int y = 0; y < 10; y++) {
			for (int x = 0; x < 12; x++) {
				screen.pixels[static_cast<std::size_t>(y * 12 + x)] = static_cast<std::uint32_t>(y * 100 + x + 1);
			}
		}
		return screen;
	};
	const int width = 6;
	const int height = 5;
	const int source_x = 3;
	const int source_y = 2;
	// the destination moves right, left, down, up and across both, each overlapping the source
	const int moves[][2] = {{2, 0}, {-2, 0}, {0, 2}, {0, -2}, {2, 2}, {-2, -2}, {2, -2}, {-2, 2}, {1, 1}, {-1, -1}};
	for (const auto &move : moves) {
		Framebuffer screen = numbered();
		const Framebuffer before = numbered();
		const Rect rect{source_x + move[0], source_y + move[1], width, height};
		const Bytes body = Wire{}.u16(source_x).u16(source_y).data();
		const auto drawn = decoders.draw(screen, Encoding::copy_rect, rect, body);
		check(drawn.has_value(), "a copy of a region onto itself");
		for (int y = 0; y < 10; y++) {
			for (int x = 0; x < 12; x++) {
				const bool inside = x >= rect.x && x < rect.x + width && y >= rect.y && y < rect.y + height;
				const std::uint32_t want = inside
					? before.pixels[static_cast<std::size_t>((source_y + y - rect.y) * 12 + source_x + x - rect.x)]
					: before.pixels[static_cast<std::size_t>(y * 12 + x)];
				if (screen.pixels[static_cast<std::size_t>(y * 12 + x)] != want) {
					check(false, std::format("copy by ({}, {}): pixel ({}, {}) is {}, expected {}", move[0], move[1],
						x, y, screen.pixels[static_cast<std::size_t>(y * 12 + x)], want));
					y = 10;
					break;
				}
			}
		}
	}

	Framebuffer screen = numbered();
	const auto outside = decoders.draw(screen, Encoding::copy_rect, {0, 0, 6, 5}, Wire{}.u16(8).u16(0).data());
	check(!outside && contains(outside.error(), "outside its screen"), "a copy from beyond the screen");
}

void test_zlib() {
	Decoders decoders;
	Framebuffer screen = black(fixtures::zlib_screen_width, fixtures::zlib_screen_height);
	Framebuffer reference = screen;
	for (const fixtures::Rectangle &rect : fixtures::zlib) {
		const auto drawn = decoders.draw(screen, Encoding::zlib, rect_of(rect), rect.body);
		check(drawn.has_value(), drawn ? "zlib rectangle" : drawn.error());
		check_region(screen, rect, "zlib rectangle");
		paint(reference, rect);
	}
	check(screen.pixels == reference.pixels, "a zlib stream continued over three rectangles draws only them");

	// the second rectangle points back into the first's data: alone it is no stream
	Decoders fresh;
	Framebuffer alone = black(fixtures::zlib_screen_width, fixtures::zlib_screen_height);
	const fixtures::Rectangle &second = fixtures::zlib[1];
	const auto broken = fresh.draw(alone, Encoding::zlib, rect_of(second), second.body);
	check(!broken && contains(broken.error(), "decompress"), "a continued zlib rectangle read without its start");

	// a length that does not match the body
	Decoders again;
	const fixtures::Rectangle &first = fixtures::zlib[0];
	const auto cut = again.draw(alone, Encoding::zlib, rect_of(first), std::span{first.body}.first(first.body.size() - 1));
	check(!cut && contains(cut.error(), "damaged"), "a zlib body shorter than its length");
}

void test_zrle() {
	Decoders decoders;
	Framebuffer screen = black(fixtures::zrle_screen_width, fixtures::zrle_screen_height);
	Framebuffer reference = screen;
	int index = 0;
	for (const fixtures::Rectangle &rect : fixtures::zrle) {
		const std::string what = std::format("ZRLE rectangle {}", index++);
		const auto drawn = decoders.draw(screen, Encoding::zrle, rect_of(rect), rect.body);
		check(drawn.has_value(), drawn ? what : std::format("{}: {}", what, drawn.error()));
		check_region(screen, rect, what);
		paint(reference, rect);
	}
	check(screen.pixels == reference.pixels, "ZRLE rectangles of one stream draw only themselves");

	for (const fixtures::Damaged &damaged : fixtures::zrle_damaged) {
		Decoders fresh;
		Framebuffer target = black(fixtures::zrle_screen_width, fixtures::zrle_screen_height);
		const auto drawn = fresh.draw(target, Encoding::zrle, {0, 0, damaged.width, damaged.height}, damaged.body);
		check(!drawn.has_value(), std::format("ZRLE {} is refused", damaged.name));
		check(!drawn && contains(drawn.error(), damaged.said),
			std::format("ZRLE {}: {}", damaged.name, drawn ? "" : drawn.error()));
	}

	// a stream that inflates to more than any picture of the rectangle's size can
	const Bytes zeros(1 << 20, 0);
	uLongf packed_size = compressBound(static_cast<uLong>(zeros.size()));
	Bytes packed(packed_size);
	check(compress(packed.data(), &packed_size, zeros.data(), static_cast<uLong>(zeros.size())) == Z_OK, "zlib compress");
	packed.resize(packed_size);
	Decoders bomb;
	Framebuffer target = black(8, 8);
	const auto bombed = bomb.draw(target, Encoding::zrle, {0, 0, 8, 8}, Wire{}.u32(static_cast<std::uint32_t>(packed.size())).bytes(packed).data());
	check(!bombed && contains(bombed.error(), "larger than its rectangle"), "a ZRLE body that inflates past its rectangle");
}

void test_frame() {
	const Decoders decoders;
	const Framebuffer screen = black(20, 14);
	const auto framed = [&](std::int32_t encoding, const Rect &rect, const Bytes &available) {
		return decoders.frame(screen, encoding, rect, available);
	};
	using State = Framing::State;

	// Raw: 4 x 3 pixels of 4 bytes
	const Bytes body(48, 0);
	for (std::size_t have : {std::size_t{0}, std::size_t{1}, std::size_t{47}}) {
		const Framing framing = framed(0, {0, 0, 4, 3}, Bytes(body.begin(), body.begin() + static_cast<std::ptrdiff_t>(have)));
		check(framing.state == State::incomplete && framing.bytes == 48, std::format("raw with {} bytes", have));
	}
	const Framing raw = framed(0, {0, 0, 4, 3}, body);
	check(raw.state == State::complete && raw.bytes == 48, "raw with all its bytes");

	// the compressed encodings: a length, then that many bytes
	for (std::int32_t encoding : {6, 16}) {
		check(framed(encoding, {0, 0, 4, 3}, {}).state == State::incomplete, "a length not yet read");
		const Framing no_length = framed(encoding, {0, 0, 4, 3}, Bytes(3, 0));
		check(no_length.state == State::incomplete && no_length.bytes == 4, "three of a length's four bytes");
		const Bytes partial = Wire{}.u32(10).pad(5).data();
		const Framing waiting = framed(encoding, {0, 0, 4, 3}, partial);
		check(waiting.state == State::incomplete && waiting.bytes == 14, "a compressed body not all there");
		const Bytes whole = Wire{}.u32(10).pad(10).data();
		const Framing done = framed(encoding, {0, 0, 4, 3}, whole);
		check(done.state == State::complete && done.bytes == 14, "a compressed body all there");
		const Framing huge = framed(encoding, {0, 0, 4, 3}, Wire{}.u32(1 << 24).data());
		check(huge.state == State::refused && contains(huge.reason, "larger than its rectangle"),
			"a compressed body larger than its rectangle");
	}

	const Framing copy = framed(1, {0, 0, 4, 3}, Bytes(3, 0));
	check(copy.state == State::incomplete && copy.bytes == 4, "CopyRect waits for its source");
	check(framed(1, {0, 0, 4, 3}, Wire{}.u16(16).u16(11).data()).state == State::complete, "CopyRect with its source");
	check(framed(1, {0, 0, 4, 3}, Wire{}.u16(17).u16(0).data()).state == State::refused, "CopyRect from beyond the screen");

	// the cursor: pixels, then a mask of whole bytes a row
	const Framing cursor = framed(-239, {2, 1, 10, 3}, {});
	check(cursor.state == State::incomplete && cursor.bytes == 10 * 3 * 4 + 2 * 3, "a cursor's size");
	check(framed(-239, {0, 0, 1025, 1}, {}).state == State::refused, "a cursor too large");
	const Framing nothing = framed(-239, {0, 0, 0, 0}, {});
	check(nothing.state == State::complete && nothing.bytes == 0, "a cursor of no size");

	check(framed(-223, {0, 0, 100, 80}, {}).state == State::complete, "DesktopSize has no body");
	check(framed(-224, {0, 0, 0, 0}, {}).state == State::complete, "LastRect has no body");

	for (std::int32_t unknown : {2, 5, 7, 21, -260}) {
		const Framing refused = framed(unknown, {0, 0, 4, 3}, body);
		check(refused.state == State::refused
				&& refused.reason == std::format("Screen Sharing sent a picture in encoding {}, which this session cannot read", unknown),
			std::format("encoding {} is named", unknown));
	}
	for (std::int32_t encoding : {0, 1, 6, 16}) {
		const Framing outside = framed(encoding, {18, 12, 4, 3}, body);
		check(outside.state == State::refused && contains(outside.reason, "outside its screen"),
			std::format("encoding {} outside the screen", encoding));
	}
}

void test_cursor() {
	// a 10 x 3 cursor with its hot spot at (2, 1); x is a pixel the mask shows
	const char *shape[] = {"x.x.x.x.xx", "xxxxxxxxxx", ".........."};
	const Bytes mask{0xAA, 0xC0, 0xFF, 0xC0, 0x00, 0x00};
	Wire body;
	for (int i = 0; i < 30; i++) {
		// the fourth byte is not part of the colour
		body.u8(static_cast<unsigned>(i + 1)).u8(static_cast<unsigned>(i * 3)).u8(static_cast<unsigned>(i * 8 + 5)).u8(0x7F);
	}
	body.bytes(mask);
	const auto cursor = decode_cursor({2, 1, 10, 3}, body.data());
	check(cursor.has_value(), cursor ? "" : cursor.error());
	if (!cursor) {
		return;
	}
	check(cursor->width == 10 && cursor->height == 3 && cursor->hot_x == 2 && cursor->hot_y == 1, "cursor geometry");
	check(cursor->argb.size() == 30, "cursor pixels");
	for (int y = 0; y < 3 && cursor->argb.size() == 30; y++) {
		for (int x = 0; x < 10; x++) {
			const int i = y * 10 + x;
			const std::uint32_t colour = static_cast<std::uint32_t>(i * 8 + 5) << 16 | static_cast<std::uint32_t>(i * 3) << 8
				| static_cast<std::uint32_t>(i + 1);
			const std::uint32_t want = shape[y][x] == 'x' ? 0xFF000000 | colour : 0;
			check(cursor->argb[static_cast<std::size_t>(i)] == want,
				std::format("cursor pixel ({}, {}) is {:08x}, expected {:08x}", x, y, cursor->argb[static_cast<std::size_t>(i)], want));
		}
	}

	const auto none = decode_cursor({0, 0, 0, 0}, {});
	check(none && none->width == 0 && none->height == 0 && none->argb.empty(), "a cursor of no size hides the pointer");
	const auto cut = decode_cursor({2, 1, 10, 3}, std::span{body.data()}.first(body.data().size() - 1));
	check(!cut && contains(cut.error(), "damaged"), "a cursor missing a mask byte");
	const auto large = decode_cursor({0, 0, 1025, 1}, {});
	check(!large && contains(large.error(), "mouse cursor larger"), "a cursor too large");
}

void test_resize() {
	Framebuffer screen = black(4, 3);
	for (std::size_t i = 0; i < screen.pixels.size(); i++) {
		screen.pixels[i] = static_cast<std::uint32_t>(i + 1);
	}
	check(resize(screen, 4, 3).has_value() && screen.pixels[11] == 12, "the same size changes nothing");

	check(resize(screen, 6, 5).has_value(), "growing");
	check(screen.width == 6 && screen.height == 5 && screen.pixels.size() == 30, "grown size");
	for (int y = 0; y < 5; y++) {
		for (int x = 0; x < 6; x++) {
			const std::uint32_t want = x < 4 && y < 3 ? static_cast<std::uint32_t>(y * 4 + x + 1) : 0;
			check(screen.pixels[static_cast<std::size_t>(y * 6 + x)] == want, std::format("grown pixel ({}, {})", x, y));
		}
	}
	check(resize(screen, 2, 2).has_value(), "shrinking");
	check(screen.pixels == std::vector<std::uint32_t>({1, 2, 7, 8}) || screen.pixels == std::vector<std::uint32_t>({1, 2, 5, 6}),
		"the top-left part is kept");
	check(screen.pixels == std::vector<std::uint32_t>({1, 2, 5, 6}), "the shrunk screen reads as rows of 2");

	check(!resize(screen, 0, 5) && !resize(screen, 5, 0) && !resize(screen, -1, 5), "a screen of no size is refused");
	// the cap counts pixels, not edges: shapes of a screen just past it
	const std::vector<std::pair<int, int>> too_large_sizes{{20000, 20000}, {8192, 4321}, {4321, 8192}, {16384, 4096}, {65535, 541}};
	for (const auto &[width, height] : too_large_sizes) {
		const auto huge = resize(screen, width, height);
		check(!huge && contains(huge.error(), "larger than this session can show"),
			std::format("a screen of {}x{} is refused", width, height));
		check(screen.width == 2 && screen.height == 2, std::format("{}x{} leaves the screen as it was", width, height));
	}
	check(resize(screen, 8192, 4320).has_value() && screen.pixels.size() == max_screen_pixels,
		"a screen of 8192x4320 is taken");
	check(resize(screen, 4320, 8192).has_value() && screen.pixels.size() == max_screen_pixels,
		"a screen of 4320x8192 is taken");
}

void test_latin1() {
	check(latin1::from_utf8("caf\xC3\xA9") == "caf\xE9", "UTF-8 to Latin-1");
	check(latin1::from_utf8("a\r\nb\rc\nd") == "a\nb\nc\nd", "line ends are a bare newline");
	check(latin1::from_utf8("x\xE2\x82\xAC") == "x?", "a character Latin-1 lacks is a question mark");
	check(latin1::from_utf8("x\xFFy\xC3") == "x?y?", "bytes that are not UTF-8 are question marks");
	check(latin1::from_utf8("x\xF0\x9F\x98\x80y") == "x?y", "a character outside the basic plane is one question mark");
	const Bytes latin{'c', 'a', 'f', 0xE9, 0xFF};
	check(latin1::to_utf8(latin) == "caf\xC3\xA9\xC3\xBF", "Latin-1 to UTF-8");

	const auto words = [](std::string_view text) {
		return latin1::server_words({reinterpret_cast<const std::uint8_t *>(text.data()), text.size()});
	};
	check(words("Marek\xE2\x80\x99s Mac") == "Marek\xE2\x80\x99s Mac", "a server's UTF-8 words stay as they are");
	check(words("caf\xE9") == "caf\xC3\xA9", "a server's other words read as Latin-1");
	check(words("a\nb\x01\x7F\xC2\x85z") == "a b   z", "control characters become spaces");
}

// --- the client

std::string hex_hash(std::span<const std::uint32_t> pixels) {
	return std::format("{:016x}", fnv(pixels));
}

// Everything the client says, one line each, and the pictures it made.
class Recorder final : public Events {
public:
	void ready(const Framebuffer &screen, std::string_view name) override {
		log.push_back(std::format("ready {}x{} {} {}", screen.width, screen.height, name, hex_hash(screen.pixels)));
		keep(screen);
	}
	void resized(const Framebuffer &screen) override {
		log.push_back(std::format("resized {}x{} {}", screen.width, screen.height, hex_hash(screen.pixels)));
		keep(screen);
	}
	void updated(const Framebuffer &screen, std::span<const Rect> damage) override {
		std::string rects;
		for (const Rect &rect : damage) {
			rects += std::format(" ({},{} {}x{})", rect.x, rect.y, rect.width, rect.height);
		}
		log.push_back(std::format("updated {}{}", hex_hash(screen.pixels), rects));
		damages.emplace_back(damage.begin(), damage.end());
		keep(screen);
	}
	void cursor(const Cursor &cursor) override {
		log.push_back(std::format("cursor {}x{} at {},{} {}", cursor.width, cursor.height, cursor.hot_x, cursor.hot_y,
			hex_hash(cursor.argb)));
		cursors.push_back(cursor);
	}
	void cut_text(std::string_view text) override {
		log.push_back(std::format("cut {}", text));
		cuts.emplace_back(text);
	}
	void bell() override {
		log.push_back("bell");
		bells++;
	}
	void failed(std::string reason) override {
		log.push_back(std::format("failed {}", reason));
		failures.push_back(std::move(reason));
	}

	std::vector<std::string> log;
	std::vector<Framebuffer> screens;
	std::vector<std::vector<Rect>> damages;
	std::vector<Cursor> cursors;
	std::vector<std::string> cuts;
	std::vector<std::string> failures;
	int bells = 0;
	Framebuffer last;

private:
	void keep(const Framebuffer &screen) {
		last = screen;
		screens.push_back(screen);
	}
};

// A client logging in as the fixed vector's user and password unless told
// others, with its fixed random, and everything it writes.
struct Session {
	explicit Session(const fixtures::Login &login_ = fixtures::login_1024,
			std::string user = std::string{fixtures::login_1024.user},
			std::optional<std::string> password = std::nullopt) :
		login(login_), fixed{login_},
		client(Credentials{std::move(user), password.value_or(std::string{login_.password})}, events, std::ref(fixed)) {}

	void feed(std::span<const std::uint8_t> bytes) {
		client.receive(bytes);
		take();
	}
	void feed(const Wire &wire) { feed(wire.data()); }

	void take() {
		const Bytes written = client.take_output();
		output.insert(output.end(), written.begin(), written.end());
	}

	const fixtures::Login &login;
	Fixed fixed;
	Recorder events;
	Client client;
	Bytes output;
};

// The messages the measured Mac sends, which are all there is to a login:
// "RFB 003.889", then the security types [30, 33, 36, 35].
Wire greeting(std::string_view version = "RFB 003.889\n") {
	return Wire{}.text(version).u8(4).u8(30).u8(33).u8(36).u8(35);
}

Wire login_group(const fixtures::Login &login) {
	return Wire{}.u16(login.generator).u16(static_cast<unsigned>(login.prime.size())).bytes(login.prime).bytes(login.server_key);
}

Wire security_ok() {
	return Wire{}.u32(0);
}

Wire server_init(int width, int height, std::string_view name, bool true_colour = true) {
	// the format is the server's own; the client asks for another and never reads this one
	return Wire{}.u16(width).u16(height).u8(32).u8(24).u8(0).u8(true_colour ? 1 : 0)
		.u16(255).u16(255).u16(255).u8(16).u8(8).u8(0).pad(3).u32(static_cast<std::uint32_t>(name.size())).text(name);
}

Wire cursor_rectangle() {
	// 4 x 2, hot spot (1, 1): the mask shows "xx.." and ".xxx"
	Wire rect = rect_header(1, 1, 4, 2, -239);
	for (int i = 0; i < 8; i++) {
		rect.u8(static_cast<unsigned>(0x10 + i)).u8(static_cast<unsigned>(0x20 + i)).u8(static_cast<unsigned>(0x30 + i)).u8(0);
	}
	return rect.u8(0xC0).u8(0x70);
}

Wire raw_rectangle_2x2() {
	Wire rect = rect_header(98, 78, 2, 2, 0);
	for (int i = 0; i < 4; i++) {
		rect.u8(static_cast<unsigned>(0x40 + i)).u8(static_cast<unsigned>(0x50 + i)).u8(static_cast<unsigned>(0x60 + i)).u8(0);
	}
	return rect;
}

// A server reaching a screen of 200 x 170, then a first update of two ZRLE
// rectangles and a cursor, a bell, cut text, a copy ended early by LastRect,
// a smaller screen and a raw rectangle in it.
Bytes mac_script() {
	Wire script = greeting();
	script.wire(login_group(fixtures::login_1024)).wire(security_ok());
	script.wire(server_init(fixtures::zrle_screen_width, fixtures::zrle_screen_height, "Mac mini"));
	script.wire(update_header(3)).wire(rectangle(fixtures::zrle[0])).wire(rectangle(fixtures::zrle[1])).wire(cursor_rectangle());
	script.u8(2);
	script.u8(3).pad(3).u32(4).text("caf\xE9");
	// five rectangles announced, one sent, then LastRect
	script.wire(update_header(5)).wire(rect_header(150, 100, 7, 5, 1).u16(0).u16(0)).wire(rect_header(0, 0, 0, 0, -224));
	script.wire(update_header(1)).wire(rect_header(0, 0, 100, 80, -223));
	script.wire(update_header(1)).wire(raw_rectangle_2x2());
	return script.data();
}

Wire update_request(bool incremental, int width, int height) {
	return Wire{}.u8(3).u8(incremental ? 1 : 0).u16(0).u16(0).u16(static_cast<unsigned>(width)).u16(static_cast<unsigned>(height));
}

// What the client writes for mac_script().
Bytes mac_output() {
	const fixtures::Login &login = fixtures::login_1024;
	Wire out;
	out.text("RFB 003.008\n").u8(30).bytes(login.expected).u8(1);
	out.u8(0).pad(3).u8(32).u8(24).u8(0).u8(1).u16(255).u16(255).u16(255).u8(16).u8(8).u8(0).pad(3);
	out.u8(2).pad(1).u16(7).s32(16).s32(6).s32(1).s32(0).s32(-239).s32(-223).s32(-224);
	out.wire(update_request(false, 200, 170));
	out.wire(update_request(true, 200, 170)); // the extra request sent ahead, pipelined_requests deep
	out.wire(update_request(true, 200, 170));
	out.wire(update_request(true, 200, 170));
	out.wire(update_request(false, 100, 80));
	out.wire(update_request(true, 100, 80));
	return out.data();
}

Framebuffer mac_final_screen() {
	Framebuffer screen = black(100, 80);
	paint(screen, fixtures::zrle[0]);
	paint(screen, fixtures::zrle[1]);
	for (int i = 0; i < 4; i++) {
		screen.pixels[static_cast<std::size_t>((78 + i / 2) * 100 + 98 + i % 2)] =
			static_cast<std::uint32_t>(0x60 + i) << 16 | static_cast<std::uint32_t>(0x50 + i) << 8 | static_cast<std::uint32_t>(0x40 + i);
	}
	return screen;
}

void check_mac_session(const Session &session, std::string_view how) {
	const Recorder &events = session.events;
	check(!session.client.failed() && events.failures.empty(), std::format("{}: no failure", how));
	check(session.output == mac_output(), std::format("{}: what the client wrote", how));
	check(events.log.size() == 8, std::format("{}: {} events", how, events.log.size()));
	if (events.log.size() != 8 || events.screens.size() != 5 || events.cursors.size() != 1) {
		return;
	}

	check(events.log[0].starts_with("ready 200x170 Mac mini "), std::format("{}: ready", how));
	check(std::ranges::all_of(events.screens[0].pixels, [](std::uint32_t pixel) { return pixel == 0; }),
		std::format("{}: the screen starts black", how));
	check(events.log[1].starts_with("cursor 4x2 at 1,1 "), std::format("{}: the cursor comes before its update ends", how));
	check(events.log[2].starts_with("updated ") && events.log[2].ends_with(" (0,0 7x5) (10,0 70x66)"),
		std::format("{}: the first update's damage", how));
	check(events.log[3] == "bell" && events.log[4] == "cut caf\xC3\xA9", std::format("{}: a bell and cut text", how));
	check(events.log[5].starts_with("updated ") && events.log[5].ends_with(" (150,100 7x5)"),
		std::format("{}: an update ended early by LastRect", how));
	check(events.log[6].starts_with("resized 100x80 "), std::format("{}: the screen's new size", how));
	check(events.log[7].starts_with("updated ") && events.log[7].ends_with(" (98,78 2x2)"),
		std::format("{}: an update in the new size", how));

	check_region(events.screens[1], fixtures::zrle[0], std::format("{}: first rectangle", how));
	check_region(events.screens[1], fixtures::zrle[1], std::format("{}: second rectangle", how));
	fixtures::Rectangle moved = fixtures::zrle[0];
	moved.x = 150;
	moved.y = 100;
	check_region(events.screens[2], moved, std::format("{}: the copied rectangle", how));
	check_region(events.screens[3], fixtures::zrle[0], std::format("{}: a resize keeps the top-left", how));
	check_region(events.screens[3], fixtures::zrle[1], std::format("{}: a resize keeps the top-left", how));
	check(events.screens[3].width == 100 && events.screens[3].height == 80, std::format("{}: resized screen", how));
	check(events.last.pixels == mac_final_screen().pixels, std::format("{}: the final screen", how));

	const Cursor &cursor = events.cursors[0];
	const std::uint32_t colours[] = {0x302010, 0x312111, 0x322212, 0x332313, 0x342414, 0x352515, 0x362616, 0x372717};
	const bool shown[] = {true, true, false, false, false, true, true, true};
	check(cursor.width == 4 && cursor.height == 2 && cursor.hot_x == 1 && cursor.hot_y == 1 && cursor.argb.size() == 8,
		std::format("{}: cursor geometry", how));
	for (std::size_t i = 0; i < 8 && cursor.argb.size() == 8; i++) {
		check(cursor.argb[i] == (shown[i] ? 0xFF000000 | colours[i] : 0), std::format("{}: cursor pixel {}", how, i));
	}
	check(events.bells == 1 && events.cuts.size() == 1, std::format("{}: one bell, one cut text", how));
}

void test_session() {
	const Bytes script = mac_script();

	Session whole;
	whole.feed(script);
	check_mac_session(whole, "one piece");

	Session bytes;
	for (std::uint8_t byte : script) {
		bytes.feed(std::span{&byte, 1});
	}
	check_mac_session(bytes, "one byte at a time");
	check(bytes.events.log == whole.events.log && bytes.output == whole.output, "bytes one by one say and write what one piece does");

	// a cut at any one place
	std::size_t differing = 0;
	for (std::size_t cut = 1; cut < script.size(); cut++) {
		Session two;
		two.feed(std::span{script}.first(cut));
		two.feed(std::span{script}.subspan(cut));
		if (two.events.log != whole.events.log || two.output != whole.output) {
			differing++;
			check(false, std::format("a cut at byte {} of {} changes the session", cut, script.size()));
		}
		if (differing > 3) {
			break;
		}
	}
	for (std::size_t piece : {2, 3, 7, 64, 1000}) {
		Session pieces;
		for (std::size_t at = 0; at < script.size(); at += piece) {
			pieces.feed(std::span{script}.subspan(at, std::min(piece, script.size() - at)));
		}
		check(pieces.events.log == whole.events.log && pieces.output == whole.output,
			std::format("pieces of {} bytes say and write what one piece does", piece));
	}

	// the input the page's windows send, once the screen is up
	Session input;
	input.feed(script);
	input.output.clear();
	input.client.pointer(300, -5, 0b101);
	input.client.key(0xFF0D, true);
	input.client.key(0xFF0D, false);
	input.client.pointer(10, 20, 0b1000);
	input.client.cut_text("h\xC3\xA9llo\r\nx\xE2\x82\xAC");
	input.take();
	Wire expected;
	expected.u8(5).u8(5).u16(99).u16(0);
	expected.u8(4).u8(1).pad(2).u32(0xFF0D);
	expected.u8(4).u8(0).pad(2).u32(0xFF0D);
	expected.u8(5).u8(8).u16(10).u16(20);
	expected.u8(6).pad(3).u32(8).text("h\xE9llo\nx?");
	check(input.output == expected.data(), "pointer, key and cut text on the wire");
}

void expect_failure(Session &session, std::string_view sentence, std::string_view what) {
	check(session.client.failed(), std::format("{}: failed", what));
	check(session.events.failures.size() == 1, std::format("{}: {} failures", what, session.events.failures.size()));
	if (!session.events.failures.empty()) {
		check(session.events.failures[0] == sentence,
			std::format("{}: said \"{}\", expected \"{}\"", what, session.events.failures[0], sentence));
	}
	check(session.client.take_output().empty(), std::format("{}: nothing is written after a failure", what));
	// nothing more is read, written or reported
	const std::size_t events = session.events.log.size();
	session.feed(Wire{}.u8(2).u8(2));
	session.client.pointer(1, 1, 1);
	session.client.key(65, true);
	session.client.cut_text("x");
	session.take();
	check(session.events.log.size() == events, std::format("{}: nothing is reported after it", what));
	check(session.client.take_output().empty(), std::format("{}: nothing is written after it", what));
}

void feed_ready(Session &session) {
	session.feed(greeting());
	session.feed(login_group(fixtures::login_1024));
	session.feed(security_ok());
	session.feed(server_init(200, 170, "Mac mini"));
}

// The longest key makes a group message of 4 + 2 * 512 bytes; the client answers it however it arrives.
void test_long_key_session() {
	const fixtures::Login &login = fixtures::login_4096;
	const Bytes expected = Wire{}.text("RFB 003.008\n").u8(30).bytes(login.expected).data();
	const Bytes group = login_group(login).data();
	for (const bool by_byte : {false, true}) {
		Session session{login};
		session.feed(greeting());
		if (by_byte) {
			for (const std::uint8_t byte : group) {
				session.feed(std::span{&byte, 1});
			}
		} else {
			session.feed(group);
		}
		const std::string how = by_byte ? "a byte at a time" : "in one piece";
		check(!session.client.failed(), std::format("a 4096-bit group {}: no failure", how));
		check(session.output == expected, std::format("a 4096-bit group {}: the login sent", how));
	}
}

void test_failures() {
	{
		Session session;
		session.feed(Wire{}.text("RFB 003.889\n").u8(3).u8(33).u8(36).u8(35));
		expect_failure(session, "Screen Sharing offers no login this session can use", "no type 30");
	}
	{
		Session session;
		session.feed(greeting());
		session.feed(login_group(fixtures::login_1024));
		session.feed(Wire{}.u32(1).u32(21).text("Authentication failed"));
		expect_failure(session,
			"The login was refused: a wrong password, or an account Screen Sharing does not let in", "a refused login");
	}
	{
		Session session;
		session.feed(Wire{}.text("RFB 003.889\n").u8(0).u32(32).text("Too many authentication failures"));
		expect_failure(session, "Screen Sharing refused the connection: Too many authentication failures",
			"no security types");
	}
	for (std::int32_t encoding : {2, 5, 7, 21, -260}) {
		Session session;
		feed_ready(session);
		check(!session.client.failed(), "ready before an unknown encoding");
		// the header alone is enough to refuse it
		session.feed(update_header(1).wire(rect_header(0, 0, 8, 8, encoding)));
		expect_failure(session,
			std::format("Screen Sharing sent a picture in encoding {}, which this session cannot read", encoding),
			std::format("encoding {}", encoding));
	}
	{
		Session session;
		session.feed(greeting());
		session.feed(login_group(fixtures::login_1024));
		session.feed(security_ok());
		session.feed(server_init(200, 170, "Mac mini", false));
		expect_failure(session, "Screen Sharing sends a colour-mapped picture, which this session cannot read",
			"a server pixel format that is not true colour");
	}
	{
		Session session;
		feed_ready(session);
		session.feed(Wire{}.u8(1).pad(1).u16(0).u16(2).u16(1).u16(2).u16(3).u16(4).u16(5).u16(6));
		expect_failure(session, "Screen Sharing sends a colour-mapped picture, which this session cannot read",
			"SetColourMapEntries");
	}
	for (std::string_view version : {"RFB 003.003\n", "RFB 003.007\n", "RFB 002.000\n"}) {
		Session session;
		session.feed(Wire{}.text(version));
		const std::string said = std::format("Screen Sharing speaks RFB {}.{}, older than the 3.8 this session needs",
			std::stoi(std::string{version.substr(4, 3)}), std::stoi(std::string{version.substr(8, 3)}));
		expect_failure(session, said, std::format("version {}", version.substr(4, 7)));
	}
	{
		Session session;
		session.feed(Wire{}.text("SSH-2.0-Open"));
		expect_failure(session, "The address does not answer as Screen Sharing does: it announced no RFB version",
			"not RFB");
	}
	for (std::string_view version : {"RFB 003.008\n", "RFB 004.000\n"}) {
		Session session;
		session.feed(Wire{}.text(version));
		check(!session.client.failed() && session.output == Wire{}.text("RFB 003.008\n").data(),
			std::format("version {} is answered 3.8", version.substr(4, 7)));
	}
	{
		Session session;
		feed_ready(session);
		session.feed(Wire{}.u8(9));
		expect_failure(session, "Screen Sharing sent a message of type 9, which this session cannot read", "an unknown message");
	}
	{
		Session session;
		feed_ready(session);
		session.feed(update_header(1).wire(rect_header(190, 160, 20, 20, 0)));
		expect_failure(session, "Screen Sharing sent a picture outside its screen", "a raw rectangle off the screen");
	}
	{
		Session session;
		feed_ready(session);
		const fixtures::Damaged &damaged = fixtures::zrle_damaged[1];
		session.feed(update_header(1).wire(rect_header(0, 0, damaged.width, damaged.height, 16)).bytes(damaged.body));
		expect_failure(session, "Screen Sharing sent a damaged picture", "a damaged ZRLE tile");
	}
	{
		Session session;
		feed_ready(session);
		session.feed(update_header(1).wire(rect_header(0, 0, 0, 80, -223)));
		expect_failure(session, "Screen Sharing reports a screen of no size", "DesktopSize of no size");
	}
	{
		Session session;
		session.feed(greeting());
		session.feed(login_group(fixtures::login_1024));
		session.feed(security_ok());
		session.feed(Wire{}.u16(200).u16(170).u8(32).u8(24).u8(0).u8(1).pad(12).u32(100000));
		expect_failure(session, "Screen Sharing sent a desktop name that is too long", "a long desktop name");
	}
	const std::string too_large = "Screen Sharing's screen is larger than this session can show";
	const std::vector<std::pair<int, int>> too_large_sizes{{20000, 20000}, {8192, 4321}, {16384, 4096}};
	for (const auto &[width, height] : too_large_sizes) {
		Session session;
		session.feed(greeting());
		session.feed(login_group(fixtures::login_1024));
		session.feed(security_ok());
		session.feed(server_init(width, height, "Mac mini"));
		expect_failure(session, too_large, std::format("a ServerInit of {}x{}", width, height));
	}
	for (const auto &[width, height] : too_large_sizes) {
		Session session;
		feed_ready(session);
		session.feed(update_header(1).wire(rect_header(0, 0, width, height, -223)));
		expect_failure(session, too_large, std::format("a DesktopSize of {}x{}", width, height));
		check(session.events.screens.size() == 1, std::format("a DesktopSize of {}x{} reports no new screen", width, height));
	}
	{
		Session session;
		session.feed(greeting());
		const Bytes key(600, 0x11);
		session.feed(Wire{}.u16(2).u16(600).bytes(key).bytes(key));
		expect_failure(session, "Screen Sharing's login uses a key size this session cannot use", "a key of 600 bytes");
	}
	// a user name or password of 64 bytes fails the login with the sentence, and no login is sent
	const std::string sentence =
		"The user name or password is too long: Screen Sharing takes at most 63 bytes of each";
	for (const std::string &user : {std::string(64, 'u'), std::string(200, 'u')}) {
		Session session{fixtures::login_1024, user};
		session.feed(greeting());
		session.feed(login_group(fixtures::login_1024));
		expect_failure(session, sentence, std::format("a user name of {} bytes", user.size()));
		check(session.output == Wire{}.text("RFB 003.008\n").u8(30).data(),
			std::format("a user name of {} bytes: only the version and the security type were sent", user.size()));
	}
	{
		Session session{fixtures::login_1024, std::string{fixtures::login_1024.user}, std::string(64, 'p')};
		session.feed(greeting());
		session.feed(login_group(fixtures::login_1024));
		expect_failure(session, sentence, "a password of 64 bytes");
		check(session.output == Wire{}.text("RFB 003.008\n").u8(30).data(),
			"a password of 64 bytes: only the version and the security type were sent");
	}
}

void test_input_when_not_ready() {
	Session session;
	session.client.pointer(1, 1, 1);
	session.client.key(65, true);
	session.client.cut_text("text");
	session.take();
	check(session.output.empty(), "no input is sent before the screen is up");

	session.feed(greeting());
	session.feed(login_group(fixtures::login_1024));
	session.output.clear();
	session.client.pointer(1, 1, 1);
	session.client.key(65, true);
	session.take();
	check(session.output.empty(), "no input is sent in the middle of the login");
}

// A cut text longer than the client takes is read past, and the session goes on.
void test_long_cut_text() {
	Session session;
	feed_ready(session);
	const std::size_t length = (std::size_t{1} << 20) + 1;
	session.feed(Wire{}.u8(3).pad(3).u32(static_cast<std::uint32_t>(length)));
	const Bytes text(1 << 16, 'x');
	for (std::size_t sent = 0; sent < length; sent += text.size()) {
		session.feed(std::span{text}.first(std::min(text.size(), length - sent)));
	}
	session.feed(Wire{}.u8(2));
	check(!session.client.failed() && session.events.cuts.empty() && session.events.bells == 1,
		"a cut text of more than a mebibyte is dropped and the session goes on");
}

// --- what a hostile server can make the client hold

class Silent final : public Events {
public:
	void ready(const Framebuffer &, std::string_view) override {}
	void resized(const Framebuffer &) override {}
	void updated(const Framebuffer &, std::span<const Rect>) override {}
	void cursor(const Cursor &) override {}
	void cut_text(std::string_view) override {}
	void bell() override {}
	void failed(std::string) override {}
};

// A client taken through the login and ServerInit, which allocates the screen;
// `extra` is what it takes from the heap from then on.
struct Counted {
	Counted(int width, int height) :
		fixed{fixtures::login_1024},
		client(Credentials{std::string{fixtures::login_1024.user}, std::string{fixtures::login_1024.password}},
			silent, std::ref(fixed)) {
		send(greeting().data());
		send(login_group(fixtures::login_1024).data());
		send(security_ok().data());
		const std::size_t before = heap::live;
		send(server_init(width, height, "Mac mini").data());
		screen_bytes = heap::live - before;
		begin();
	}

	// Starts counting from what is held now, which includes the bytes a test built to send.
	void begin() {
		baseline = heap::live;
		heap::peak = heap::live;
	}

	// Sends as a socket delivers, in pieces.
	void send(std::span<const std::uint8_t> bytes) {
		constexpr std::size_t piece = std::size_t{1} << 16;
		for (std::size_t at = 0; at < bytes.size() && !client.failed(); at += piece) {
			client.receive(bytes.subspan(at, std::min(piece, bytes.size() - at)));
		}
	}

	std::size_t extra() const { return heap::peak - baseline; }
	std::size_t kept() const { return heap::live > baseline ? heap::live - baseline : 0; }

	Silent silent;
	Fixed fixed;
	Client client;
	std::size_t screen_bytes = 0;
	std::size_t baseline = 0;
};

// A zlib stream of `data` in stored blocks, then empty stored blocks until it
// is as near `length` bytes as they reach: a rectangle's body that no rectangle ends.
Bytes stored_stream(std::span<const std::uint8_t> data, std::size_t length) {
	constexpr std::size_t block = 65535;
	Bytes out{0x78, 0x01};
	out.reserve(std::max(length, data.size() + data.size() / block * 5 + 16));
	for (std::size_t at = 0; at < data.size(); at += block) {
		const std::size_t size = std::min(block, data.size() - at);
		const auto low = static_cast<std::uint8_t>(size & 0xFF);
		const auto high = static_cast<std::uint8_t>(size >> 8);
		out.insert(out.end(), {0, low, high, static_cast<std::uint8_t>(~low), static_cast<std::uint8_t>(~high)});
		out.insert(out.end(), data.begin() + static_cast<std::ptrdiff_t>(at),
			data.begin() + static_cast<std::ptrdiff_t>(at + size));
	}
	while (out.size() + 5 <= length) {
		out.insert(out.end(), {0, 0, 0, 0xFF, 0xFF});
	}
	return out;
}

// A FramebufferUpdate of one rectangle: its header, then the body, behind its length for a compressed encoding.
Bytes one_rectangle(const Rect &rect, std::int32_t encoding, std::span<const std::uint8_t> body) {
	Wire head = update_header(1).wire(rect_header(rect.x, rect.y, rect.width, rect.height, encoding));
	if (encoding == 6 || encoding == 16) {
		head.u32(static_cast<std::uint32_t>(body.size()));
	}
	Bytes out = head.data();
	out.insert(out.end(), body.begin(), body.end());
	return out;
}

// ZRLE of a screen of black tiles, each sent raw.
Bytes black_zrle(int width, int height) {
	Bytes out;
	for (int y = 0; y < height; y += 64) {
		for (int x = 0; x < width; x += 64) {
			const int pixels = std::min(64, width - x) * std::min(64, height - y);
			out.push_back(0);
			out.insert(out.end(), static_cast<std::size_t>(pixels) * pixel_format::bytes_per_cpixel, 0);
		}
	}
	return out;
}

// Whatever a server sends, the client holds at most the 3.2 screens that decoders.h
// says: each case below sends the worst of one kind, and the heap is counted.
void test_memory_bound() {
	constexpr int width = 4096;
	constexpr int height = 2560;
	constexpr double most = 3.2;
	const std::size_t screen = static_cast<std::size_t>(width) * height * pixel_format::bytes_per_pixel;
	const Rect whole{0, 0, width, height};
	// the screen is past what the client keeps between messages, so a buffer of a rectangle shows
	check(screen > 2 * max_retained_bytes, "the test's screen is larger than what the client keeps");

	// `least` shows the case reached its worst: a bound nothing came near would prove nothing
	const auto bounded = [&](const Counted &run, double least, std::string_view what) {
		const double screens = static_cast<double>(run.screen_bytes + run.extra()) / static_cast<double>(screen);
		check(screens <= most, std::format("{}: held {:.3f} screens, more than {}", what, screens, most));
		check(screens >= least, std::format("{}: held only {:.3f} screens", what, screens));
		check(run.kept() <= 2 * max_retained_bytes, std::format("{}: {} bytes kept after it", what, run.kept()));
	};

	{
		Counted run{width, height};
		check(run.screen_bytes >= screen && run.screen_bytes <= screen + (1 << 16), "the screen is one screen");
	}
	{
		Counted run{8192, 4320};
		check(!run.client.failed() && run.screen_bytes == max_screen_pixels * pixel_format::bytes_per_pixel,
			"a screen at the largest size is taken");
	}
	{
		const Bytes update = one_rectangle(whole, 0, Bytes(screen));
		Counted run{width, height};
		run.send(update);
		check(!run.client.failed(), "the raw rectangle over the screen is taken");
		bounded(run, 1.99, "a raw rectangle over the screen");
	}
	{
		const Bytes update = one_rectangle(whole, 6, stored_stream(Bytes(screen), compressed_limit(screen)));
		Counted run{width, height};
		run.send(update);
		check(!run.client.failed(), "the zlib rectangle at its limits is taken");
		bounded(run, 3.1, "a zlib rectangle at its limits");
	}
	{
		const std::size_t limit = zrle_limit(whole);
		const Bytes update = one_rectangle(whole, 16, stored_stream(Bytes(limit), compressed_limit(limit)));
		Counted run{width, height};
		run.send(update);
		bounded(run, 3.1, "a ZRLE rectangle at its limits");
	}
	{
		const Bytes update = one_rectangle(whole, 16,
			stored_stream(black_zrle(width, height), compressed_limit(zrle_limit(whole))));
		Counted run{width, height};
		run.send(update);
		check(!run.client.failed(), "the ZRLE screen is taken");
		run.begin();
		run.send(update_header(1).wire(rect_header(0, 0, height, width, -223)).data());
		check(!run.client.failed(), "the new screen size is taken");
		bounded(run, 1.0, "a new screen size after a ZRLE screen");
		check(run.extra() >= screen && run.extra() <= screen + (1 << 16), "the new screen is one screen more");
	}
}

} // namespace

int main() {
	test_login_vectors();
	test_login_refusals();
	test_system_random();
	test_raw();
	test_copy_rect();
	test_zlib();
	test_zrle();
	test_frame();
	test_cursor();
	test_resize();
	test_latin1();
	test_session();
	test_long_key_session();
	test_failures();
	test_input_when_not_ready();
	test_long_cut_text();
	test_memory_bound();
	return unit::summary();
}
