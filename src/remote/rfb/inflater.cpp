#include "remote/rfb/inflater.h"

#include <zlib.h>

#include <algorithm>
#include <cstdlib>

namespace remote::rfb {

namespace {

constexpr std::size_t first_chunk_bytes = std::size_t{1} << 16;

constexpr std::string_view damaged = "Screen Sharing sent a picture this session cannot decompress";
constexpr std::string_view too_long = "Screen Sharing sent a compressed picture larger than its rectangle";

} // namespace

struct Inflater::Stream {
	z_stream z{};
};

Inflater::Inflater() : stream_(std::make_unique<Stream>()) {
	if (inflateInit(&stream_->z) != Z_OK) {
		std::abort();
	}
}

Inflater::~Inflater() {
	inflateEnd(&stream_->z);
}

std::expected<void, std::string> Inflater::inflate(std::span<const std::uint8_t> input,
		std::size_t limit, std::vector<std::uint8_t> &out) {
	z_stream &z = stream_->z;
	out.clear();
	// allocated once at the most it may take: growing it by copying holds the old
	// buffer and the new together, and the room is only written as it is used
	if (out.capacity() <= limit) {
		std::vector<std::uint8_t>{}.swap(out);
		out.reserve(limit + 1);
	}
	// zlib reads the input and never writes it; its field is not const
	z.next_in = const_cast<Bytef *>(input.data());
	z.avail_in = static_cast<uInt>(input.size());
	for (;;) {
		const std::size_t used = out.size();
		// one byte over the limit shows there is more than the limit
		const std::size_t room = std::min(std::max(first_chunk_bytes, used), limit + 1 - used);
		out.resize(used + room);
		z.next_out = out.data() + used;
		z.avail_out = static_cast<uInt>(room);
		const int result = ::inflate(&z, Z_SYNC_FLUSH);
		out.resize(used + room - z.avail_out);
		if (out.size() > limit) {
			return std::unexpected{std::string{too_long}};
		}
		if (result == Z_STREAM_END) {
			inflateReset(&z);
		} else if (result == Z_BUF_ERROR) {
			// no progress: no input left, or no room for output; with both there is a fault
			if (z.avail_in != 0 && z.avail_out != 0) {
				return std::unexpected{std::string{damaged}};
			}
		} else if (result != Z_OK) {
			return std::unexpected{std::string{damaged}};
		}
		if (z.avail_out != 0 && z.avail_in == 0) {
			return {};
		}
	}
}

} // namespace remote::rfb
