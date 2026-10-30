#include "remote/rfb/apple_login.h"

#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>

#include "core/handle.h"

namespace remote::rfb {

void system_random(std::span<std::uint8_t> bytes) {
	if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
		std::abort();
	}
}

namespace apple_login {

namespace {

constexpr std::size_t aes_key_bytes = 16;

using BigNum = Handle<BIGNUM, BN_clear_free>;
using BigNumContext = Handle<BN_CTX, BN_CTX_free>;
using CipherContext = Handle<EVP_CIPHER_CTX, EVP_CIPHER_CTX_free>;

constexpr std::string_view key_size_unusable = "Screen Sharing's login uses a key size this session cannot use";
constexpr std::string_view credentials_too_long_format =
	"The user name or password is too long: Screen Sharing takes at most {} bytes of each";
constexpr std::string_view openssl_failed = "The login could not be made: OpenSSL failed";

// The group's work: our public key and the shared secret, each `size` bytes
// big-endian. False when OpenSSL fails.
bool exchange(const Group &group, std::span<const std::uint8_t> private_key,
		std::span<std::uint8_t> public_key, std::span<std::uint8_t> secret) {
	BigNumContext context{BN_CTX_new()};
	BigNum prime{BN_bin2bn(group.prime.data(), static_cast<int>(group.prime.size()), nullptr)};
	BigNum server_key{BN_bin2bn(group.server_key.data(), static_cast<int>(group.server_key.size()), nullptr)};
	BigNum exponent{BN_bin2bn(private_key.data(), static_cast<int>(private_key.size()), nullptr)};
	BigNum generator{BN_new()};
	BigNum mine{BN_new()};
	BigNum shared{BN_new()};
	if (!context || !prime || !server_key || !exponent || !generator || !mine || !shared) {
		return false;
	}
	// the exponent is the private key: modular exponentiation must not branch on it
	BN_set_flags(exponent.get(), BN_FLG_CONSTTIME);
	return BN_set_word(generator.get(), group.generator) == 1
		&& BN_mod_exp(mine.get(), generator.get(), exponent.get(), prime.get(), context.get()) == 1
		&& BN_mod_exp(shared.get(), server_key.get(), exponent.get(), prime.get(), context.get()) == 1
		&& BN_bn2binpad(mine.get(), public_key.data(), static_cast<int>(public_key.size())) > 0
		&& BN_bn2binpad(shared.get(), secret.data(), static_cast<int>(secret.size())) > 0;
}

// The MD5 of `secret`, which is the AES key.
bool aes_key(std::span<const std::uint8_t> secret, std::array<std::uint8_t, aes_key_bytes> &key) {
	unsigned int length = 0;
	return EVP_Digest(secret.data(), secret.size(), key.data(), &length, EVP_md5(), nullptr) == 1
		&& length == aes_key_bytes;
}

// AES-128 in ECB mode with no padding, over whole blocks.
bool encrypt(const std::array<std::uint8_t, aes_key_bytes> &key,
		std::span<const std::uint8_t> plain, std::span<std::uint8_t> cipher) {
	CipherContext context{EVP_CIPHER_CTX_new()};
	if (!context) {
		return false;
	}
	int written = 0;
	int finished = 0;
	return EVP_EncryptInit_ex(context.get(), EVP_aes_128_ecb(), nullptr, key.data(), nullptr) == 1
		&& EVP_CIPHER_CTX_set_padding(context.get(), 0) == 1
		&& EVP_EncryptUpdate(context.get(), cipher.data(), &written, plain.data(),
			static_cast<int>(plain.size())) == 1
		&& EVP_EncryptFinal_ex(context.get(), cipher.data() + written, &finished) == 1
		&& static_cast<std::size_t>(written + finished) == plain.size();
}

// The block: filler everywhere, then each field's text and its NUL over the
// start of its field.
void fill_block(std::span<std::uint8_t> block, std::string_view user, std::string_view password) {
	std::ranges::copy(user, block.begin());
	block[user.size()] = 0;
	std::ranges::copy(password, block.begin() + field_bytes);
	block[field_bytes + password.size()] = 0;
}

} // namespace

std::expected<std::vector<std::uint8_t>, std::string> reply(const Group &group,
		std::string_view user, std::string_view password, const RandomSource &random) {
	const std::size_t size = group.prime.size();
	if (size == 0 || size > max_key_bytes || group.server_key.size() != size) {
		return std::unexpected{std::string{key_size_unusable}};
	}
	if (user.size() > max_text_bytes || password.size() > max_text_bytes) {
		return std::unexpected{std::format(credentials_too_long_format, max_text_bytes)};
	}

	std::vector<std::uint8_t> private_key(size);
	random(private_key);
	std::vector<std::uint8_t> out(block_bytes + size);
	std::span<std::uint8_t> public_key = std::span{out}.subspan(block_bytes);
	std::vector<std::uint8_t> secret(size);
	bool exchanged = exchange(group, private_key, public_key, secret);
	OPENSSL_cleanse(private_key.data(), private_key.size());

	std::array<std::uint8_t, aes_key_bytes> key{};
	bool keyed = exchanged && aes_key(secret, key);
	OPENSSL_cleanse(secret.data(), secret.size());
	if (!keyed) {
		return std::unexpected{std::string{openssl_failed}};
	}

	std::array<std::uint8_t, block_bytes> block{};
	random(block);
	fill_block(block, user, password);
	bool encrypted = encrypt(key, block, std::span{out}.first(block_bytes));
	OPENSSL_cleanse(block.data(), block.size());
	OPENSSL_cleanse(key.data(), key.size());
	if (!encrypted) {
		return std::unexpected{std::string{openssl_failed}};
	}
	return out;
}

} // namespace apple_login
} // namespace remote::rfb
