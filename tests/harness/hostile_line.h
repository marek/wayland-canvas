#pragma once

// A last line of ssh's stderr that a session must not carry as it is: an escape sequence, two
// bytes that are not UTF-8 and 10 000 bytes of text. The stand-in ssh prints it from the world's
// `ssh.error-line` (tests/scenarios/remote-standins/README.md).

#include <cstddef>
#include <string>

namespace harness {

// The line as the world holds it: a JSON string whose \udcff and \udcfe stand for the bytes 0xff
// and 0xfe.
inline const std::string hostile_line_json =
	R"("\u001b[31mDenied\u001b]0;pwned\u0007 \udcff\udcfe )" + std::string(10000, 'x') + '"';

// The first `max_bytes` of the line as a sentence carries it: ESC and BEL dropped, each byte that
// is not UTF-8 replaced by U+FFFD, the rest cut at `max_bytes`.
inline std::string hostile_words(std::size_t max_bytes) {
	const std::string clean = "[31mDenied]0;pwned \xef\xbf\xbd\xef\xbf\xbd " + std::string(10000, 'x');
	return clean.substr(0, max_bytes);
}

} // namespace harness
