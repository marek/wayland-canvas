#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// RFB's integers: big-endian on the wire, except a pixel's own bytes, which
// follow the pixel format the client asked for (little-endian here).
namespace remote::rfb::wire {

// Reads at `at`; the caller has checked that the bytes are there.
constexpr std::uint16_t u16(std::span<const std::uint8_t> bytes, std::size_t at) {
	return static_cast<std::uint16_t>(bytes[at] << 8 | bytes[at + 1]);
}

constexpr std::uint32_t u32(std::span<const std::uint8_t> bytes, std::size_t at) {
	return static_cast<std::uint32_t>(bytes[at]) << 24 | static_cast<std::uint32_t>(bytes[at + 1]) << 16
		| static_cast<std::uint32_t>(bytes[at + 2]) << 8 | bytes[at + 3];
}

constexpr std::int32_t s32(std::span<const std::uint8_t> bytes, std::size_t at) {
	return static_cast<std::int32_t>(u32(bytes, at));
}

// A pixel's 4 bytes in the client's pixel format, low byte first.
constexpr std::uint32_t u32le(std::span<const std::uint8_t> bytes, std::size_t at) {
	return static_cast<std::uint32_t>(bytes[at]) | static_cast<std::uint32_t>(bytes[at + 1]) << 8
		| static_cast<std::uint32_t>(bytes[at + 2]) << 16 | static_cast<std::uint32_t>(bytes[at + 3]) << 24;
}

inline void put_u8(std::vector<std::uint8_t> &out, std::uint8_t value) {
	out.push_back(value);
}

inline void put_u16(std::vector<std::uint8_t> &out, std::uint16_t value) {
	out.push_back(static_cast<std::uint8_t>(value >> 8));
	out.push_back(static_cast<std::uint8_t>(value));
}

inline void put_u32(std::vector<std::uint8_t> &out, std::uint32_t value) {
	put_u16(out, static_cast<std::uint16_t>(value >> 16));
	put_u16(out, static_cast<std::uint16_t>(value));
}

inline void put_padding(std::vector<std::uint8_t> &out, std::size_t count) {
	out.insert(out.end(), count, 0);
}

inline void put_bytes(std::vector<std::uint8_t> &out, std::span<const std::uint8_t> bytes) {
	out.insert(out.end(), bytes.begin(), bytes.end());
}

} // namespace remote::rfb::wire
