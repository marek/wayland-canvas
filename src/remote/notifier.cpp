#include "remote/notifier.h"

#include "core/text.h"

namespace remote {

namespace {

constexpr const char *application = "wayland-canvas-remote";
constexpr const char *service = "org.freedesktop.Notifications";
constexpr const char *object_path = "/org/freedesktop/Notifications";
constexpr unsigned give_up_ms = 2000;
constexpr int no_expiry_choice = -1; // the server's own default

} // namespace

Notifier::Notifier() : cancel_(g_cancellable_new()) {}

Notifier::~Notifier() {
	g_cancellable_cancel(cancel_.get());
}

void Notifier::send(std::string summary, std::string body, std::function<void()> done) {
	sending_.remove_if([](const Send &sent) { return sent.finished; });
	Send &send = sending_.emplace_back();
	send.done = std::move(done);
	send.timeout.after(give_up_ms, [this, &send] { finish(send); });
	const AsyncCallback got = completion([this, token = life_.token(), &send, summary = std::move(summary),
			body = std::move(body)](GObject *, GAsyncResult *result) {
		GDBusConnection *bus = g_bus_get_finish(result, nullptr);
		if (token.expired()) {
			if (bus != nullptr) {
				g_object_unref(bus);
			}
			return;
		}
		if (bus == nullptr) {
			finish(send);
			return;
		}
		send.bus.reset(bus);
		// a vanished bus is the session ending, not this program's reason to exit
		g_dbus_connection_set_exit_on_close(bus, FALSE);
		call(send, summary, body);
	});
	g_bus_get(G_BUS_TYPE_SESSION, cancel_.get(), got.function, got.data);
}

GVariant *notify_arguments(std::string_view summary, std::string_view body) {
	GVariantBuilder actions;
	g_variant_builder_init(&actions, G_VARIANT_TYPE("as"));
	GVariantBuilder hints;
	g_variant_builder_init(&hints, G_VARIANT_TYPE("a{sv}"));
	// GLib refuses a string that is not UTF-8, and the text can come from the Mac
	const std::string valid_summary = text::replace_invalid_utf8(summary);
	// a notification's body is markup
	const std::string markup = text::escape_markup(text::replace_invalid_utf8(body));
	return g_variant_new("(susssasa{sv}i)", application, 0u, "", valid_summary.c_str(), markup.c_str(),
		&actions, &hints, no_expiry_choice);
}

void Notifier::call(Send &send, const std::string &summary, const std::string &body) {
	GVariant *arguments = notify_arguments(summary, body);
	const AsyncCallback sent = completion([this, token = life_.token(), &send](GObject *source, GAsyncResult *result) {
		GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr);
		if (reply != nullptr) {
			g_variant_unref(reply);
		}
		if (!token.expired()) {
			finish(send);
		}
	});
	g_dbus_connection_call(send.bus.get(), service, object_path, service, "Notify", arguments, nullptr,
		G_DBUS_CALL_FLAGS_NONE, give_up_ms, cancel_.get(), sent.function, sent.data);
}

void Notifier::finish(Send &send) {
	if (send.finished) {
		return;
	}
	send.finished = true;
	send.timeout.cancel();
	send.bus.reset();
	std::function<void()> done = std::move(send.done);
	send.done = nullptr;
	if (done) {
		done();
	}
}

} // namespace remote
