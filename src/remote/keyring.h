#pragma once

#include <gio/gio.h>

#include <expected>
#include <functional>
#include <string>
#include <string_view>

#include "core/handle.h"

namespace remote {

// Why an account's password did not come.
enum class KeyringFailure {
	// no Secret Service answers
	no_service,
	// the keyring is locked, or refuses to give the password
	refused,
	// the keyring keeps no password for the account
	no_password,
};

// The sentence an account's row shows for `failure`.
std::string_view sentence(KeyringFailure failure);

using Password = std::expected<std::string, KeyringFailure>;

// Reads an account's password from the Secret Service (docs/intents/apps/remote-desktops.md):
// the item with the attributes `application` = `wayland-canvas-remote` and `account` = the
// account's id, which `secret-tool store` made. Asynchronous, on the default glib main context.
class Keyring {
public:
	// Called once, from the main loop, with the password or why there is none.
	using Done = std::move_only_function<void(Password)>;

	Keyring();
	// A lookup still under way is cancelled and its callback never runs.
	~Keyring();
	Keyring(const Keyring &) = delete;
	Keyring &operator=(const Keyring &) = delete;

	// Looks up the password kept for `account_id`. The callback never runs before this returns.
	void lookup(std::string_view account_id, Done done);

private:
	Handle<GCancellable, g_object_unref> cancel_;
};

} // namespace remote
