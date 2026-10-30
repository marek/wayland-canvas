#pragma once

#include <optional>
#include <string>

#include "core/fs.h"

namespace restore {

// How the state files of restore at login are read and written
// (docs/intents/workspace/restore-at-login.md): each is written whole and
// renamed into place, and one that cannot be read is set aside beside itself.

// The text of the file at `path`; none when there is no such file, or when it
// is too large or cannot be read, in which case it is set aside.
std::optional<std::string> read_state_text(const std::string &path);

// Renames the file at `path` beside itself, so nothing is read from it again
// and the next write does not replace it, and logs `why`.
void set_aside(const std::string &path, const std::string &why);

// Writes `text` to `path` in `directory`, made when it is missing, and with
// `flush` on the disk or left to the kernel (fs::write_text_atomic); false,
// with the file untouched, when a step fails.
bool write_state_text(const std::string &directory, const std::string &path,
	const std::string &text, fs::Flush flush = fs::Flush::later);

} // namespace restore
