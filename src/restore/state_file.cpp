#include "restore/state_file.h"

#include <unistd.h>

#include <cstdio>

#include "core/config.h"
#include "core/fs.h"
#include "core/wlr.h"

namespace restore {

std::optional<std::string> read_state_text(const std::string &path) {
	if (access(path.c_str(), F_OK) != 0) {
		return std::nullopt;
	}
	std::optional<std::string> text = fs::read_text_file(path, config::session_file_max_bytes);
	if (!text.has_value()) {
		set_aside(path, "cannot be read");
	}
	return text;
}

void set_aside(const std::string &path, const std::string &why) {
	std::string aside = path + config::set_aside_suffix;
	if (std::rename(path.c_str(), aside.c_str()) != 0) {
		wlr_log(WLR_ERROR, "%s: %s; it could not be set aside, and nothing is restored from it",
			path.c_str(), why.c_str());
		return;
	}
	wlr_log(WLR_ERROR, "%s: %s; set aside as %s, and nothing is restored from it",
		path.c_str(), why.c_str(), aside.c_str());
}

bool write_state_text(const std::string &directory, const std::string &path,
		const std::string &text, fs::Flush flush) {
	if (!fs::mkdir_p(directory) || !fs::write_text_atomic(path, text, flush)) {
		wlr_log(WLR_ERROR, "could not write %s", path.c_str());
		return false;
	}
	return true;
}

} // namespace restore
