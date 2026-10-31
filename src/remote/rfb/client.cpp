#include "remote/rfb/client.h"

#include <openssl/crypto.h>

#include <algorithm>
#include <format>
#include <optional>
#include <utility>

#include "remote/rfb/apple_login.h"
#include "remote/rfb/decoders.h"
#include "remote/rfb/latin1.h"
#include "remote/rfb/messages.h"
#include "remote/rfb/wire.h"

namespace remote::rfb {

namespace {

constexpr std::size_t version_bytes = 12;
constexpr int oldest_version = 3008;
constexpr std::uint8_t apple_login_type = 30;
constexpr std::size_t server_init_bytes = 24;
constexpr std::size_t true_colour_offset = 7;
constexpr std::size_t name_length_offset = 20;
constexpr std::size_t update_header_bytes = 4;
constexpr std::size_t rect_header_bytes = 12;
constexpr std::size_t cut_text_header_bytes = 8;
// The longest reason or desktop name taken from a server.
constexpr std::size_t max_server_words = 4096;
// The longest clipboard text taken from the server; more is dropped.
constexpr std::size_t max_cut_text_bytes = std::size_t{1} << 20;
// Requests kept ahead of the server's answers: one more past the one it is
// answering, so it can start the next picture the moment it finishes the
// current one, rather than wait a round trip for this client to ask again.
constexpr int pipelined_requests = 2;

constexpr std::uint8_t framebuffer_update = 0;
constexpr std::uint8_t set_colour_map_entries = 1;
constexpr std::uint8_t bell = 2;
constexpr std::uint8_t server_cut_text = 3;

constexpr std::string_view not_rfb = "The address does not answer as Screen Sharing does: it announced no RFB version";
constexpr std::string_view no_login = "Screen Sharing offers no login this session can use";
constexpr std::string_view colour_map = "Screen Sharing sends a colour-mapped picture, which this session cannot read";
constexpr std::string_view name_too_long = "Screen Sharing sent a desktop name that is too long";

// The version as major * 1000 + minor from "RFB xxx.yyy\n".
std::optional<int> parse_version(std::span<const std::uint8_t> bytes) {
	const auto digits = [&](std::size_t at) -> std::optional<int> {
		int value = 0;
		for (std::size_t i = at; i < at + 3; i++) {
			if (bytes[i] < '0' || bytes[i] > '9') {
				return std::nullopt;
			}
			value = value * 10 + (bytes[i] - '0');
		}
		return value;
	};
	const std::string_view prefix = "RFB ";
	if (!std::ranges::equal(bytes.first(prefix.size()), prefix) || bytes[7] != '.' || bytes[11] != '\n') {
		return std::nullopt;
	}
	const std::optional<int> major = digits(4);
	const std::optional<int> minor = digits(8);
	if (!major || !minor) {
		return std::nullopt;
	}
	return *major * 1000 + *minor;
}

} // namespace

class Client::Machine {
public:
	Machine(Credentials credentials, Events &events, RandomSource random) :
		credentials_(std::move(credentials)), events_(events), random_(std::move(random)) {}

	~Machine() { forget_password(); }

	void receive(std::span<const std::uint8_t> bytes) {
		if (failed_) {
			return;
		}
		// bytes go straight to the parser unless some of a message came before
		if (pending_.empty()) {
			const std::size_t used = consume(bytes);
			if (!failed_) {
				pending_.assign(bytes.begin() + static_cast<std::ptrdiff_t>(used), bytes.end());
			}
			return;
		}
		// a message's length is known from its start: the buffer is allocated once at that
		const std::size_t size = pending_.size() + bytes.size();
		if (size > pending_.capacity()) {
			pending_.reserve(std::max(size, wanted_));
		}
		pending_.insert(pending_.end(), bytes.begin(), bytes.end());
		const std::size_t used = consume(pending_);
		if (failed_) {
			// the parser is done with the bytes it was given
			std::vector<std::uint8_t>{}.swap(pending_);
			return;
		}
		pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(used));
		// what the next message needs is allocated again when its bytes come
		if (pending_.capacity() > max_retained_bytes && wanted_ <= max_retained_bytes) {
			std::vector<std::uint8_t>(pending_.begin(), pending_.end()).swap(pending_);
		}
	}

	std::vector<std::uint8_t> take_output() { return std::exchange(out_, {}); }

	bool failed() const { return failed_; }

	const Framebuffer &screen() const { return screen_; }

	void pointer(int x, int y, std::uint8_t buttons) {
		if (!ready_ || failed_) {
			return;
		}
		message::pointer_event(out_, std::clamp(x, 0, screen_.width - 1), std::clamp(y, 0, screen_.height - 1), buttons);
	}

	void key(std::uint32_t keysym, bool down) {
		if (!ready_ || failed_) {
			return;
		}
		message::key_event(out_, keysym, down);
	}

	void cut_text(std::string_view text) {
		if (!ready_ || failed_) {
			return;
		}
		message::client_cut_text(out_, text);
	}

private:
	enum class Stage {
		version,
		security_types,
		refusal,
		login_group,
		login_result,
		server_init,
		message,
		rectangle,
		discard,
	};

	// A FramebufferUpdate being read.
	struct Update {
		unsigned remaining = 0;
		std::vector<Rect> damage;
		bool resized = false;
	};

	// Reads as many whole messages from `data` as it holds; how many bytes it
	// used. A message that is not all there waits in `wanted_`, the bytes
	// from the first unused one that the next try needs.
	std::size_t consume(std::span<const std::uint8_t> data) {
		std::size_t used = 0;
		while (!failed_ && data.size() - used >= std::max<std::size_t>(wanted_, 1)) {
			const std::size_t taken = advance(data.subspan(used));
			if (taken == 0) {
				break;
			}
			used += taken;
			wanted_ = 0;
		}
		return used;
	}

	// Each stage returns the bytes it used, or none after saying how many it
	// needs (`need`) or after failing.
	std::size_t advance(std::span<const std::uint8_t> data) {
		switch (stage_) {
		case Stage::version: return read_version(data);
		case Stage::security_types: return read_security_types(data);
		case Stage::refusal: return read_refusal(data);
		case Stage::login_group: return read_login_group(data);
		case Stage::login_result: return read_login_result(data);
		case Stage::server_init: return read_server_init(data);
		case Stage::message: return read_message(data);
		case Stage::rectangle: return read_rectangle(data);
		case Stage::discard: return discard(data);
		}
		return 0;
	}

	std::size_t need(std::size_t bytes) {
		wanted_ = bytes;
		return 0;
	}

	std::size_t read_version(std::span<const std::uint8_t> data) {
		if (data.size() < version_bytes) {
			return need(version_bytes);
		}
		const std::optional<int> version = parse_version(data.first(version_bytes));
		if (!version) {
			fail(std::string{not_rfb});
			return 0;
		}
		if (*version < oldest_version) {
			fail(std::format("Screen Sharing speaks RFB {}.{}, older than the 3.8 this session needs",
				*version / 1000, *version % 1000));
			return 0;
		}
		message::protocol_version(out_);
		stage_ = Stage::security_types;
		return version_bytes;
	}

	std::size_t read_security_types(std::span<const std::uint8_t> data) {
		const std::size_t count = data[0];
		if (count == 0) {
			stage_ = Stage::refusal;
			return 1;
		}
		if (data.size() < 1 + count) {
			return need(1 + count);
		}
		if (!std::ranges::contains(data.subspan(1, count), apple_login_type)) {
			fail(std::string{no_login});
			return 0;
		}
		message::security_type(out_, apple_login_type);
		stage_ = Stage::login_group;
		return 1 + count;
	}

	// A server that offers no security type says why.
	std::size_t read_refusal(std::span<const std::uint8_t> data) {
		if (data.size() < 4) {
			return need(4);
		}
		const std::size_t length = wire::u32(data, 0);
		if (length > max_server_words) {
			fail("Screen Sharing refused the connection");
			return 0;
		}
		if (data.size() < 4 + length) {
			return need(4 + length);
		}
		const std::string reason = latin1::server_words(data.subspan(4, length));
		fail(reason.empty() ? "Screen Sharing refused the connection"
			: std::format("Screen Sharing refused the connection: {}", reason));
		return 0;
	}

	// The group and the server's key: a 2-byte generator and key length, then
	// the prime and the key at that length each.
	std::size_t read_login_group(std::span<const std::uint8_t> data) {
		if (data.size() < 4) {
			return need(4);
		}
		const std::size_t key_bytes = wire::u16(data, 2);
		const std::size_t total = 4 + 2 * key_bytes;
		if (data.size() < total) {
			return need(total);
		}
		const apple_login::Group group{wire::u16(data, 0), data.subspan(4, key_bytes),
			data.subspan(4 + key_bytes, key_bytes)};
		std::expected<std::vector<std::uint8_t>, std::string> reply =
			apple_login::reply(group, credentials_.user, credentials_.password, random_);
		forget_password();
		if (!reply) {
			fail(std::move(reply.error()));
			return 0;
		}
		wire::put_bytes(out_, *reply);
		stage_ = Stage::login_result;
		return total;
	}

	std::size_t read_login_result(std::span<const std::uint8_t> data) {
		if (data.size() < 4) {
			return need(4);
		}
		// a refusal's reason follows, and is not needed
		if (wire::u32(data, 0) != 0) {
			fail(std::string{login_refused});
			return 0;
		}
		message::client_init(out_);
		stage_ = Stage::server_init;
		return 4;
	}

	std::size_t read_server_init(std::span<const std::uint8_t> data) {
		if (data.size() < server_init_bytes) {
			return need(server_init_bytes);
		}
		if (data[true_colour_offset] == 0) {
			fail(std::string{colour_map});
			return 0;
		}
		const std::size_t name_bytes = wire::u32(data, name_length_offset);
		if (name_bytes > max_server_words) {
			fail(std::string{name_too_long});
			return 0;
		}
		const std::size_t total = server_init_bytes + name_bytes;
		if (data.size() < total) {
			return need(total);
		}
		std::expected<void, std::string> sized = resize(screen_, wire::u16(data, 0), wire::u16(data, 2));
		if (!sized) {
			fail(std::move(sized.error()));
			return 0;
		}
		message::set_pixel_format(out_);
		message::set_encodings(out_);
		message::update_request(out_, false, {0, 0, screen_.width, screen_.height});
		// One ahead of it already, so it need not wait a round trip to be asked again.
		for (int ahead = 1; ahead < pipelined_requests; ahead++) {
			message::update_request(out_, true, {0, 0, screen_.width, screen_.height});
		}
		stage_ = Stage::message;
		ready_ = true;
		events_.ready(screen_, latin1::server_words(data.subspan(server_init_bytes, name_bytes)));
		return total;
	}

	std::size_t read_message(std::span<const std::uint8_t> data) {
		switch (data[0]) {
		case framebuffer_update:
			if (data.size() < update_header_bytes) {
				return need(update_header_bytes);
			}
			update_.emplace().remaining = wire::u16(data, 2);
			stage_ = Stage::rectangle;
			if (update_->remaining == 0) {
				finish_update();
			}
			return update_header_bytes;
		case set_colour_map_entries:
			fail(std::string{colour_map});
			return 0;
		case bell:
			events_.bell();
			return 1;
		case server_cut_text:
			return read_cut_text(data);
		default:
			fail(std::format("Screen Sharing sent a message of type {}, which this session cannot read", data[0]));
			return 0;
		}
	}

	std::size_t read_cut_text(std::span<const std::uint8_t> data) {
		if (data.size() < cut_text_header_bytes) {
			return need(cut_text_header_bytes);
		}
		const std::size_t length = wire::u32(data, 4);
		if (length > max_cut_text_bytes) {
			discard_ = length;
			stage_ = Stage::discard;
			return cut_text_header_bytes;
		}
		if (data.size() < cut_text_header_bytes + length) {
			return need(cut_text_header_bytes + length);
		}
		events_.cut_text(latin1::to_utf8(data.subspan(cut_text_header_bytes, length)));
		return cut_text_header_bytes + length;
	}

	std::size_t discard(std::span<const std::uint8_t> data) {
		const std::size_t dropped = std::min(discard_, data.size());
		discard_ -= dropped;
		if (discard_ == 0) {
			stage_ = Stage::message;
		}
		return dropped;
	}

	std::size_t read_rectangle(std::span<const std::uint8_t> data) {
		if (data.size() < rect_header_bytes) {
			return need(rect_header_bytes);
		}
		const Rect rect{wire::u16(data, 0), wire::u16(data, 2), wire::u16(data, 4), wire::u16(data, 6)};
		const std::int32_t encoding = wire::s32(data, 8);
		Framing framing = decoders_.frame(screen_, encoding, rect, data.subspan(rect_header_bytes));
		if (framing.state == Framing::State::incomplete) {
			return need(rect_header_bytes + framing.bytes);
		}
		if (framing.state == Framing::State::refused) {
			fail(std::move(framing.reason));
			return 0;
		}
		if (!apply(static_cast<Encoding>(encoding), rect, data.subspan(rect_header_bytes, framing.bytes))) {
			return 0;
		}
		return rect_header_bytes + framing.bytes;
	}

	// One rectangle of the update; false once it has failed the client.
	bool apply(Encoding encoding, const Rect &rect, std::span<const std::uint8_t> body) {
		bool last = encoding == Encoding::last_rect;
		std::expected<void, std::string> done;
		if (encoding == Encoding::desktop_size) {
			done = resize(screen_, rect.width, rect.height);
			if (done) {
				update_->resized = true;
				update_->damage.clear();
				events_.resized(screen_);
			}
		} else if (encoding == Encoding::cursor) {
			std::expected<Cursor, std::string> cursor = decode_cursor(rect, body);
			if (cursor) {
				events_.cursor(*cursor);
			} else {
				done = std::unexpected{std::move(cursor.error())};
			}
		} else if (!last) {
			done = decoders_.draw(screen_, encoding, rect, body);
			if (done && rect.width > 0 && rect.height > 0) {
				update_->damage.push_back(rect);
			}
		}
		if (!done) {
			fail(std::move(done.error()));
			return false;
		}
		if (last || --update_->remaining == 0) {
			finish_update();
		}
		return true;
	}

	// The update is whole: ask for the next, and tell what it drew. After a
	// new screen size the picture is asked for whole.
	void finish_update() {
		const Update update = std::move(*update_);
		update_.reset();
		stage_ = Stage::message;
		message::update_request(out_, !update.resized, {0, 0, screen_.width, screen_.height});
		if (!update.damage.empty()) {
			events_.updated(screen_, update.damage);
		}
	}

	void fail(std::string reason) {
		if (failed_) {
			return;
		}
		failed_ = true;
		out_.clear();
		pending_.clear();
		forget_password();
		events_.failed(std::move(reason));
	}

	// Past the login nothing needs it.
	void forget_password() {
		OPENSSL_cleanse(credentials_.password.data(), credentials_.password.size());
		credentials_.password.clear();
	}

	Credentials credentials_;
	Events &events_;
	RandomSource random_;
	Decoders decoders_;
	Framebuffer screen_;
	// the start of a message that has not all arrived
	std::vector<std::uint8_t> pending_;
	std::vector<std::uint8_t> out_;
	Stage stage_ = Stage::version;
	std::size_t wanted_ = 0;
	std::size_t discard_ = 0;
	std::optional<Update> update_;
	bool failed_ = false;
	bool ready_ = false;
};

Client::Client(Credentials credentials, Events &events, RandomSource random) :
	machine_(std::make_unique<Machine>(std::move(credentials), events, std::move(random))) {}

Client::~Client() = default;

void Client::receive(std::span<const std::uint8_t> bytes) {
	machine_->receive(bytes);
}

std::vector<std::uint8_t> Client::take_output() {
	return machine_->take_output();
}

bool Client::failed() const {
	return machine_->failed();
}

const Framebuffer &Client::screen() const {
	return machine_->screen();
}

void Client::pointer(int x, int y, std::uint8_t buttons) {
	machine_->pointer(x, y, buttons);
}

void Client::key(std::uint32_t keysym, bool down) {
	machine_->key(keysym, down);
}

void Client::cut_text(std::string_view text) {
	machine_->cut_text(text);
}

} // namespace remote::rfb
