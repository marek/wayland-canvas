"""MPRIS player stand-in for the bar scenario (session bus).

One music player, org.mpris.MediaPlayer2.standin, that can be controlled and
starts paused. Quickshell's Mpris service lists it; every transport call the
media keys make is appended, one word a line, to mpris.log in the run's
scratch folder ($CANVAS_BAR_DIR; a fresh log per start), and the transport calls
flip PlaybackStatus so the shell sees the player play. Quickshell's
togglePlaying calls Play on a paused player and Pause on a playing one.
"""

import os

import dbus

BUS_NAME = "org.mpris.MediaPlayer2.standin"
MAIN_OBJ = "/org/mpris/MediaPlayer2"
MAIN_IFACE = "org.mpris.MediaPlayer2.Player"
SYSTEM_BUS = False

ROOT_IFACE = "org.mpris.MediaPlayer2"


def record(name):
    return (
        "import os; "
        'open(os.path.join(os.environ.get("CANVAS_BAR_DIR", "."), "mpris.log"), "a")'
        f'.write("{name}\\n")'
    )


def status_to(value):
    return f'self.Set("{MAIN_IFACE}", "PlaybackStatus", "{value}")'


def load(mock, parameters):
    open(os.path.join(os.environ.get("CANVAS_BAR_DIR", "."), "mpris.log"), "w").close()
    mock.AddMethods(
        ROOT_IFACE,
        [
            ("Raise", "", "", ""),
            ("Quit", "", "", ""),
        ],
    )
    mock.AddMethods(
        MAIN_IFACE,
        [
            (
                "PlayPause",
                "",
                "",
                record("PlayPause")
                + f'; self.Set("{MAIN_IFACE}", "PlaybackStatus", '
                + f'"Paused" if self.props["{MAIN_IFACE}"]["PlaybackStatus"] == "Playing" '
                + 'else "Playing")',
            ),
            ("Play", "", "", record("Play") + "; " + status_to("Playing")),
            ("Pause", "", "", record("Pause") + "; " + status_to("Paused")),
            ("Stop", "", "", record("Stop") + "; " + status_to("Stopped")),
            ("Next", "", "", record("Next")),
            ("Previous", "", "", record("Previous")),
            ("Seek", "x", "", ""),
            ("SetPosition", "ox", "", ""),
            ("OpenUri", "s", "", ""),
        ],
    )
    mock.AddProperties(
        ROOT_IFACE,
        dbus.Dictionary(
            {
                "CanQuit": False,
                "CanRaise": False,
                "HasTrackList": False,
                "Identity": "Stand-in player",
                "SupportedUriSchemes": dbus.Array([], signature="s"),
                "SupportedMimeTypes": dbus.Array([], signature="s"),
            },
            signature="sv",
        ),
    )
    mock.AddProperties(
        MAIN_IFACE,
        dbus.Dictionary(
            {
                "PlaybackStatus": "Paused",
                "Rate": dbus.Double(1.0),
                "MinimumRate": dbus.Double(1.0),
                "MaximumRate": dbus.Double(1.0),
                "Volume": dbus.Double(1.0),
                "Position": dbus.Int64(0),
                "Metadata": dbus.Dictionary(
                    {
                        "mpris:trackid": dbus.ObjectPath("/standin/track/1"),
                        "xesam:title": "Stand-in track",
                    },
                    signature="sv",
                ),
                "CanGoNext": True,
                "CanGoPrevious": True,
                "CanPlay": True,
                "CanPause": True,
                "CanSeek": False,
                "CanControl": True,
            },
            signature="sv",
        ),
    )
