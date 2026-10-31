// Unit tests for src/core/fs.cpp and src/core/text.cpp: the file and text helpers the
// compositor and the agent usage collector share. Files live under $CANVAS_TMP/unit/fs-text.
// Run via `meson test` (test 'fs-text').

#include <sys/stat.h>

#include <glib.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "core/fs.h"
#include "core/json.h"
#include "core/text.h"

namespace {

using unit::check;

std::string root;

void put(const std::string &path, std::string_view contents) {
	std::FILE *file = std::fopen(path.c_str(), "wb");
	check(file != nullptr, std::format("cannot write {}", path));
	if (file != nullptr) {
		std::fwrite(contents.data(), 1, contents.size(), file);
		std::fclose(file);
	}
}

bool is_dir(const std::string &path) {
	struct stat info{};
	return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

// How many entries of `dir` have a name starting with `prefix`.
int named(const std::string &dir, std::string_view prefix) {
	int count = 0;
	for (const auto &entry : std::filesystem::directory_iterator(dir)) {
		count += entry.path().filename().string().starts_with(prefix) ? 1 : 0;
	}
	return count;
}

// What the JSON parser reads back from `quoted`, spliced into an array.
std::optional<std::string> unquoted(const std::string &quoted) {
	JsonParserPtr parser = parse_json("[" + quoted + "]");
	if (parser == nullptr) {
		return std::nullopt;
	}
	JsonNode *array = json_parser_get_root(parser.get());
	return json_array_get_string_element(json_node_get_array(array), 0);
}

void test_mkdir_p() {
	const std::string deep = root + "/mk/a/b/c";
	check(fs::mkdir_p(deep), "a missing chain is made");
	check(is_dir(deep), "the leaf exists");
	check(fs::mkdir_p(deep), "an existing directory is fine");
	check(fs::mkdir_p(deep + "/"), "a trailing slash is fine");

	put(root + "/mk/file", "x");
	check(!fs::mkdir_p(root + "/mk/file"), "a file in the way is a failure");
	check(!fs::mkdir_p(root + "/mk/file/below"), "a path below a file is a failure");
}

void test_read_text_file() {
	put(root + "/read.txt", "one\ntwo\n");
	check(fs::read_text_file(root + "/read.txt") == "one\ntwo\n", "the whole file");
	check(!fs::read_text_file(root + "/missing").has_value(), "a missing file is nullopt");
	check(fs::read_text_file(root + "/read.txt", 8).has_value(),
		"a file of exactly max_bytes reads");
	check(!fs::read_text_file(root + "/read.txt", 7).has_value(),
		"a file over max_bytes is nullopt");
	put(root + "/empty.txt", "");
	check(fs::read_text_file(root + "/empty.txt") == "", "an empty file is empty text");
	check(!fs::read_text_file(root).has_value(), "a directory is nullopt");
	std::string with_nul = "a";
	with_nul.push_back('\0');
	with_nul += "b";
	put(root + "/nul.txt", with_nul);
	check(fs::read_text_file(root + "/nul.txt") == with_nul, "bytes after a NUL are kept");
}

void test_read_json_file() {
	put(root + "/ok.json", R"({"a":1})");
	JsonParserPtr ok = fs::read_json_file(root + "/ok.json");
	check(root_object(ok) != nullptr, "a JSON file parses");
	put(root + "/bad.json", "{not json");
	check(fs::read_json_file(root + "/bad.json") == nullptr, "invalid JSON is null");
	put(root + "/empty.json", "");
	check(fs::read_json_file(root + "/empty.json") == nullptr, "an empty file is null");
	check(fs::read_json_file(root + "/missing.json") == nullptr, "a missing file is null");
}

void test_write_text_atomic() {
	const std::string path = root + "/atomic.txt";
	check(fs::write_text_atomic(path, "first"), "a new file is written");
	check(fs::read_text_file(path) == "first", "the new file holds the text");
	check(fs::write_text_atomic(path, "second, longer"), "a file is replaced");
	check(fs::read_text_file(path) == "second, longer", "the replacement holds the text");
	check(fs::write_text_atomic(path, ""), "empty text is written");
	check(fs::read_text_file(path) == "", "the empty file is empty");
	check(named(root, "atomic.txt.") == 0, "no temporary file stays beside the target");

	check(!fs::write_text_atomic(root + "/no-such-dir/file", "x"),
		"a missing directory is a failure");

	// rename cannot put a file over a directory: the write fails, the directory stays and
	// the temporary file goes
	const std::string blocked = root + "/blocked";
	fs::mkdir_p(blocked);
	check(!fs::write_text_atomic(blocked, "x"), "a directory in the way is a failure");
	check(is_dir(blocked), "the directory in the way is untouched");
	check(named(root, "blocked.") == 0, "a failed write leaves no temporary file");
}

void test_quoting() {
	check(text::shell_quote("plain") == "'plain'", "plain text is quoted");
	check(text::shell_quote("") == "''", "empty text is an empty pair");
	check(text::shell_quote("it's") == "'it'\\''s'", "a single quote is closed and escaped");
	check(text::shell_quote("a b$c\"d") == "'a b$c\"d'", "everything else is literal");

	check(text::json_quote("plain") == "\"plain\"", "plain text is quoted");
	check(text::json_quote("a\"b\\c") == R"("a\"b\\c")", "quote and backslash are escaped");
	check(text::json_quote("\b\f\n\r\t") == R"("\b\f\n\r\t")",
		"the short escapes include backspace and form feed");
	check(text::json_quote(std::string_view("\x01\x1f", 2)) == R"("\u0001\u001f")",
		"other control characters are \\u escapes");
	check(text::json_quote("é→") == "\"é→\"", "UTF-8 passes through");

	std::string every;
	for (int c = 1; c < 0x80; c++) {
		every.push_back(static_cast<char>(c));
	}
	check(unquoted(text::json_quote(every)) == every,
		"every ASCII character survives a round trip through a JSON parser");
}

void test_text_helpers() {
	check(text::ascii_lower('A') == 'a' && text::ascii_lower('z') == 'z'
			&& text::ascii_lower('[') == '[',
		"ascii_lower maps A-Z only");
	check(text::ci_equal("Name", "nAME") && !text::ci_equal("Name", "Names"), "ci_equal");
	check(text::ci_starts_with("Firefox Web", "fire") && !text::ci_starts_with("Fi", "fire"),
		"ci_starts_with");
	check(text::ci_contains("Web Browser", "BROWS") && !text::ci_contains("Web", "x"),
		"ci_contains finds a needle");
	check(!text::ci_contains("Web", ""), "an empty needle is contained in nothing");

	check(text::parse_int("42") == 42 && text::parse_int("-7") == -7, "parse_int");
	check(!text::parse_int("").has_value() && !text::parse_int("4x").has_value()
			&& !text::parse_int(" 4").has_value() && !text::parse_int("99999999999").has_value(),
		"parse_int refuses anything but a whole in-range integer");

	const std::vector<std::string> items = text::split_list(" a ; b;;\tc\t;", ';');
	check(items == std::vector<std::string>{"a", "b", "c"},
		"split_list trims and drops empty items");
	check(text::split_list("", ';').empty(), "an empty list has no items");
}

// Whether `text` is well-formed UTF-8: no stray continuation byte and no sequence cut short.
bool utf8_whole(std::string_view text) {
	for (std::size_t i = 0; i < text.size();) {
		const auto lead = static_cast<unsigned char>(text[i]);
		const std::size_t length = lead < 0x80 ? 1 : (lead & 0xe0) == 0xc0 ? 2 : (lead & 0xf0) == 0xe0 ? 3
			: (lead & 0xf8) == 0xf0 ? 4 : 0;
		if (length == 0 || i + length > text.size()) {
			return false;
		}
		for (std::size_t next = 1; next < length; next++) {
			if ((static_cast<unsigned char>(text[i + next]) & 0xc0) != 0x80) {
				return false;
			}
		}
		i += length;
	}
	return true;
}

void test_replace_invalid_utf8() {
	const std::string bad = "\xef\xbf\xbd";
	check(text::replace_invalid_utf8("plain text") == "plain text", "ASCII is as it was");
	check(text::replace_invalid_utf8("\xc3\xa9\xe6\x97\xa5\xf0\x9f\x98\x80") == "\xc3\xa9\xe6\x97\xa5\xf0\x9f\x98\x80",
		"2-, 3- and 4-byte characters stay");
	check(text::replace_invalid_utf8("a\xff"
			"b") == "a" + bad + "b", "a byte UTF-8 never uses is replaced");
	check(text::replace_invalid_utf8("\x80\xbf") == bad + bad, "stray continuation bytes are replaced one each");
	check(text::replace_invalid_utf8("ab\xe6\x97") == "ab" + bad + bad, "a character cut short at the end");
	check(text::replace_invalid_utf8("\xe6\x97x") == bad + bad + "x", "a character cut short before ASCII");
	check(text::replace_invalid_utf8("\xe6\xe6\x97\xa5") == bad + "\xe6\x97\xa5",
		"a lead byte before a whole character is replaced alone");
	check(text::replace_invalid_utf8("\xc0\x80") == bad + bad && text::replace_invalid_utf8("\xe0\x80\x80") == bad + bad + bad,
		"overlong forms are replaced");
	check(text::replace_invalid_utf8("\xed\xa0\x80") == bad + bad + bad, "a surrogate is replaced");
	check(text::replace_invalid_utf8("\xf4\x90\x80\x80") == bad + bad + bad + bad
			&& text::replace_invalid_utf8("\xf5\x80\x80\x80") == bad + bad + bad + bad,
		"a value past U+10FFFF is replaced");
	check(text::replace_invalid_utf8("\xf4\x8f\xbf\xbf") == "\xf4\x8f\xbf\xbf", "U+10FFFF stays");
	check(text::replace_invalid_utf8("").empty(), "nothing in, nothing out");

	// every one- and two-byte string and every three-byte one that GLib reads as a character comes out
	// as GLib reads it, and every result is UTF-8
	const auto agrees = [](const std::string &in) {
		const std::string out = text::replace_invalid_utf8(in);
		const bool valid = g_utf8_validate(out.data(), static_cast<gssize>(out.size()), nullptr);
		const bool whole = g_utf8_validate(in.data(), static_cast<gssize>(in.size()), nullptr);
		return valid && (!whole || out == in);
	};
	bool all = true;
	for (int a = 1; a < 256; a++) {
		all = all && agrees(std::string(1, static_cast<char>(a)));
		for (int b = 1; b < 256; b++) {
			all = all && agrees({static_cast<char>(a), static_cast<char>(b)});
			for (const int c : {0x41, 0x80, 0x9f, 0xa0, 0xbf, 0xc2, 0xff}) {
				all = all && agrees({static_cast<char>(a), static_cast<char>(b), static_cast<char>(c)});
			}
		}
	}
	check(all, "what GLib reads as UTF-8 is kept, and nothing else comes out");
}

void test_strip_controls() {
	check(text::strip_controls("plain text") == "plain text", "text without controls is as it was");
	check(text::strip_controls("a\x1b[31mred\x1b]0;title\x07") == "a[31mred]0;title",
		"ESC and BEL go, so an escape sequence is plain letters");
	check(text::strip_controls(std::string_view("a\0b", 3)) == "ab", "NUL goes");
	check(text::strip_controls("a\tb\nc\rd\x7f"
			"e") == "abcde",
		"tab, newline, carriage return and DEL go");
	check(text::strip_controls("x\xc2\x9b"
			"31m\xc2\x85y\xc2\x80\xc2\x9f") == "x31my",
		"the C1 characters U+0080 to U+009F go, CSI among them");
	check(text::strip_controls("\xc2\xa0\xc3\xa9\xc3\x82\xe6\x97\xa5") == "\xc2\xa0\xc3\xa9\xc3\x82\xe6\x97\xa5",
		"U+00A0, \xc3\xa9, \xc3\x82 and a CJK character stay: only U+0080 to U+009F are C1");
	check(text::strip_controls("").empty(), "nothing in, nothing out");
}

void test_truncate_utf8() {
	check(text::truncate_utf8("short", 80) == "short" && text::truncate_utf8("exact", 5) == "exact",
		"text within the limit is whole");
	check(text::truncate_utf8("abcdef", 3) == "abc" && text::truncate_utf8("abcdef", 0).empty(),
		"ASCII is cut where asked");
	check(text::truncate_utf8("a\xc3\xa9", 2) == "a" && text::truncate_utf8("a\xc3\xa9", 3) == "a\xc3\xa9",
		"a two-byte character straddling the cut is dropped whole");
	const std::string_view three = "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e"; // three CJK characters
	check(text::truncate_utf8(three, 4) == three.substr(0, 3) && text::truncate_utf8(three, 5) == three.substr(0, 3)
			&& text::truncate_utf8(three, 6) == three.substr(0, 6),
		"a three-byte character straddling the cut is dropped whole");
	const std::string_view emoji = "a\xf0\x9f\x98\x80"; // a, then one four-byte character
	check(text::truncate_utf8(emoji, 2) == "a" && text::truncate_utf8(emoji, 3) == "a"
			&& text::truncate_utf8(emoji, 4) == "a" && text::truncate_utf8(emoji, 5) == emoji,
		"a four-byte character straddling the cut is dropped whole");
	check(text::truncate_utf8(std::string(5, '\x80') + "x", 5).size() == 5,
		"a run of stray continuation bytes is not UTF-8 and is cut where it is");

	std::string title;
	while (title.size() < 10000) {
		title += "\xe6\x97\xa5";
	}
	for (const std::size_t limit : std::vector<std::size_t>{1, 2, 3, 80, 1000, 1001, 1002}) {
		const std::string_view cut = text::truncate_utf8(title, limit);
		check(cut.size() <= limit && limit - cut.size() < 3 && utf8_whole(cut),
			std::format("a title of {} bytes cut to {} is {} bytes of whole characters", title.size(), limit,
				cut.size()));
	}
}

void test_escape_markup() {
	check(text::escape_markup("plain text, \"quoted\" and 'single'") == "plain text, \"quoted\" and 'single'",
		"text without & < > is as it was");
	check(text::escape_markup("Tom & Jerry <b>x</b>") == "Tom &amp; Jerry &lt;b&gt;x&lt;/b&gt;",
		"& < > are entities");
	check(text::escape_markup("<a href=\"https://example.invalid\">Sign in</a>")
			== "&lt;a href=\"https://example.invalid\"&gt;Sign in&lt;/a&gt;",
		"a link in a title stays text");
	check(text::escape_markup("&lt;") == "&amp;lt;", "an entity already there is escaped too");
	check(text::escape_markup("").empty(), "nothing in, nothing out");
}

void test_ini() {
	const text::Ini ini = text::parse_ini(
		"stray=before any group\r\n"
		"# comment\n"
		"[Desktop Entry]\r\n"
		"Name = Files \r\n"
		"Name=ignored, the first wins\n"
		"Empty=\n"
		"no equals here\n"
		"Exec=nautilus %U\n"
		"[Other]\n"
		"Name=other\n"
		"[Desktop Entry]\n"
		"Name=a later group of the same name\n"
		"[broken\n"
		"Name=in an unnamed group\n");

	const text::IniGroup *entry = ini.group("Desktop Entry");
	check(entry != nullptr, "the first group of a name is found");
	if (entry != nullptr) {
		check(entry->get("Name") != nullptr && *entry->get("Name") == "Files",
			"the first value wins and spaces are trimmed");
		check(entry->get("Exec") != nullptr && *entry->get("Exec") == "nautilus %U",
			"later keys are read");
		check(entry->get("Empty") == nullptr, "a key with no value is skipped");
		check(entry->get("stray") == nullptr, "lines before the first group are skipped");
		check(entry->entries.size() == 3, "only the keys of its own header belong to it");
	}
	check(ini.group("Other") != nullptr && *ini.group("Other")->get("Name") == "other",
		"a second group is found");
	check(ini.group("[broken") == nullptr && ini.group("broken") == nullptr,
		"a header that does not close names no group");
	check(ini.group("Missing") == nullptr, "a group the file lacks is null");

	std::string with_nul = "[A]\nk=v\n";
	with_nul.push_back('\0');
	with_nul += "[B]\nk=w\n";
	const text::Ini cut = text::parse_ini(with_nul);
	check(cut.group("A") != nullptr && cut.group("B") == nullptr, "a NUL ends the file");
	check(text::parse_ini("").groups.empty(), "empty text has no groups");
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/fs-text";
	std::error_code ec;
	std::filesystem::remove_all(root, ec);
	std::filesystem::create_directories(root, ec);

	test_mkdir_p();
	test_read_text_file();
	test_read_json_file();
	test_write_text_atomic();
	test_quoting();
	test_text_helpers();
	test_replace_invalid_utf8();
	test_strip_controls();
	test_truncate_utf8();
	test_escape_markup();
	test_ini();

	std::filesystem::remove_all(root, ec);
	return unit::summary();
}
