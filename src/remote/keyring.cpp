#include "remote/keyring.h"

#include <libsecret/secret.h>

#include <memory>

namespace remote {

namespace {

constexpr const char *application_attribute = "application";
constexpr const char *account_attribute = "account";
constexpr const char *application_name = "wayland-canvas-remote";

// DONT_MATCH_NAME: items secret-tool made carry no schema name
const SecretSchema schema = {
	.name = "org.wayland-canvas.remote",
	.flags = SECRET_SCHEMA_DONT_MATCH_NAME,
	.attributes = {
		{application_attribute, SECRET_SCHEMA_ATTRIBUTE_STRING},
		{account_attribute, SECRET_SCHEMA_ATTRIBUTE_STRING},
		{nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING},
	},
};

constexpr SecretSearchFlags search_flags = static_cast<SecretSearchFlags>(
	SECRET_SEARCH_ALL | SECRET_SEARCH_UNLOCK | SECRET_SEARCH_LOAD_SECRETS);

void free_items(GList *items) {
	g_list_free_full(items, g_object_unref);
}

using ItemList = Handle<GList, free_items>;
using SecretValuePtr = Handle<SecretValue, secret_value_unref>;
using ErrorPtr = Handle<GError, g_error_free>;

// One lookup under way. It carries the callback itself, so it never touches the Keyring
// that started it: a cancelled lookup has nobody to tell.
struct Request {
	Keyring::Done done;
	Handle<GCancellable, g_object_unref> cancel;
	std::string account;
	Handle<SecretService, g_object_unref> service;

	bool cancelled() const { return g_cancellable_is_cancelled(cancel.get()); }

	void finish(Password result) {
		if (!cancelled()) {
			done(std::move(result));
		}
	}
};

bool service_gone(const GError *error) {
	return g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)
		|| g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER)
		|| g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_NO_SERVER)
		|| g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_DISCONNECTED);
}

// The text of the first item whose secret is loaded; none when every item is still locked.
std::optional<std::string> first_secret(GList *items) {
	for (const GList *link = items; link != nullptr; link = link->next) {
		const SecretValuePtr secret(secret_item_get_secret(SECRET_ITEM(link->data)));
		if (secret == nullptr) {
			continue;
		}
		gsize length = 0;
		const gchar *bytes = secret_value_get(secret.get(), &length);
		return std::string(bytes, length);
	}
	return std::nullopt;
}

void on_search(GObject *, GAsyncResult *result, gpointer data) {
	const std::unique_ptr<Request> request(static_cast<Request *>(data));
	GError *raw = nullptr;
	const ItemList items(secret_service_search_finish(request->service.get(), result, &raw));
	const ErrorPtr error(raw);
	if (request->cancelled()) {
		return;
	}
	if (error != nullptr) {
		request->finish(std::unexpected(service_gone(error.get())
			? KeyringFailure::no_service : KeyringFailure::refused));
		return;
	}
	if (items == nullptr) {
		request->finish(std::unexpected(KeyringFailure::no_password));
		return;
	}
	std::optional<std::string> password = first_secret(items.get());
	request->finish(password.has_value() ? Password(std::move(*password))
		: std::unexpected(KeyringFailure::refused));
}

void on_service(GObject *, GAsyncResult *result, gpointer data) {
	std::unique_ptr<Request> request(static_cast<Request *>(data));
	request->service.reset(secret_service_get_finish(result, nullptr));
	if (request->cancelled()) {
		return;
	}
	if (request->service == nullptr) {
		request->finish(std::unexpected(KeyringFailure::no_service));
		return;
	}
	const Handle<GHashTable, g_hash_table_unref> attributes(secret_attributes_build(&schema,
		application_attribute, application_name, account_attribute, request->account.c_str(),
		nullptr));
	SecretService *service = request->service.get();
	GCancellable *cancel = request->cancel.get();
	// the search's callback takes the request over
	secret_service_search(service, &schema, attributes.get(), search_flags, cancel, on_search,
		request.release());
}

} // namespace

std::string_view sentence(KeyringFailure failure) {
	switch (failure) {
	case KeyringFailure::no_service:
		return "No keyring answers: the Secret Service is not running";
	case KeyringFailure::refused:
		return "The keyring is locked, or refused to give the password";
	case KeyringFailure::no_password:
		return "No password is kept for this account: save one on the Remote page";
	}
	return {};
}

Keyring::Keyring() : cancel_(g_cancellable_new()) {}

Keyring::~Keyring() {
	g_cancellable_cancel(cancel_.get());
}

void Keyring::lookup(std::string_view account_id, Done done) {
	// the service is found first: a connection error is "no service", every later one a refusal
	Request *request = new Request{
		.done = std::move(done),
		.cancel = Handle<GCancellable, g_object_unref>(G_CANCELLABLE(g_object_ref(cancel_.get()))),
		.account = std::string(account_id),
	};
	secret_service_get(SECRET_SERVICE_NONE, request->cancel.get(), on_service, request);
}

} // namespace remote
