#include "remote/address_check.h"

#include <vector>

#include "remote/own_address.h"
#include "remote/sentences.h"

namespace remote {

namespace {

std::string lookup_failure(const GError &error) {
	if (error.domain == G_RESOLVER_ERROR && error.code == G_RESOLVER_ERROR_NOT_FOUND) {
		return "the name does not resolve";
	}
	if (error.domain == G_RESOLVER_ERROR && error.code == G_RESOLVER_ERROR_TEMPORARY_FAILURE) {
		return "the name could not be looked up";
	}
	return error.message;
}

std::vector<std::string> texts_of(GList *addresses) {
	std::vector<std::string> texts;
	for (const GList *link = addresses; link != nullptr; link = link->next) {
		char *text = g_inet_address_to_string(G_INET_ADDRESS(link->data));
		texts.emplace_back(text);
		g_free(text);
	}
	return texts;
}

} // namespace

AddressCheck::AddressCheck() : cancel_(g_cancellable_new()) {}

AddressCheck::~AddressCheck() {
	g_cancellable_cancel(cancel_.get());
}

void AddressCheck::run(std::string address, std::string host, Done done) {
	GResolver *resolver = g_resolver_get_default();
	const AsyncCallback found = completion([token = life_.token(), address = std::move(address),
			host, done = std::move(done)](GObject *source, GAsyncResult *result) {
		GError *raw = nullptr;
		GList *addresses = g_resolver_lookup_by_name_finish(G_RESOLVER(source), result, &raw);
		const std::vector<std::string> resolved = texts_of(addresses);
		g_resolver_free_addresses(addresses);
		const std::string failure = raw != nullptr
			? unreachable_sentence(address, lookup_failure(*raw)) : std::string();
		g_clear_error(&raw);
		g_object_unref(source);
		if (token.expired()) {
			return;
		}
		if (!failure.empty()) {
			done(failure);
			return;
		}
		done(machine_sentence(host, resolved, machine_addresses()).value_or(std::string()));
	});
	g_resolver_lookup_by_name_async(resolver, host.c_str(), cancel_.get(), found.function, found.data);
}

} // namespace remote
