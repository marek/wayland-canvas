#!/usr/bin/env python3
"""A notification server stand-in for the remote desktop scenarios, on a private session bus only.

Run by the system python (dbus-python and PyGObject) after the scenario's session bus is up:

    notifications.py

It owns org.freedesktop.Notifications and answers Notify with an id of its own (1, 2, ...). Each
notification is printed on stdout as one line, flushed at once:

    NOTIFY <app name> | <summary> | <body>

and nothing else is kept. Prints READY once the name is owned. Exits when the bus goes away or
on SIGTERM. Refuses to start unless DBUS_SESSION_BUS_ADDRESS is set to a bus other than the
user's own.
"""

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

BUS_NAME = "org.freedesktop.Notifications"
OBJECT_PATH = "/org/freedesktop/Notifications"


def die(message):
    print(f"notifications: {message}", file=sys.stderr, flush=True)
    sys.exit(1)


def own_bus_address():
    address = os.environ.get("DBUS_SESSION_BUS_ADDRESS", "")
    if not address:
        die("DBUS_SESSION_BUS_ADDRESS is not set: a stand-in never lands on the user's bus")
    runtime = os.environ.get("XDG_RUNTIME_DIR", "")
    if runtime and address.split(",")[0] == f"unix:path={runtime}/bus":
        die("DBUS_SESSION_BUS_ADDRESS is the user's own bus")
    return address


class Server(dbus.service.Object):
    def __init__(self, bus):
        super().__init__(bus, OBJECT_PATH)
        self.last_id = 0

    @dbus.service.method(BUS_NAME, in_signature="susssasa{sv}i", out_signature="u")
    def Notify(self, app_name, replaces_id, icon, summary, body, actions, hints, timeout):
        self.last_id += 1
        print(f"NOTIFY {app_name} | {summary} | {body}", flush=True)
        return dbus.UInt32(self.last_id)

    @dbus.service.method(BUS_NAME, in_signature="u", out_signature="")
    def CloseNotification(self, notification_id):
        pass

    @dbus.service.method(BUS_NAME, in_signature="", out_signature="as")
    def GetCapabilities(self):
        return dbus.Array(["body"], signature="s")

    @dbus.service.method(BUS_NAME, in_signature="", out_signature="ssss")
    def GetServerInformation(self):
        return ("notification stand-in", "wayland-canvas", "1", "1.2")


def main():
    address = own_bus_address()
    dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    loop = GLib.MainLoop()
    bus.call_on_disconnection(lambda _connection: loop.quit())
    server = Server(bus)
    try:
        name = dbus.service.BusName(BUS_NAME, bus, do_not_queue=True)
    except dbus.exceptions.NameExistsException:
        die(f"{BUS_NAME} is already owned on {address}")
    for number in (signal.SIGTERM, signal.SIGINT):
        signal_add(GLib.PRIORITY_DEFAULT, number, lambda: loop.quit() or False)
    print("READY", flush=True)
    loop.run()
    sys.stdout.flush()
    os._exit(0)


if __name__ == "__main__":
    main()
