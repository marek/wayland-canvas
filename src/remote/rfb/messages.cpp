#include "remote/rfb/messages.h"

#include <algorithm>

#include "remote/rfb/decoders.h"
#include "remote/rfb/latin1.h"
#include "remote/rfb/wire.h"

namespace remote::rfb::message {

namespace {

constexpr std::string_view version_text = "RFB 003.008\n";

constexpr std::uint8_t set_pixel_format_type = 0;
constexpr std::uint8_t set_encodings_type = 2;
constexpr std::uint8_t update_request_type = 3;
constexpr std::uint8_t key_event_type = 4;
constexpr std::uint8_t pointer_event_type = 5;
constexpr std::uint8_t client_cut_text_type = 6;

constexpr std::uint8_t shared_desktop = 1;
constexpr std::uint8_t little_endian = 0;
constexpr std::uint8_t true_colour = 1;

} // namespace

void protocol_version(std::vector<std::uint8_t> &out) {
	out.insert(out.end(), version_text.begin(), version_text.end());
}

void security_type(std::vector<std::uint8_t> &out, std::uint8_t type) {
	wire::put_u8(out, type);
}

void client_init(std::vector<std::uint8_t> &out) {
	wire::put_u8(out, shared_desktop);
}

void set_pixel_format(std::vector<std::uint8_t> &out) {
	wire::put_u8(out, set_pixel_format_type);
	wire::put_padding(out, 3);
	wire::put_u8(out, pixel_format::bits_per_pixel);
	wire::put_u8(out, pixel_format::depth);
	wire::put_u8(out, little_endian);
	wire::put_u8(out, true_colour);
	wire::put_u16(out, pixel_format::channel_max);
	wire::put_u16(out, pixel_format::channel_max);
	wire::put_u16(out, pixel_format::channel_max);
	wire::put_u8(out, pixel_format::red_shift);
	wire::put_u8(out, pixel_format::green_shift);
	wire::put_u8(out, pixel_format::blue_shift);
	wire::put_padding(out, 3);
}

void set_encodings(std::vector<std::uint8_t> &out) {
	wire::put_u8(out, set_encodings_type);
	wire::put_padding(out, 1);
	wire::put_u16(out, static_cast<std::uint16_t>(requested_encodings.size()));
	for (Encoding encoding : requested_encodings) {
		wire::put_u32(out, static_cast<std::uint32_t>(encoding));
	}
}

void update_request(std::vector<std::uint8_t> &out, bool incremental, const Rect &area) {
	wire::put_u8(out, update_request_type);
	wire::put_u8(out, incremental ? 1 : 0);
	wire::put_u16(out, static_cast<std::uint16_t>(area.x));
	wire::put_u16(out, static_cast<std::uint16_t>(area.y));
	wire::put_u16(out, static_cast<std::uint16_t>(area.width));
	wire::put_u16(out, static_cast<std::uint16_t>(area.height));
}

void key_event(std::vector<std::uint8_t> &out, std::uint32_t keysym, bool down) {
	wire::put_u8(out, key_event_type);
	wire::put_u8(out, down ? 1 : 0);
	wire::put_padding(out, 2);
	wire::put_u32(out, keysym);
}

void pointer_event(std::vector<std::uint8_t> &out, int x, int y, std::uint8_t buttons) {
	wire::put_u8(out, pointer_event_type);
	wire::put_u8(out, buttons);
	wire::put_u16(out, static_cast<std::uint16_t>(x));
	wire::put_u16(out, static_cast<std::uint16_t>(y));
}

void client_cut_text(std::vector<std::uint8_t> &out, std::string_view text) {
	const std::string latin1 = latin1::from_utf8(text);
	wire::put_u8(out, client_cut_text_type);
	wire::put_padding(out, 3);
	wire::put_u32(out, static_cast<std::uint32_t>(latin1.size()));
	out.insert(out.end(), latin1.begin(), latin1.end());
}

} // namespace remote::rfb::message
