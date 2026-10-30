#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "remote/rfb/client.h"

// What the client writes, each message appended to `out`.
namespace remote::rfb::message {

// The version the client answers with: RFB 3.8, whatever 3.x above it the
// server announced.
void protocol_version(std::vector<std::uint8_t> &out);

void security_type(std::vector<std::uint8_t> &out, std::uint8_t type);

// Shared with other viewers of the screen.
void client_init(std::vector<std::uint8_t> &out);

// The pixel format every decoder reads (`pixel_format` in decoders.h).
void set_pixel_format(std::vector<std::uint8_t> &out);

// `requested_encodings` in decoders.h.
void set_encodings(std::vector<std::uint8_t> &out);

void update_request(std::vector<std::uint8_t> &out, bool incremental, const Rect &area);

void key_event(std::vector<std::uint8_t> &out, std::uint32_t keysym, bool down);

// `x` and `y` are on the screen already.
void pointer_event(std::vector<std::uint8_t> &out, int x, int y, std::uint8_t buttons);

// `text` as UTF-8, sent as Latin-1.
void client_cut_text(std::vector<std::uint8_t> &out, std::string_view text);

} // namespace remote::rfb::message
