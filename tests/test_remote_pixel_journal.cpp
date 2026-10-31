// Unit tests for src/remote/pixel_journal.cpp: what the updates of the last moments wrote over in
// one picture is put back, as far as it was kept, and only where it is asked for. Time is an instant
// the test moves. Run via `meson test` (test 'remote-pixel-journal').

#include <chrono>
#include <cstdint>
#include <vector>

#include "check.h"
#include "remote/pixel_journal.h"

namespace {

using unit::check;
using namespace remote;

constexpr int width = 150;
constexpr int height = 100;
constexpr std::uint32_t old_pixel = 0x111111;
constexpr std::uint32_t new_pixel = 0x222222;
constexpr std::uint32_t newest_pixel = 0x333333;

const Instant start = Instant{} + std::chrono::hours(1);

std::vector<std::uint32_t> picture(std::uint32_t colour) {
	return std::vector<std::uint32_t>(static_cast<std::size_t>(width) * height, colour);
}

std::uint32_t at(const std::vector<std::uint32_t> &pixels, int x, int y) {
	return pixels[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)];
}

// Writes `colour` over `area` the way the cut does: keeps what is there first.
void write(PixelJournal &journal, std::vector<std::uint32_t> &pixels, const PixelArea &area, std::uint32_t colour,
	Instant now) {
	journal.keep(pixels, width, height, std::vector<PixelArea>{area}, now);
	for (int y = area.y; y < area.y + area.height; y++) {
		for (int x = area.x; x < area.x + area.width; x++) {
			pixels[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)] = colour;
		}
	}
}

void what_was_written_over_is_put_back_where_asked() {
	PixelJournal journal;
	std::vector<std::uint32_t> pixels = picture(old_pixel);
	write(journal, pixels, {10, 10, 100, 60}, new_pixel, start);

	const std::vector<PixelArea> asked{{20, 20, 30, 10}};
	const std::vector<PixelArea> put_back = journal.restore(pixels, width, height, asked, start + std::chrono::milliseconds(300));
	check(!put_back.empty(), "something was put back");
	check(at(pixels, 25, 25) == old_pixel && at(pixels, 49, 29) == old_pixel, "the asked area has what it had");
	check(at(pixels, 19, 25) == new_pixel && at(pixels, 50, 25) == new_pixel && at(pixels, 25, 30) == new_pixel,
		"to the pixel at its edges");
	check(at(pixels, 100, 60) == new_pixel, "and nothing else is touched");
}

void a_tile_keeps_what_it_held_before_its_first_write() {
	PixelJournal journal;
	std::vector<std::uint32_t> pixels = picture(old_pixel);
	write(journal, pixels, {0, 0, 20, 20}, new_pixel, start);
	write(journal, pixels, {0, 0, 20, 20}, newest_pixel, start + std::chrono::milliseconds(200));

	journal.restore(pixels, width, height, std::vector<PixelArea>{{0, 0, 20, 20}}, start + std::chrono::milliseconds(300));
	check(at(pixels, 5, 5) == old_pixel, "the second write does not replace what the first covered");
}

void nothing_written_puts_nothing_back() {
	PixelJournal journal;
	std::vector<std::uint32_t> pixels = picture(old_pixel);
	const std::vector<PixelArea> put_back = journal.restore(pixels, width, height, std::vector<PixelArea>{{0, 0, 50, 50}}, start);
	check(put_back.empty(), "an empty journal puts back nothing");
	check(at(pixels, 5, 5) == old_pixel, "and leaves the picture as it is");
}

void what_was_written_a_lag_ago_is_still_there_for_a_second_lag() {
	PixelJournal journal;
	std::vector<std::uint32_t> pixels = picture(old_pixel);
	write(journal, pixels, {0, 0, 20, 20}, new_pixel, start);
	// a write a lag later begins another span, and the first is kept
	write(journal, pixels, {100, 70, 20, 20}, new_pixel, start + list_lag);

	const Instant soon = start + list_lag + std::chrono::milliseconds(300);
	check(!journal.restore(pixels, width, height, std::vector<PixelArea>{{0, 0, 20, 20}}, soon).empty(),
		"the first span's tile is there");
	check(at(pixels, 5, 5) == old_pixel, "with what it held");
	check(!journal.restore(pixels, width, height, std::vector<PixelArea>{{100, 70, 20, 20}}, soon).empty(),
		"and the second's");
}

void what_was_written_more_than_two_lags_ago_is_gone() {
	PixelJournal journal;
	std::vector<std::uint32_t> pixels = picture(old_pixel);
	write(journal, pixels, {0, 0, 20, 20}, new_pixel, start);

	const std::vector<PixelArea> put_back = journal.restore(pixels, width, height, std::vector<PixelArea>{{0, 0, 20, 20}},
		start + 2 * list_lag);
	check(put_back.empty(), "two lags on, it is forgotten");
	check(at(pixels, 5, 5) == new_pixel, "and the picture is as it is");
}

void a_picture_that_does_not_fit_is_left_alone() {
	PixelJournal journal;
	std::vector<std::uint32_t> pixels = picture(old_pixel);
	journal.keep(pixels, width + 10, height, std::vector<PixelArea>{{0, 0, 20, 20}}, start);
	check(journal.restore(pixels, width + 10, height, std::vector<PixelArea>{{0, 0, 20, 20}}, start).empty(),
		"a picture shorter than its size keeps and restores nothing");
}

} // namespace

int main() {
	what_was_written_over_is_put_back_where_asked();
	a_tile_keeps_what_it_held_before_its_first_write();
	nothing_written_puts_nothing_back();
	what_was_written_a_lag_ago_is_still_there_for_a_second_lag();
	what_was_written_more_than_two_lags_ago_is_gone();
	a_picture_that_does_not_fit_is_left_alone();
	return unit::summary();
}
