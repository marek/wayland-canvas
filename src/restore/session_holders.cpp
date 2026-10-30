#include "restore/session_holders.h"

namespace restore {

SessionHolders::Claim SessionHolders::claim(std::string_view id, Holder holder) {
	auto held = holders_.find(id);
	if (held == holders_.end()) {
		holders_.emplace(std::string{id}, holder);
		return {};
	}
	if (held->second.client == holder.client) {
		return {.in_use = true, .replaced = std::nullopt};
	}
	Claim claim{.in_use = false, .replaced = held->second};
	held->second = holder;
	return claim;
}

void SessionHolders::release(std::string_view id, const void *session) {
	auto held = holders_.find(id);
	if (held != holders_.end() && held->second.session == session) {
		holders_.erase(held);
	}
}

std::optional<SessionHolders::Holder> SessionHolders::holder(std::string_view id) const {
	auto held = holders_.find(id);
	return held != holders_.end() ? std::optional<Holder>{held->second} : std::nullopt;
}

} // namespace restore
