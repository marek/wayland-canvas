#!/usr/bin/env python3
"""A Secret Service stand-in for the remote desktop scenarios, on a private session bus only.

Run by the system python (dbus-python and PyGObject, no dbusmock) after the scenario's
session bus is up, so the Remote page and the session program read a keyring of the run's
own instead of the user's:

    secret_service.py [--item ATTRIBUTES:SECRET]... [--locked]

It owns org.freedesktop.secrets with the `plain` session algorithm and one default
collection, at its own path and at the alias path `default`. CreateItem with replace,
SearchItems, GetSecrets, Item.Delete and the properties work, so `secret-tool store`,
`lookup` and `clear` and libsecret's own lookups run against it. Items live in memory only.

The collection can be locked: `--locked` locks it once the `--item` items (each
`attribute=value[,attribute=value]...:secret`) are in, and the Secret Service's own Lock
call (`secret_service_lock`) locks it later. A locked collection still lists its items, as
locked, gives no secret, takes no new item, and cannot be unlocked: Unlock is a no-op.

Prints READY on stdout once the name is owned. Exits when the bus goes away or on SIGTERM.
Refuses to start unless DBUS_SESSION_BUS_ADDRESS is set to a bus other than the user's own.
"""

import argparse
import os
import signal
import sys

import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

try:
    from gi.repository import GLibUnix
    signal_add = GLibUnix.signal_add
except ImportError:
    signal_add = GLib.unix_signal_add

BUS_NAME = "org.freedesktop.secrets"
SERVICE_PATH = "/org/freedesktop/secrets"
COLLECTION_PATH = SERVICE_PATH + "/collection/standin"
ALIAS_PATH = SERVICE_PATH + "/aliases/default"
SESSION_PATH = SERVICE_PATH + "/session"
NO_PROMPT = "/"

SERVICE_IFACE = "org.freedesktop.Secret.Service"
COLLECTION_IFACE = "org.freedesktop.Secret.Collection"
ITEM_IFACE = "org.freedesktop.Secret.Item"
SESSION_IFACE = "org.freedesktop.Secret.Session"
PROPERTIES_IFACE = "org.freedesktop.DBus.Properties"
IS_LOCKED = "org.freedesktop.Secret.Error.IsLocked"
NO_SUCH_OBJECT = "org.freedesktop.Secret.Error.NoSuchObject"
NO_SESSION = "org.freedesktop.Secret.Error.NoSession"

PLAIN = "plain"
LABEL_KEY = ITEM_IFACE + ".Label"
ATTRIBUTES_KEY = ITEM_IFACE + ".Attributes"
COLLECTION_PATHS = (COLLECTION_PATH, ALIAS_PATH)


def die(message):
    print(f"secret_service: {message}", file=sys.stderr, flush=True)
    sys.exit(1)


def error(name, message):
    return dbus.exceptions.DBusException(message, name=name)


def now():
    return dbus.UInt64(GLib.get_real_time() // 1_000_000)


class Properties(dbus.service.Object):
    """The org.freedesktop.DBus.Properties interface, over `properties(interface)`."""

    def properties(self, interface):
        raise NotImplementedError

    def writable(self, interface):
        return {}

    def lookup(self, interface, name=None):
        props = self.properties(interface)
        if props is None or (name is not None and name not in props):
            raise error("org.freedesktop.DBus.Error.InvalidArgs",
                        f"no property {interface}.{name}")
        return props

    @dbus.service.method(PROPERTIES_IFACE, in_signature="ss", out_signature="v")
    def Get(self, interface, name):
        return self.lookup(interface, name)[name]

    @dbus.service.method(PROPERTIES_IFACE, in_signature="s", out_signature="a{sv}")
    def GetAll(self, interface):
        return dbus.Dictionary(self.lookup(interface), signature="sv")

    @dbus.service.method(PROPERTIES_IFACE, in_signature="ssv", out_signature="")
    def Set(self, interface, name, value):
        self.lookup(interface, name)
        setter = self.writable(interface).get(name)
        if setter is None:
            raise error("org.freedesktop.DBus.Error.PropertyReadOnly", f"{name} is read-only")
        setter(value)

    @dbus.service.signal(PROPERTIES_IFACE, signature="sa{sv}as")
    def PropertiesChanged(self, interface, changed, invalidated):
        pass

    def changed(self, interface, *names):
        props = self.properties(interface)
        self.PropertiesChanged(interface,
                               dbus.Dictionary({n: props[n] for n in names}, signature="sv"),
                               dbus.Array([], signature="s"))


class Item(Properties):
    def __init__(self, bus, store, number, label, attributes, value, content_type):
        self.store = store
        self.item_path = f"{COLLECTION_PATH}/{number}"
        self.label = label
        self.attributes = dict(attributes)
        self.value = bytes(value)
        self.content_type = content_type
        self.created = self.modified = now()
        super().__init__(bus, self.item_path)

    def properties(self, interface):
        if interface != ITEM_IFACE:
            return None
        return {
            "Locked": dbus.Boolean(self.store.locked),
            "Attributes": dbus.Dictionary(self.attributes, signature="ss"),
            "Label": dbus.String(self.label),
            "Created": self.created,
            "Modified": self.modified,
        }

    def writable(self, interface):
        return {"Label": self.set_label, "Attributes": self.set_attributes}

    def set_label(self, label):
        self.store.require_unlocked()
        self.label = str(label)
        self.touch("Label")

    def set_attributes(self, attributes):
        self.store.require_unlocked()
        self.attributes = {str(k): str(v) for k, v in attributes.items()}
        self.touch("Attributes")

    def touch(self, *names):
        self.modified = now()
        self.changed(ITEM_IFACE, "Modified", *names)

    def matches(self, query):
        return all(self.attributes.get(k) == v for k, v in query.items())

    def secret(self, session):
        return dbus.Struct(
            (dbus.ObjectPath(session), dbus.Array([], signature="y"),
             dbus.Array(self.value, signature="y"), dbus.String(self.content_type)),
            signature="oayays")

    @dbus.service.method(ITEM_IFACE, in_signature="", out_signature="o")
    def Delete(self):
        self.store.remove(self)
        return dbus.ObjectPath(NO_PROMPT)

    @dbus.service.method(ITEM_IFACE, in_signature="o", out_signature="(oayays)")
    def GetSecret(self, session):
        self.store.require_unlocked()
        self.store.service.require_session(session)
        return self.secret(session)

    @dbus.service.method(ITEM_IFACE, in_signature="(oayays)", out_signature="")
    def SetSecret(self, secret):
        self.store.require_unlocked()
        self.store.service.require_session(secret[0])
        self.value = bytes(secret[2])
        self.content_type = str(secret[3])
        self.touch()


class Store:
    """What the one collection holds, behind each of its paths."""

    def __init__(self, bus, service):
        self.bus = bus
        self.service = service
        self.locked = False
        self.label = "Stand-in"
        self.created = self.modified = now()
        self.items = {}
        self.next_number = 1
        self.collections = [Collection(bus, self, path) for path in COLLECTION_PATHS]

    def require_unlocked(self):
        if self.locked:
            raise error(IS_LOCKED, "the collection is locked")

    def find(self, query):
        return [item for item in self.items.values() if item.matches(query)]

    def set_locked(self, locked):
        if self.locked == locked:
            return
        self.locked = locked
        for collection in self.collections:
            collection.changed(COLLECTION_IFACE, "Locked")
        for item in self.items.values():
            item.changed(ITEM_IFACE, "Locked")

    def create(self, label, attributes, value, content_type, replace):
        self.require_unlocked()
        if replace:
            for item in self.find(attributes):
                if item.attributes == attributes:
                    item.label, item.value, item.content_type = label, value, content_type
                    item.touch("Label")
                    for collection in self.collections:
                        collection.ItemChanged(dbus.ObjectPath(item.item_path))
                    return item
        item = Item(self.bus, self, self.next_number, label, attributes, value, content_type)
        self.next_number += 1
        self.items[item.item_path] = item
        for collection in self.collections:
            collection.ItemCreated(dbus.ObjectPath(item.item_path))
            collection.changed(COLLECTION_IFACE, "Items")
        return item

    def remove(self, item):
        del self.items[item.item_path]
        item.remove_from_connection()
        for collection in self.collections:
            collection.ItemDeleted(dbus.ObjectPath(item.item_path))
            collection.changed(COLLECTION_IFACE, "Items")


class Collection(Properties):
    def __init__(self, bus, store, path):
        self.store = store
        super().__init__(bus, path)

    def properties(self, interface):
        if interface != COLLECTION_IFACE:
            return None
        store = self.store
        return {
            "Items": dbus.Array([dbus.ObjectPath(p) for p in store.items], signature="o"),
            "Label": dbus.String(store.label),
            "Locked": dbus.Boolean(store.locked),
            "Created": store.created,
            "Modified": store.modified,
        }

    def writable(self, interface):
        return {"Label": self.set_label}

    def set_label(self, label):
        self.store.label = str(label)
        for collection in self.store.collections:
            collection.changed(COLLECTION_IFACE, "Label")

    @dbus.service.signal(COLLECTION_IFACE, signature="o")
    def ItemCreated(self, item):
        pass

    @dbus.service.signal(COLLECTION_IFACE, signature="o")
    def ItemDeleted(self, item):
        pass

    @dbus.service.signal(COLLECTION_IFACE, signature="o")
    def ItemChanged(self, item):
        pass

    @dbus.service.method(COLLECTION_IFACE, in_signature="a{ss}", out_signature="ao")
    def SearchItems(self, attributes):
        found = self.store.find(attributes)
        return dbus.Array([dbus.ObjectPath(i.item_path) for i in found], signature="o")

    @dbus.service.method(COLLECTION_IFACE, in_signature="a{sv}(oayays)b", out_signature="oo")
    def CreateItem(self, properties, secret, replace):
        self.store.require_unlocked()
        self.store.service.require_session(secret[0])
        item = self.store.create(
            label=str(properties.get(LABEL_KEY, "")),
            attributes={str(k): str(v) for k, v in properties.get(ATTRIBUTES_KEY, {}).items()},
            value=bytes(secret[2]),
            content_type=str(secret[3]),
            replace=bool(replace))
        return dbus.ObjectPath(item.item_path), dbus.ObjectPath(NO_PROMPT)


class Session(dbus.service.Object):
    @dbus.service.method(SESSION_IFACE, in_signature="", out_signature="")
    def Close(self):
        self.remove_from_connection()


class Service(Properties):
    def __init__(self, bus):
        super().__init__(bus, SERVICE_PATH)
        self.bus = bus
        self.sessions = {}
        self.next_session = 1
        self.store = Store(bus, self)

    def properties(self, interface):
        if interface != SERVICE_IFACE:
            return None
        return {"Collections": dbus.Array([dbus.ObjectPath(COLLECTION_PATH)], signature="o")}

    def require_session(self, path):
        if str(path) not in self.sessions:
            raise error(NO_SESSION, f"no session {path}")

    @dbus.service.method(SERVICE_IFACE, in_signature="sv", out_signature="vo")
    def OpenSession(self, algorithm, _input):
        if str(algorithm) != PLAIN:
            raise error("org.freedesktop.DBus.Error.NotSupported",
                        f"the {algorithm} algorithm is not supported; only {PLAIN}")
        path = f"{SESSION_PATH}/s{self.next_session}"
        self.next_session += 1
        self.sessions[path] = Session(self.bus, path)
        return dbus.String("", variant_level=1), dbus.ObjectPath(path)

    @dbus.service.method(SERVICE_IFACE, in_signature="a{ss}", out_signature="aoao")
    def SearchItems(self, attributes):
        found = [dbus.ObjectPath(i.item_path) for i in self.store.find(attributes)]
        unlocked, locked = ([], found) if self.store.locked else (found, [])
        return dbus.Array(unlocked, signature="o"), dbus.Array(locked, signature="o")

    @dbus.service.method(SERVICE_IFACE, in_signature="ao", out_signature="aoo")
    def Unlock(self, objects):
        # nothing here can ask for the password: a locked collection stays locked
        unlocked = [] if self.store.locked else [dbus.ObjectPath(p) for p in objects]
        return dbus.Array(unlocked, signature="o"), dbus.ObjectPath(NO_PROMPT)

    @dbus.service.method(SERVICE_IFACE, in_signature="ao", out_signature="aoo")
    def Lock(self, objects):
        locked = []
        for path in objects:
            if str(path) in COLLECTION_PATHS:
                self.store.set_locked(True)
                locked.append(dbus.ObjectPath(path))
        return dbus.Array(locked, signature="o"), dbus.ObjectPath(NO_PROMPT)

    @dbus.service.method(SERVICE_IFACE, in_signature="aoo", out_signature="a{o(oayays)}")
    def GetSecrets(self, items, session):
        self.require_session(session)
        self.store.require_unlocked()
        secrets = {}
        for path in items:
            item = self.store.items.get(str(path))
            if item is not None:
                secrets[dbus.ObjectPath(path)] = item.secret(session)
        return dbus.Dictionary(secrets, signature="o(oayays)")

    @dbus.service.method(SERVICE_IFACE, in_signature="s", out_signature="o")
    def ReadAlias(self, name):
        return dbus.ObjectPath(COLLECTION_PATH if str(name) == "default" else NO_PROMPT)

    @dbus.service.method(SERVICE_IFACE, in_signature="so", out_signature="")
    def SetAlias(self, name, collection):
        if str(name) != "default" or str(collection) not in COLLECTION_PATHS:
            raise error(NO_SUCH_OBJECT, "only the default alias, on the one collection")


def own_bus_address():
    address = os.environ.get("DBUS_SESSION_BUS_ADDRESS", "")
    if not address:
        die("DBUS_SESSION_BUS_ADDRESS is not set: a stand-in never lands on the user's bus")
    runtime = os.environ.get("XDG_RUNTIME_DIR", "")
    if runtime and address.split(",")[0] == f"unix:path={runtime}/bus":
        die("DBUS_SESSION_BUS_ADDRESS is the user's own bus")
    return address


def seed(store, spec):
    """`attribute=value[,attribute=value]...:secret` is one item, labelled by its attributes."""
    attributes_text, separator, secret = spec.partition(":")
    attributes = {}
    for pair in attributes_text.split(","):
        key, equals, value = pair.partition("=")
        if not key or not equals:
            die(f"--item {spec!r}: expected attribute=value[,attribute=value]...:secret")
        attributes[key] = value
    if not separator:
        die(f"--item {spec!r}: expected attribute=value[,attribute=value]...:secret")
    store.create(attributes_text, attributes, secret.encode(), "text/plain", True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--item", action="append", default=[], metavar="ATTRIBUTES:SECRET",
                        help="start with this item, e.g. application=a,account=b:the-secret")
    parser.add_argument("--locked", action="store_true",
                        help="lock the collection once the --item items are in")
    args = parser.parse_args()
    address = own_bus_address()
    dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    loop = GLib.MainLoop()
    bus.call_on_disconnection(lambda _connection: loop.quit())
    # the objects are exported before the name is owned, so nobody finds the name half served
    service = Service(bus)
    for spec in args.item:
        seed(service.store, spec)
    service.store.set_locked(args.locked)
    try:
        name = dbus.service.BusName(BUS_NAME, bus, do_not_queue=True)
    except dbus.exceptions.NameExistsException:
        die(f"{BUS_NAME} is already owned on {address}")
    for number in (signal.SIGTERM, signal.SIGINT):
        signal_add(GLib.PRIORITY_DEFAULT, number, lambda: loop.quit() or False)
    print("READY", flush=True)
    loop.run()
    # the daemon drops the name with the connection; releasing it needs the bus to answer,
    # which it may not once the run is being torn down
    sys.stdout.flush()
    os._exit(0)


if __name__ == "__main__":
    main()
