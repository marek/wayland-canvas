#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace remote::rfb {

// One zlib stream that lasts for the whole connection: each rectangle's data
// continues the stream where the last one stopped.
class Inflater {
public:
	Inflater();
	~Inflater();
	Inflater(const Inflater &) = delete;
	Inflater &operator=(const Inflater &) = delete;

	// Replaces `out` with everything `input` inflates to. The sentence when
	// the data is damaged or inflates to more than `limit` bytes.
	std::expected<void, std::string> inflate(std::span<const std::uint8_t> input, std::size_t limit,
		std::vector<std::uint8_t> &out);

private:
	struct Stream;
	std::unique_ptr<Stream> stream_;
};

} // namespace remote::rfb
