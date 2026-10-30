#include "remote/own_address.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>

#include <algorithm>
#include <format>

#include <gio/gio.h>

#include "core/handle.h"

namespace remote {

namespace {

using InetAddressPtr = Handle<GInetAddress, g_object_unref>;

// "fe80::1%lo0" is "fe80::1"
std::string_view without_zone(std::string_view address) {
	return address.substr(0, address.find('%'));
}

InetAddressPtr parse(std::string_view address) {
	return InetAddressPtr(g_inet_address_new_from_string(std::string(without_zone(address)).c_str()));
}

bool loopback_link_local(GInetAddress &address) {
	static const guint8 bytes[16] = {0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
	return g_inet_address_get_family(&address) == G_SOCKET_FAMILY_IPV6
		&& g_inet_address_get_native_size(&address) == sizeof bytes
		&& std::equal(bytes, bytes + sizeof bytes, g_inet_address_to_bytes(&address));
}

} // namespace

std::vector<std::string> machine_addresses() {
	std::vector<std::string> addresses;
	ifaddrs *list = nullptr;
	if (getifaddrs(&list) != 0) {
		return addresses;
	}
	for (const ifaddrs *entry = list; entry != nullptr; entry = entry->ifa_next) {
		if (entry->ifa_addr == nullptr) {
			continue;
		}
		char text[INET6_ADDRSTRLEN] = {};
		if (entry->ifa_addr->sa_family == AF_INET) {
			const auto *address = reinterpret_cast<const sockaddr_in *>(entry->ifa_addr);
			inet_ntop(AF_INET, &address->sin_addr, text, sizeof text);
		} else if (entry->ifa_addr->sa_family == AF_INET6) {
			const auto *address = reinterpret_cast<const sockaddr_in6 *>(entry->ifa_addr);
			inet_ntop(AF_INET6, &address->sin6_addr, text, sizeof text);
		}
		if (text[0] != '\0') {
			addresses.emplace_back(text);
		}
	}
	freeifaddrs(list);
	return addresses;
}

bool is_machine_address(std::string_view address, std::span<const std::string> machine) {
	const InetAddressPtr parsed = parse(address);
	if (parsed == nullptr) {
		return false;
	}
	if (g_inet_address_get_is_loopback(parsed.get()) || loopback_link_local(*parsed)) {
		return true;
	}
	return std::ranges::any_of(machine, [&parsed](const std::string &own) {
		const InetAddressPtr other = parse(own);
		return other != nullptr && g_inet_address_equal(parsed.get(), other.get());
	});
}

std::optional<std::string> machine_sentence(std::string_view host,
		std::span<const std::string> resolved, std::span<const std::string> machine) {
	if (resolved.empty() || !std::ranges::all_of(resolved, [machine](const std::string &address) {
			return is_machine_address(address, machine);
		})) {
		return std::nullopt;
	}
	const std::string_view first = resolved.front();
	if (without_zone(host) == without_zone(first)) {
		return std::format("{} is this machine, not the Mac: use the Mac's IP address", host);
	}
	return std::format("{} resolves to {}, which is this machine, not the Mac: use the Mac's IP address",
		host, first);
}

} // namespace remote
