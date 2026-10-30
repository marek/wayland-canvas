#include "remote/rfb/latin1.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace remote::rfb::latin1 {

namespace {

constexpr char32_t last_latin1 = 0xFF;
constexpr char32_t last_code_point = 0x10FFFF;
constexpr char32_t first_surrogate = 0xD800;
constexpr char32_t last_surrogate = 0xDFFF;
constexpr char32_t first_c1_control = 0x7F;
constexpr char32_t last_c1_control = 0x9F;

// The UTF-8 character at `at`, which moves past it; none for a byte that does
// not start one, and then only that byte is passed.
std::optional<char32_t> decode(std::span<const std::uint8_t> bytes, std::size_t &at) {
	const std::uint8_t lead = bytes[at++];
	if (lead < 0x80) {
		return lead;
	}
	std::size_t extra = 0;
	char32_t code = 0;
	char32_t lowest = 0;
	if (lead >= 0xC2 && lead <= 0xDF) {
		extra = 1;
		code = lead & 0x1F;
		lowest = 0x80;
	} else if (lead >= 0xE0 && lead <= 0xEF) {
		extra = 2;
		code = lead & 0x0F;
		lowest = 0x800;
	} else if (lead >= 0xF0 && lead <= 0xF4) {
		extra = 3;
		code = lead & 0x07;
		lowest = 0x10000;
	} else {
		return std::nullopt;
	}
	if (bytes.size() - at < extra) {
		return std::nullopt;
	}
	for (std::size_t i = 0; i < extra; i++) {
		const std::uint8_t next = bytes[at + i];
		if ((next & 0xC0) != 0x80) {
			return std::nullopt;
		}
		code = code << 6 | (next & 0x3F);
	}
	if (code < lowest || code > last_code_point
			|| (code >= first_surrogate && code <= last_surrogate)) {
		return std::nullopt;
	}
	at += extra;
	return code;
}

void append(std::string &out, char32_t code) {
	if (code < 0x80) {
		out.push_back(static_cast<char>(code));
	} else if (code < 0x800) {
		out.push_back(static_cast<char>(0xC0 | code >> 6));
		out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
	} else if (code < 0x10000) {
		out.push_back(static_cast<char>(0xE0 | code >> 12));
		out.push_back(static_cast<char>(0x80 | (code >> 6 & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
	} else {
		out.push_back(static_cast<char>(0xF0 | code >> 18));
		out.push_back(static_cast<char>(0x80 | (code >> 12 & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (code >> 6 & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
	}
}

} // namespace

std::string from_utf8(std::string_view text) {
	const std::span<const std::uint8_t> bytes{reinterpret_cast<const std::uint8_t *>(text.data()), text.size()};
	std::string out;
	out.reserve(text.size());
	std::size_t at = 0;
	while (at < bytes.size()) {
		std::optional<char32_t> code = decode(bytes, at);
		if (code == U'\r') {
			if (at < bytes.size() && bytes[at] == '\n') {
				at++;
			}
			code = U'\n';
		}
		out.push_back(code.has_value() && *code <= last_latin1 ? static_cast<char>(*code) : '?');
	}
	return out;
}

std::string to_utf8(std::span<const std::uint8_t> bytes) {
	std::string out;
	out.reserve(bytes.size());
	for (std::uint8_t byte : bytes) {
		append(out, byte);
	}
	return out;
}

std::string server_words(std::span<const std::uint8_t> bytes) {
	std::vector<char32_t> codes;
	codes.reserve(bytes.size());
	std::size_t at = 0;
	bool utf8 = true;
	while (utf8 && at < bytes.size()) {
		std::optional<char32_t> code = decode(bytes, at);
		utf8 = code.has_value();
		if (utf8) {
			codes.push_back(*code);
		}
	}
	if (!utf8) {
		codes.assign(bytes.begin(), bytes.end());
	}
	std::string out;
	out.reserve(bytes.size());
	for (char32_t code : codes) {
		const bool control = code < U' ' || (code >= first_c1_control && code <= last_c1_control);
		append(out, control ? U' ' : code);
	}
	return out;
}

} // namespace remote::rfb::latin1
