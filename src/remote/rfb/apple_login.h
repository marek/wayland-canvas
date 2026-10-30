#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace remote::rfb {

// Fills the span with random bytes.
using RandomSource = std::function<void(std::span<std::uint8_t>)>;

// The operating system's random bytes.
void system_random(std::span<std::uint8_t> bytes);

// Apple's login, security type 30 of Screen Sharing: a Diffie-Hellman exchange
// on the group the server sends, then the user name and the password under
// AES-128 keyed by the MD5 of the shared secret.
namespace apple_login {

// The block is the user name at offset 0 and the password at `field_bytes`,
// each a NUL-terminated text of at most `max_text_bytes` bytes, the rest
// filler.
constexpr std::size_t field_bytes = 64;
constexpr std::size_t max_text_bytes = field_bytes - 1;
constexpr std::size_t block_bytes = 2 * field_bytes;
// The largest group this session computes in; Screen Sharing's is 1024 bits.
constexpr std::size_t max_key_bytes = 512;

// The group and public key the server sends: the prime and the key are both
// as many bytes as the key length, big-endian.
struct Group {
	std::uint16_t generator = 0;
	std::span<const std::uint8_t> prime;
	std::span<const std::uint8_t> server_key;
};

// What the client sends: the block's ciphertext (`block_bytes`), then its
// public key (as many bytes as the prime's), or the sentence for why no
// login can be made. `random` is asked for the private key (as many bytes as
// the prime's) and then for `block_bytes` of filler, in that order, so a fixed
// source gives fixed bytes.
std::expected<std::vector<std::uint8_t>, std::string> reply(const Group &group,
	std::string_view user, std::string_view password, const RandomSource &random);

} // namespace apple_login
} // namespace remote::rfb
