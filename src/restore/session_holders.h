#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace restore {

// Who holds each session of the protocol: the one client, through the one
// session object, that asked for it last (docs/intents/workspace/
// restore-at-login.md). A client asking for a session it holds already has
// asked wrongly; another client asking takes it over, and the one that held it
// is replaced. Identities are opaque: the protocol layer passes pointers, a
// test passes whatever differs.
class SessionHolders {
public:
	struct Holder {
		const void *client = nullptr;
		const void *session = nullptr;

		bool operator==(const Holder &) const = default;
	};

	struct Claim {
		// The same client holds the session already: nothing changed.
		bool in_use = false;
		// The holder that another client took the session from.
		std::optional<Holder> replaced;
	};

	// `holder` asks for the session `id`.
	Claim claim(std::string_view id, Holder holder);
	// `session` lets go of `id`; nothing when another holds it by then.
	void release(std::string_view id, const void *session);
	std::optional<Holder> holder(std::string_view id) const;

private:
	std::map<std::string, Holder, std::less<>> holders_;
};

} // namespace restore
