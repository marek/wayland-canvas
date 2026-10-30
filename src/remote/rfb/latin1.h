#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// RFB's text is ISO 8859-1 (cut text), or whatever a server's own words are
// (a reason, a desktop name); the rest of the program's is UTF-8.
namespace remote::rfb::latin1 {

// The Latin-1 bytes of UTF-8 `text`: a character Latin-1 lacks, and a byte
// that is not UTF-8, become '?'; a line end (CR LF, or CR alone) becomes LF.
std::string from_utf8(std::string_view text);

// UTF-8 for Latin-1 `bytes`.
std::string to_utf8(std::span<const std::uint8_t> bytes);

// A server's own words as UTF-8: as they are when they are UTF-8, else read
// as Latin-1; control characters become spaces.
std::string server_words(std::span<const std::uint8_t> bytes);

} // namespace remote::rfb::latin1
