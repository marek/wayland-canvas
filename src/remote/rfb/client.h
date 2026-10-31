#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "remote/rfb/apple_login.h"

// The RFB 3.8 client of a Mac's Screen Sharing, sans-IO: the bytes the
// connection read go in, the bytes to write come out, and what the remote
// screen does comes back through Events. It knows no socket and no main loop.
namespace remote::rfb {

// The reason Events::failed gets for a refused Apple login. A Mac gives no reason, so it names both
// causes.
inline constexpr std::string_view login_refused =
	"The login was refused: a wrong password, or an account Screen Sharing does not let in";

struct Credentials {
	std::string user;
	std::string password;
};

struct Rect {
	int x = 0, y = 0, width = 0, height = 0;
};

// The remote screen: XRGB8888 (0x00RRGGBB), row-major, stride width * 4.
struct Framebuffer {
	int width = 0, height = 0;
	std::vector<std::uint32_t> pixels;
};

// ARGB8888, not premultiplied; alpha 0 or 255 from the cursor's mask. A pixel
// the mask hides is 0. A cursor of no size hides the pointer.
struct Cursor {
	int width = 0, height = 0, hot_x = 0, hot_y = 0;
	std::vector<std::uint32_t> argb;
};

// Called from receive(), in the order the server's messages arrive. The
// screen handed to a call is the client's own and stays valid until the next
// call into the client; a callback may call the client's input methods but
// not receive().
class Events {
public:
	virtual ~Events() = default;
	// ServerInit is read: the screen at the server's size, still black.
	virtual void ready(const Framebuffer &screen, std::string_view name) = 0;
	// DesktopSize: the screen has its new size. The top-left part both sizes
	// share is kept, the rest is black, and the server redraws it next.
	virtual void resized(const Framebuffer &screen) = 0;
	// One whole FramebufferUpdate is applied; `damage` is what it drew,
	// within the screen. An update that drew nothing is not reported.
	virtual void updated(const Framebuffer &screen, std::span<const Rect> damage) = 0;
	virtual void cursor(const Cursor &cursor) = 0;
	virtual void cut_text(std::string_view text) = 0; // ServerCutText as UTF-8
	virtual void bell() = 0;
	// The sentence the row shows. Nothing more is read, written or reported.
	virtual void failed(std::string reason) = 0;
};

class Client {
public:
	// `random` gives the private key and the filler of Apple's login.
	Client(Credentials credentials, Events &events, RandomSource random = system_random);
	~Client();
	Client(const Client &) = delete;
	Client &operator=(const Client &) = delete;

	// What the connection read, in any pieces; a message is acted on once all
	// of it has arrived. May call events.
	void receive(std::span<const std::uint8_t> bytes);
	// What to write to the connection since the last call; empty when nothing.
	std::vector<std::uint8_t> take_output();
	bool failed() const;
	// The screen as the last call to the events left it; it changes only inside `receive`.
	const Framebuffer &screen() const;

	// The input methods send nothing before ready() and after a failure.
	// Bit 0 left, 1 middle, 2 right, 3 and 4 wheel up and down, 5 and 6 wheel
	// left and right; the point is kept on the screen.
	void pointer(int x, int y, std::uint8_t buttons);
	void key(std::uint32_t keysym, bool down);
	// ClientCutText: UTF-8 in, Latin-1 on the wire, with what Latin-1 lacks
	// sent as '?' and line ends as a bare newline.
	void cut_text(std::string_view text);

private:
	class Machine;
	std::unique_ptr<Machine> machine_;
};

} // namespace remote::rfb
