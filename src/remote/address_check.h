#pragma once

#include <gio/gio.h>

#include <functional>
#include <string>

#include "core/handle.h"
#include "remote/glib_async.h"

namespace remote {

// The connect part of the Mac's address: the host is looked up, and a host whose every address
// is this machine's is refused with a sentence, never taken for the Mac.
class AddressCheck {
public:
	// Called once, from the main loop, never before run() returns: empty when the host may be
	// connected to, else the sentence the session ends with.
	using Done = std::function<void(std::string failure)>;

	AddressCheck();
	// A lookup under way is cancelled and its callback never runs.
	~AddressCheck();
	AddressCheck(const AddressCheck &) = delete;
	AddressCheck &operator=(const AddressCheck &) = delete;

	// `address` is as the account wrote it, which the sentences name; `host` is its host.
	void run(std::string address, std::string host, Done done);

private:
	Handle<GCancellable, g_object_unref> cancel_;
	Lifetime life_;
};

} // namespace remote
