"""The stand-in Mac as both of its programs read it: the world file, and what the Mac's own
commands have changed in it.

mac.py draws this and bin/ssh answers from it. The world file is the scenario's alone. A window
raised, restored, closed or resized over ssh is kept in a state file beside it,
`<world>.state`, which `apply_state` lays over the world; README.md describes both.
"""

import base64
import fcntl
import hashlib
import json
import os
import re

STATE_SUFFIX = ".state"
LOG_PATH_SUFFIX = ".logpath"

# The menu bar as the Mac lists it: the Window Server's window over the main display's top.
MENUBAR_PT = 24
MENUBAR_LAYER = 24
MENUBAR_WINDOW_ID = 0xFFFFFFFF
MENUBAR_PID = 150
MENUBAR_APP = "Window Server"
MENUBAR_TITLE = "Menubar"

ID_LIMIT = 0xFFFFFFFF
PID_LIMIT = 0x7FFFFFFF
DEFAULT_UID = 501

# The icons the app-icon script draws: the sizes it takes, the alpha of the outermost ring of the
# icon's square, and the cells a colourless icon's pattern has to a side.
ICON_MAX_PIXELS = 1024
ICON_RING_ALPHA = 128
ICON_CELLS = 4
ICON_COLOR = re.compile(r"#[0-9a-fA-F]{6}")


def typed(mapping, key, kinds, default):
    kinds = kinds if isinstance(kinds, tuple) else (kinds,)
    value = mapping.get(key, default)
    if isinstance(value, bool) and bool not in kinds:
        raise ValueError(f"{key} must not be a boolean")
    if not isinstance(value, kinds):
        raise ValueError(f"{key} has the wrong type")
    return value


def whole(value):
    return int(value) if isinstance(value, float) and value.is_integer() else value


def file_signature(path):
    try:
        info = os.stat(path)
    except OSError:
        return None
    return (info.st_mtime_ns, info.st_size, info.st_ino)


def world_signature(world_path):
    """Changes whenever the world or its state does."""
    return (file_signature(world_path), file_signature(state_path(world_path)))


def read_world(world_path):
    """The world file's JSON; ValueError, with the sentence, when it cannot be read or is not
    JSON yet."""
    try:
        with open(world_path, encoding="utf-8") as handle:
            return json.load(handle)
    except OSError as error:
        raise ValueError(f"{world_path} cannot be read: {error}") from error
    except ValueError as error:
        raise ValueError(f"{world_path} is not JSON yet: {error}") from error


# The state file


def state_path(world_path):
    return world_path + STATE_SUFFIX


def read_state(world_path):
    state = {"raised": [], "closed": [], "restored": [], "sizes": {}, "front": None}
    try:
        with open(state_path(world_path), encoding="utf-8") as handle:
            stored = json.load(handle)
    except (OSError, ValueError):
        return state
    if isinstance(stored, dict):
        state.update({key: value for key, value in stored.items() if key in state})
    return state


def change_state(world_path, change):
    """Lets `change` edit the state and writes it back whole. Commands that run at once take
    turns."""
    path = state_path(world_path)
    with open(path + ".lock", "a", encoding="utf-8") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        state = read_state(world_path)
        change(state)
        scratch = f"{path}.{os.getpid()}"
        with open(scratch, "w", encoding="utf-8") as handle:
            json.dump(state, handle)
        os.replace(scratch, path)


def log_path_file(world_path):
    return world_path + LOG_PATH_SUFFIX


def apply_state(raw, state):
    """The world with the state over it: closed windows gone, resized ones at their new size,
    restored ones no longer minimized, raised ones first among the windows of their layer, and
    the app a raise named in front."""
    if not isinstance(raw, dict):
        return raw
    entries = []
    for entry in typed(raw, "windows", list, []):
        if not isinstance(entry, dict):
            raise ValueError("a window is not an object")
        if entry.get("id") not in state["closed"]:
            entries.append(dict(entry))
    for entry in entries:
        size = state["sizes"].get(str(entry.get("id")))
        if size:
            entry["width"], entry["height"] = size["width"], size["height"]
        if entry.get("id") in state["restored"]:
            entry["minimized"] = False
    for window_id in reversed(state["raised"]):
        raise_first_of_layer(entries, window_id)
    result = dict(raw)
    result["windows"] = entries
    if state["front"] is not None:
        result["front"] = state["front"]
    return result


def raise_first_of_layer(entries, window_id):
    index = next((i for i, entry in enumerate(entries) if entry.get("id") == window_id), None)
    if index is None:
        return
    target = entries.pop(index)
    layer = target.get("layer", 0)
    first = next((i for i, entry in enumerate(entries) if entry.get("layer", 0) == layer), len(entries))
    entries.insert(first, target)


# What the Mac answers


def window_entry(entry):
    if not isinstance(entry, dict):
        raise ValueError("a window is not an object")
    return {
        "id": bounded(entry, "id", ID_LIMIT),
        "pid": bounded(entry, "pid", PID_LIMIT),
        "app": typed(entry, "app", str, ""),
        "bundle": typed(entry, "bundle", str, ""),
        "title": typed(entry, "title", str, ""),
        "x": typed(entry, "x", (int, float), 0),
        "y": typed(entry, "y", (int, float), 0),
        "width": typed(entry, "width", (int, float), 0),
        "height": typed(entry, "height", (int, float), 0),
        "layer": typed(entry, "layer", int, 0),
        "resizable": typed(entry, "resizable", bool, True),
        "closable": typed(entry, "closable", bool, True),
        "minimized": typed(entry, "minimized", bool, False),
        "icon": icon_color(entry),
    }


def icon_color(entry):
    color = typed(entry, "icon", str, "")
    if color and not ICON_COLOR.fullmatch(color):
        raise ValueError("icon must be a colour as #rrggbb")
    return color


def bounded(entry, key, limit, default=0):
    value = typed(entry, key, int, default)
    if not 0 <= value <= limit:
        raise ValueError(f"{key} must be from 0 to {limit}")
    return value


def display_entry(entry):
    if not isinstance(entry, dict):
        raise ValueError("a display is not an object")
    display = {
        "id": typed(entry, "id", int, 0),
        "x": typed(entry, "x", (int, float), 0),
        "y": typed(entry, "y", (int, float), 0),
        "width": typed(entry, "width", (int, float), 0),
        "height": typed(entry, "height", (int, float), 0),
        "scale": typed(entry, "scale", (int, float), 1),
        "main": typed(entry, "main", bool, False),
    }
    if display["id"] < 1 or display["width"] <= 0 or display["height"] <= 0 or display["scale"] <= 0:
        raise ValueError("a display needs an id from 1, an area and a scale above 0")
    return display


def screen_display(raw):
    """The one display a world without `displays` has: its screen, in points."""
    screen = typed(raw, "screen", dict, {})
    scale = typed(screen, "scale", (int, float), 1)
    width = typed(screen, "width", int, 1280)
    height = typed(screen, "height", int, 800)
    if scale <= 0:
        raise ValueError("the scale must be positive")
    return {
        "id": 1,
        "x": 0,
        "y": 0,
        "width": whole(width / scale),
        "height": whole(height / scale),
        "scale": scale,
        "main": True,
    }


def world_displays(raw):
    if "displays" not in raw:
        return [screen_display(raw)]
    displays = [display_entry(entry) for entry in typed(raw, "displays", list, [])]
    if len({display["id"] for display in displays}) != len(displays):
        raise ValueError("a display id is listed twice")
    if displays and sum(display["main"] for display in displays) != 1:
        raise ValueError("exactly one display must be main")
    return displays


def world_windows(raw):
    """The windows as the Mac lists them, front to back."""
    windows = [window_entry(entry) for entry in typed(raw, "windows", list, [])]
    if len({window["id"] for window in windows}) != len(windows):
        raise ValueError("a window id is listed twice")
    return windows


def menubar_window(displays):
    main = next((display for display in displays if display["main"]), None)
    if main is None:
        return None
    return {
        "id": MENUBAR_WINDOW_ID,
        "pid": MENUBAR_PID,
        "app": MENUBAR_APP,
        "bundle": "",
        "title": MENUBAR_TITLE,
        "x": main["x"],
        "y": main["y"],
        "width": main["width"],
        "height": MENUBAR_PT,
        "layer": MENUBAR_LAYER,
    }


LINE_WINDOW_KEYS = ("id", "pid", "app", "bundle", "title", "x", "y", "width", "height", "layer")


def mac_list(raw):
    """What the Mac's window-list script reads in `raw`: its displays, its windows, the frontmost
    app's pid and whether the screen is locked. The on-screen windows come front to back, with
    `onscreen` true, then the minimized ones, with it false. A world with `menubar` set lists the
    menu bar's window, in front of the on-screen windows of lower layers."""
    displays = world_displays(raw)
    windows = world_windows(raw)
    shown = [window for window in windows if not window["minimized"]]
    away = [window for window in windows if window["minimized"]]
    bar = menubar_window(displays) if typed(raw, "menubar", bool, False) else None
    if bar is not None:
        index = next((i for i, w in enumerate(shown) if w["layer"] < MENUBAR_LAYER), len(shown))
        shown.insert(index, bar)
    front = raw.get("front")
    if front is None:
        front = next((w["pid"] for w in shown if w["layer"] == 0), 0)
    elif isinstance(front, bool) or not isinstance(front, int) or not 0 <= front <= PID_LIMIT:
        raise ValueError("front must be a process id")
    listed = [(window, True) for window in shown] + [(window, False) for window in away]
    return {
        "displays": displays,
        "windows": [
            {**{key: window[key] for key in LINE_WINDOW_KEYS}, "onscreen": onscreen}
            for window, onscreen in listed
        ],
        "front": front,
        "locked": typed(raw, "locked", bool, False),
    }


def ssh_settings(raw):
    ssh = typed(raw, "ssh", dict, {})
    text = ssh.get("window-list")
    if text is not None and not isinstance(text, str):
        raise ValueError("ssh.window-list must be text or null")
    lag = ssh.get("list-lag", 0)
    if isinstance(lag, bool) or not isinstance(lag, (int, float)) or not 0 <= lag <= 10:
        raise ValueError("ssh.list-lag must be a number of seconds from 0 to 10")
    return {
        "refuse": typed(ssh, "refuse", bool, False),
        "accessibility": typed(ssh, "accessibility", bool, True),
        "list-needs-sudo": typed(ssh, "list-needs-sudo", bool, False),
        "list-lag": lag,
        "window-list": text,
    }


# The app-icon script


def icon_refusal(reason):
    return {"ok": False, "reason": reason}


def icon_pixel(x, y, low, high, rgb, pattern):
    """The premultiplied RGBA of the icon's pixel at (x, y), whose square is [low, high) on both
    axes: transparent outside it, its outermost ring at ICON_RING_ALPHA, opaque inside."""
    if not (low <= x < high and low <= y < high):
        return bytes(4)
    if rgb is None:
        cell_x = (x - low) * ICON_CELLS // (high - low)
        cell_y = (y - low) * ICON_CELLS // (high - low)
        row = pattern[6 + cell_y]
        rgb = pattern[0:3] if row >> cell_x & 1 else pattern[3:6]
    ring = x in (low, high - 1) or y in (low, high - 1)
    alpha = ICON_RING_ALPHA if ring else 255
    return bytes((channel * alpha // 255 for channel in rgb)) + bytes((alpha,))


def icon_rgba(size, color, seed):
    """An icon of size x size pixels as premultiplied RGBA bytes: the square from size // 8 in
    from each edge, all of `color` ('#rrggbb') when there is one, else a grid of ICON_CELLS x
    ICON_CELLS cells of two colours and the cells' choice between them, all taken from the
    SHA-256 of `seed`: its bytes 0 to 2 are the first colour, 3 to 5 the second, and bit x of byte
    6 + y says the cell in column x and row y is the first."""
    margin = size // 8
    rgb = tuple(int(color[i : i + 2], 16) for i in (1, 3, 5)) if color else None
    pattern = hashlib.sha256(seed.encode("utf-8")).digest()
    rows = []
    for y in range(size):
        rows.append(b"".join(icon_pixel(x, y, margin, size - margin, rgb, pattern) for x in range(size)))
    return b"".join(rows)


def icon_sizes(arguments):
    sizes = []
    for argument in arguments:
        if not re.fullmatch(r"[0-9]+", argument) or not 1 <= int(argument) <= ICON_MAX_PIXELS:
            return None
        sizes.append(int(argument))
    return sizes if sizes else None


def app_icon_answer(raw, arguments):
    """What the app-icon script prints for `arguments` (`bundle <identifier>` or `pid <number>`,
    then each size in pixels): the icons of the app the world's windows name, or why there are
    none. A bundle identifier no window has is an app that is not on screen, and has an icon all
    the same; a pid no window has is no app."""
    sizes = icon_sizes(arguments[2:])
    if sizes is None:
        return icon_refusal(f"the sizes wanted are whole numbers of pixels from 1 to {ICON_MAX_PIXELS}")
    kind, value = arguments[0], arguments[1]
    windows = world_windows(raw)
    if kind == "bundle":
        owned = [w for w in windows if w["bundle"] == value]
        if not value:
            return icon_refusal("no app has the bundle identifier ")
        seed = f"bundle:{value}"
    elif kind == "pid":
        owned = [w for w in windows if re.fullmatch(r"[0-9]+", value) and w["pid"] == int(value)]
        if not owned:
            return icon_refusal(f"no app runs as pid {value}")
        seed = f"bundle:{owned[0]['bundle']}" if owned[0]["bundle"] else f"name:{owned[0]['app']}"
    else:
        return icon_refusal(f"{kind} is neither bundle nor pid")
    color = next((w["icon"] for w in owned if w["icon"]), "")
    icons = [
        {"size": size, "rgba": base64.b64encode(icon_rgba(size, color, seed)).decode("ascii")}
        for size in sizes
    ]
    return {"ok": True, "icons": icons}


def account(raw):
    """The Mac's login account as a command sees it: its uid and the password sudo takes."""
    return bounded(raw, "uid", ID_LIMIT, DEFAULT_UID), typed(raw, "password", str, "")


def check(raw):
    """Raises ValueError when what the Mac answers cannot be made from `raw`."""
    if isinstance(raw, dict):
        mac_list(raw)
        ssh_settings(raw)
        account(raw)
