#include "remote/sentences.h"

#include <cctype>
#include <format>

#include "core/text.h"
#include "remote/check_text.h"
#include "remote/mac/scripts.h"

namespace remote {

namespace {

std::string_view trimmed(std::string_view text) {
	while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
		text.remove_suffix(1);
	}
	while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
		text.remove_prefix(1);
	}
	return text;
}

} // namespace

std::string bounded_line(std::string_view text, std::size_t max_bytes) {
	const std::string plain = text::strip_controls(text::replace_invalid_utf8(text));
	return std::string(text::truncate_utf8(plain, max_bytes));
}

std::string last_line(std::string_view text) {
	text = trimmed(text);
	text = text.substr(text.rfind('\n') == std::string_view::npos ? 0 : text.rfind('\n') + 1);
	text = trimmed(text);
	if (text.ends_with('.')) {
		text.remove_suffix(1);
	}
	return std::string(text);
}

std::string words_after_colon(std::string_view line) {
	line = trimmed(line);
	const std::size_t colon = line.rfind(": ");
	std::string words(colon != std::string_view::npos ? line.substr(colon + 2) : line);
	if (words.ends_with('.')) {
		words.pop_back();
	}
	// "Connection refused" goes on after a colon as "connection refused", "ECONNREFUSED" as it is
	if (words.size() > 1 && std::isupper(static_cast<unsigned char>(words[0]))
			&& std::islower(static_cast<unsigned char>(words[1]))) {
		words[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(words[0])));
	}
	return words;
}

std::string capitalized(std::string_view text) {
	std::string sentence(text);
	if (!sentence.empty()) {
		sentence[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(sentence[0])));
	}
	return sentence;
}

std::string unreachable_sentence(std::string_view address, std::string_view what) {
	return std::format("{} cannot be reached: {}", address, what);
}

std::string dropped_sentence(std::string_view address, std::string_view detail) {
	const std::string words = bounded_line(last_line(detail), max_reason_bytes);
	if (words.empty()) {
		return std::format("The connection to {} dropped", address);
	}
	return std::format("The connection to {} dropped: {}", address, words);
}

std::string close_refused_sentence(std::string_view window, std::string_view reason) {
	std::string sentence = std::format("The Mac did not close {}: {}", window,
		bounded_line(reason, max_reason_bytes));
	if (reason == mac::accessibility_refusal) {
		sentence += ". " + accessibility_steps();
	}
	return sentence;
}

} // namespace remote
