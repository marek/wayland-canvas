#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "remote/account.h"
#include "remote/address_check.h"
#include "remote/check_text.h"
#include "remote/children.h"
#include "remote/keyring.h"
#include "remote/login_probe.h"
#include "remote/mac/window_list.h"
#include "remote/mac_shell.h"
#include "remote/port_probe.h"
#include "remote/ssh_master.h"
#include "remote/window_list_probe.h"

namespace remote {

// `wayland-canvas-remote check <id>` (docs/intents/apps/remote-desktops.md, The check): what a
// session with the account's machine needs, tried part by part. Each part is printed on standard
// output as one JSON line when it ends, in the order the parts are tried; a part that needs one
// that failed is printed as not checked. It starts what a session starts, an ssh master and
// commands over it, and ends all of it with the check.
class Check : public SshMasterEvents {
public:
	// Called once, from the main loop, when the check is over and nothing of it is left running:
	// 0 when every part passed, else 1.
	using Finished = std::function<void(int status)>;

	// `directory` is the session program's runtime directory, which holds the check's ssh control
	// socket under a name of its own, so a session of the account is never disturbed.
	Check(Account account, std::string directory, Finished finished);
	Check(const Check &) = delete;
	Check &operator=(const Check &) = delete;

	// Starts the first part. Called once.
	void start();
	// Ends the check where it is, as a signal does: the parts printed stay, what runs is ended.
	void abort();

private:
	void master_ready() override;
	void master_ended(std::string error_text, int exit_status) override;

	void check_address();
	void address_answered(std::string failure);
	void port_answered(int port, std::string failure);
	void password_found(Password password);
	void open_master();
	void check_login();
	void login_answered(std::string failure);
	void after_login();
	void check_remote_login();
	void check_window_list();
	void window_list_read(const WindowListProbe::Outcome &outcome);
	void check_titles();
	void check_raise();

	// Prints the part's line.
	void emit(const CheckPart &part);
	// Prints every part from `first` to the last as not checked, needing `needs`, and ends the check.
	void skip_from(MacPart first, MacPart needs);
	// Ends the check after what is printed: a callback that is deep in an object it ends must not
	// destroy it, so every ending runs from the main loop.
	void finish();
	void teardown();
	void then(std::function<void()> next);

	MacAccess access() const;

	Account account_;
	std::string directory_;
	Finished finished_;
	std::optional<Endpoint> endpoint_;
	SshTarget target_;
	Password password_ = std::unexpected(KeyringFailure::no_password);
	// The ordinary windows of the Mac's window list, front to back
	std::vector<mac::Window> windows_;
	// Every part printed so far passed
	bool passed_all_ = true;
	bool master_up_ = false;
	bool ending_ = false;

	Children children_;
	Keyring keyring_;
	AddressCheck address_check_;
	PortProbe port_probe_;
	Timer step_;
	std::unique_ptr<SshMaster> master_;
	std::unique_ptr<LoginProbe> login_;
	std::unique_ptr<MacShell> shell_;
	std::unique_ptr<WindowListProbe> list_probe_;
};

} // namespace remote
