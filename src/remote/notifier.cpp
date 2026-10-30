#include "remote/notifier.h"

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
	done_ = std::move(done);
	timeout_.after(give_up_ms, [this] { finish(); });
	const AsyncCallback got = completion([this, token = life_.token(), summary = std::move(summary),
			body = std::move(body)](GObject *, GAsyncResult *result) {
		GDBusConnection *bus = g_bus_get_finish(result, nullptr);
		if (token.expired()) {
			if (bus != nullptr) {
				g_object_unref(bus);
			}
			return;
		}
		if (bus == nullptr) {
			finish();
			return;
		}
		bus_.reset(bus);
		// a vanished bus is the session ending, not this program's reason to exit
		g_dbus_connection_set_exit_on_close(bus, FALSE);
		call(bus, summary, body);
	});
	g_bus_get(G_BUS_TYPE_SESSION, cancel_.get(), got.function, got.data);
}

void Notifier::call(GDBusConnection *bus, const std::string &summary, const std::string &body) {
	GVariantBuilder actions;
	g_variant_builder_init(&actions, G_VARIANT_TYPE("as"));
	GVariantBuilder hints;
	g_variant_builder_init(&hints, G_VARIANT_TYPE("a{sv}"));
	GVariant *arguments = g_variant_new("(susssasa{sv}i)", application, 0u, "", summary.c_str(),
		body.c_str(), &actions, &hints, no_expiry_choice);
	const AsyncCallback sent = completion([this, token = life_.token()](GObject *source, GAsyncResult *result) {
		GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr);
		if (reply != nullptr) {
			g_variant_unref(reply);
		}
		if (!token.expired()) {
			finish();
		}
	});
	g_dbus_connection_call(bus, service, object_path, service, "Notify", arguments, nullptr,
		G_DBUS_CALL_FLAGS_NONE, give_up_ms, cancel_.get(), sent.function, sent.data);
}

void Notifier::finish() {
	timeout_.cancel();
	if (!done_) {
		return;
	}
	std::function<void()> done = std::move(done_);
	done_ = nullptr;
	done();
}

} // namespace remote
