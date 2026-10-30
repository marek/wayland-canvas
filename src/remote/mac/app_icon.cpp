#include "remote/mac/app_icon.h"

#include <algorithm>
#include <format>
#include <optional>

#include "core/json.h"

namespace remote::mac {

namespace {

constexpr std::size_t bytes_per_pixel = 4;
constexpr std::size_t base64_group = 4;
constexpr std::size_t bytes_per_group = 3;

// The value of a digit of the standard base64 alphabet; -1 for any other character.
int base64_digit(char c) {
	if (c >= 'A' && c <= 'Z') {
		return c - 'A';
	}
	if (c >= 'a' && c <= 'z') {
		return c - 'a' + 26;
	}
	if (c >= '0' && c <= '9') {
		return c - '0' + 52;
	}
	return c == '+' ? 62 : c == '/' ? 63 : -1;
}

// The bytes `text` is the base64 of, when it is exactly that for `bytes` bytes: the standard
// alphabet, the padding the length needs at the end and no other character, whitespace included.
std::optional<std::vector<std::uint8_t>> decode(std::string_view text, std::size_t bytes) {
	const std::size_t padding = (bytes_per_group - bytes % bytes_per_group) % bytes_per_group;
	if (text.size() != (bytes + bytes_per_group - 1) / bytes_per_group * base64_group) {
		return std::nullopt;
	}
	std::vector<std::uint8_t> raw;
	raw.reserve(bytes);
	for (std::size_t at = 0; at < text.size(); at += base64_group) {
		const bool last = at + base64_group == text.size();
		std::uint32_t group = 0;
		for (std::size_t i = 0; i < base64_group; i++) {
			const char c = text[at + i];
			const bool pad = last && i >= base64_group - padding;
			if ((c == '=') != pad) {
				return std::nullopt;
			}
			const int digit = pad ? 0 : base64_digit(c);
			if (digit < 0) {
				return std::nullopt;
			}
			group = group << 6 | static_cast<std::uint32_t>(digit);
		}
		for (std::size_t i = 0; i < bytes_per_group - (last ? padding : 0); i++) {
			raw.push_back(static_cast<std::uint8_t>(group >> (8 * (bytes_per_group - 1 - i))));
		}
	}
	return raw;
}

// size x size premultiplied RGBA bytes as ARGB words; null when `text` is not exactly their base64.
std::optional<std::vector<std::uint32_t>> read_pixels(std::string_view text, int size) {
	const std::size_t count = static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
	const std::optional<std::vector<std::uint8_t>> raw = decode(text, count * bytes_per_pixel);
	if (!raw.has_value()) {
		return std::nullopt;
	}
	std::vector<std::uint32_t> pixels(count);
	for (std::size_t i = 0; i < count; i++) {
		const std::uint8_t *rgba = raw->data() + i * bytes_per_pixel;
		const std::uint32_t alpha = rgba[3];
		pixels[i] = alpha << 24 | std::min<std::uint32_t>(rgba[0], alpha) << 16
			| std::min<std::uint32_t>(rgba[1], alpha) << 8 | std::min<std::uint32_t>(rgba[2], alpha);
	}
	return pixels;
}

std::unexpected<Refused> refuse(std::string reason) {
	return std::unexpected(Refused{std::move(reason)});
}

} // namespace

IconSet::IconSet(std::span<const int> sizes, std::vector<std::vector<std::uint32_t>> pixels)
		: pixels_(std::move(pixels)) {
	for (std::size_t i = 0; i < sizes.size() && i < pixels_.size(); i++) {
		icons_.push_back({.size = sizes[i], .scale = 1, .argb = pixels_[i]});
	}
}

std::expected<IconSet, Refused> parse_app_icon(std::string_view line, std::span<const int> sizes) {
	GErrorPtr why;
	const JsonParserPtr parser = parse_json(line, &why);
	if (parser == nullptr) {
		return refuse(std::format("the Mac's icon answer is not JSON ({})",
			why != nullptr ? why->message : "it is empty"));
	}
	JsonObject *answer = root_object(parser);
	if (answer == nullptr) {
		return refuse("the Mac's icon answer is not an object");
	}
	JsonNode *ok = json_object_get_member(answer, "ok");
	if (ok == nullptr || json_node_get_node_type(ok) != JSON_NODE_VALUE
			|| json_node_get_value_type(ok) != G_TYPE_BOOLEAN) {
		return refuse("the Mac's icon answer has no \"ok\" of true or false");
	}
	if (!json_node_get_boolean(ok)) {
		const char *reason = node_string(json_object_get_member(answer, "reason"));
		return refuse(reason != nullptr && *reason != '\0' ? reason : "the Mac gave no reason");
	}
	JsonArray *entries = node_array(json_object_get_member(answer, "icons"));
	if (entries == nullptr) {
		return refuse("the Mac's icon answer has no list of icons");
	}
	if (json_array_get_length(entries) != sizes.size()) {
		return refuse(std::format("the Mac's icon answer holds {} icons, and {} were asked for",
			json_array_get_length(entries), sizes.size()));
	}
	std::vector<std::vector<std::uint32_t>> pixels(sizes.size());
	for (guint i = 0; i < json_array_get_length(entries); i++) {
		JsonObject *entry = node_object(json_array_get_element(entries, i));
		JsonNode *size = entry != nullptr ? json_object_get_member(entry, "size") : nullptr;
		const char *rgba = entry != nullptr ? node_string(json_object_get_member(entry, "rgba")) : nullptr;
		if (size == nullptr || json_node_get_node_type(size) != JSON_NODE_VALUE
				|| json_node_get_value_type(size) != G_TYPE_INT64 || rgba == nullptr) {
			return refuse(std::format("icon {} of the Mac's answer has no whole \"size\" and \"rgba\" text", i + 1));
		}
		const std::int64_t pixel_size = json_node_get_int(size);
		const auto asked = std::ranges::find(sizes, pixel_size);
		if (asked == sizes.end()) {
			return refuse(std::format("the Mac's icon of {} pixels was not asked for", pixel_size));
		}
		std::vector<std::uint32_t> &slot = pixels[static_cast<std::size_t>(asked - sizes.begin())];
		if (!slot.empty()) {
			return refuse(std::format("the Mac's icon of {} pixels comes twice", pixel_size));
		}
		std::optional<std::vector<std::uint32_t>> read = read_pixels(rgba, *asked);
		if (!read.has_value()) {
			return refuse(std::format("the Mac's icon of {0} pixels is not the base64 of {0} x {0} RGBA pixels",
				pixel_size));
		}
		slot = std::move(*read);
	}
	return IconSet(sizes, std::move(pixels));
}

} // namespace remote::mac
