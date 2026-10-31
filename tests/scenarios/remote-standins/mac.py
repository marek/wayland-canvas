#!/usr/bin/python3
"""The stand-in Mac: Screen Sharing's RFB server over a drawn screen.

    mac.py --world <world.json> --port-file <path> --log <input.jsonl>

README.md describes the world file, the picture and the log.
"""

import argparse
import asyncio
import hashlib
import itertools
import json
import os
import random
import signal
import struct
import sys
import traceback
import zlib
from array import array
from dataclasses import dataclass

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

# the folder these programs share is the repository's: no bytecode is left in it
sys.dont_write_bytecode = True
import mac_world  # noqa: E402
from mac_world import MENUBAR_PT, typed  # noqa: E402

GREETING = b"RFB 003.889\n"
ACCEPTED_VERSIONS = (b"RFB 003.008\n", GREETING)
SECURITY_TYPES = bytes([30, 33, 36, 35])
APPLE_LOGIN = 30
# the login's credential block is two of these: the user name at 0, the password at 64
CREDENTIAL_BYTES = 64
DESKTOP_NAME = "Stand-in Mac"


@dataclass(frozen=True)
class DhGroup:
    prime: int
    generator: int

    @property
    def key_bytes(self):
        return (self.prime.bit_length() + 7) // 8


# The groups a world names by the bits of its prime (`dh-group`). Screen Sharing's is the second
# Oakley group (RFC 2409), a 1024-bit safe prime with generator 2. The other is RFC 3526's group
# 16, a 4096-bit safe prime, here with generator 5: the longest key the client takes.
DH_GROUPS = {
    1024: DhGroup(
        int(
            "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD1"
            "29024E088A67CC74020BBEA63B139B22514A08798E3404DD"
            "EF9519B3CD3A431B302B0A6DF25F14374FE1356D6D51C245"
            "E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED"
            "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE65381"
            "FFFFFFFFFFFFFFFF",
            16,
        ),
        2,
    ),
    4096: DhGroup(
        int(
            "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74"
            "020BBEA63B139B22514A08798E3404DDEF9519B3CD3A431B302B0A6DF25F1437"
            "4FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED"
            "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE45B3DC2007CB8A163BF05"
            "98DA48361C55D39A69163FA8FD24CF5F83655D23DCA3AD961C62F356208552BB"
            "9ED529077096966D670C354E4ABC9804F1746C08CA18217C32905E462E36CE3B"
            "E39E772C180E86039B2783A2EC07A28FB5C55DF06F4C52C9DE2BCBF695581718"
            "3995497CEA956AE515D2261898FA051015728E5A8AAAC42DAD33170D04507A33"
            "A85521ABDF1CBA64ECFB850458DBEF0A8AEA71575D060C7DB3970F85A6E1E4C7"
            "ABF5AE8CDB0933D71E8C94E04A25619DCEE3D2261AD2EE6BF12FFA06D98A0864"
            "D87602733EC86A64521F2B18177B200CBBE117577A615D6C770988C0BAD946E2"
            "08E24FA074E5AB3143DB5BFCE0FD108E4B82D120A92108011A723C12A787E6D7"
            "88719A10BDBA5B2699C327186AF4E23C1A946834B6150BDA2583E9CA2AD44CE8"
            "DBBBC2DB04DE8EF92E8EFC141FBECAA6287C59474E6BC05D99B2964FA090C3A2"
            "233BA186515BE7ED1F612970CEE2D7AFB81BDD762170481CD0069127D5B05AA9"
            "93B4EA988D8FDDC186FFB7DC90A6C08F4DF435C934063199FFFFFFFFFFFFFFFF",
            16,
        ),
        5,
    ),
}
DEFAULT_DH_GROUP = 1024

ENCODING_RAW = 0
ENCODING_COPY_RECT = 1
ENCODING_ZLIB = 6
ENCODING_ZRLE = 16
ENCODING_CURSOR = -239
ENCODING_DESKTOP_SIZE = -223
OVERRIDE_ENCODINGS = {"raw": ENCODING_RAW, "zlib": ENCODING_ZLIB, "zrle": ENCODING_ZRLE}

MESSAGE_FRAMEBUFFER_UPDATE = 0
MESSAGE_SERVER_CUT_TEXT = 3
MAX_CUT_TEXT = 16 * 1024 * 1024

TILE = 64
ROW_GAP = 16
WORLD_POLL = 0.05

BACKGROUND = 0x20303F
MENUBAR_FILL = 0xECECEC
MENUBAR_EDGE = 0xB0B0B0
MENU_ITEM = 0x3C3C3C
MENU_ITEM_X_PT, MENU_ITEM_STEP_PT, MENU_ITEM_WIDTH_PT = 10, 60, 44
MENU_ITEM_TOP_PT, MENU_ITEM_BOTTOM_PT, MENU_ITEMS = 8, 16, 5
BORDER_PT = 2
TITLE_PT = 20
STRIPE_PT = 8
CHECKER_PT = 2
STRIPE_COLORS = 24
STRIPE_WIDTH = 6
NOISE_MULTIPLIER = 2654435761

CURSOR_ART = [
    "X           ",
    "XX          ",
    "X.X         ",
    "X..X        ",
    "X...X       ",
    "X....X      ",
    "X.....X     ",
    "X......X    ",
    "X.......X   ",
    "X........X  ",
    "X.....XXXXX ",
    "X..X..X     ",
    "X.X X..X    ",
    "XX  X..X    ",
    "X    X..X   ",
    "     X..X   ",
    "      X..X  ",
    "      X..X  ",
    "       XX   ",
]


class ProtocolError(Exception):
    pass


class Hangup(Exception):
    pass


def say(message):
    print(f"mac.py: {message}", file=sys.stderr, flush=True)


@dataclass(frozen=True)
class Window:
    id: int
    x: float
    y: float
    width: float
    height: float
    color: int


@dataclass(frozen=True)
class World:
    user: str
    password: str
    refuse_login: bool
    width: int
    height: int
    scale: float
    menubar: bool
    windows: tuple
    cut_text: str | None
    drop: bool
    encoding: str | None
    dh_group: int


def parse_color(text):
    if not isinstance(text, str) or len(text) != 7 or text[0] != "#":
        raise ValueError(f"colour {text!r} is not #rrggbb")
    return int(text[1:], 16)


def parse_world(raw):
    if not isinstance(raw, dict):
        raise ValueError("the world is not a JSON object")
    screen = typed(raw, "screen", dict, {})
    width = typed(screen, "width", int, 1280)
    height = typed(screen, "height", int, 800)
    if not (0 < width < 65536 and 0 < height < 65536):
        raise ValueError("the screen size is out of range")
    scale = typed(screen, "scale", (int, float), 1)
    if scale <= 0:
        raise ValueError("the scale must be positive")
    windows = []
    for entry in typed(raw, "windows", list, []):
        if not isinstance(entry, dict):
            raise ValueError("a window is not an object")
        window = Window(
            typed(entry, "id", int, 0),
            typed(entry, "x", (int, float), 0),
            typed(entry, "y", (int, float), 0),
            typed(entry, "width", (int, float), 0),
            typed(entry, "height", (int, float), 0),
            parse_color(entry.get("color", "#808080")),
        )
        # a minimized window is in the Dock, not on the screen
        if not typed(entry, "minimized", bool, False):
            windows.append(window)
    cut_text = raw.get("cut-text")
    if cut_text is not None and not isinstance(cut_text, str):
        raise ValueError("cut-text must be text or null")
    encoding = raw.get("encoding")
    if encoding is not None and encoding not in OVERRIDE_ENCODINGS:
        raise ValueError(f"encoding must be one of {sorted(OVERRIDE_ENCODINGS)}")
    dh_group = typed(raw, "dh-group", int, DEFAULT_DH_GROUP)
    if dh_group not in DH_GROUPS:
        raise ValueError(f"dh-group must be one of {sorted(DH_GROUPS)}")
    return World(
        typed(raw, "user", str, ""),
        typed(raw, "password", str, ""),
        typed(raw, "refuse-login", bool, False),
        width,
        height,
        scale,
        typed(raw, "menubar", bool, False),
        tuple(windows),
        cut_text,
        typed(raw, "drop", bool, False),
        encoding,
        dh_group,
    )


def load_world(path):
    raw = mac_world.read_world(path)
    state = mac_world.read_state(path)
    applied = mac_world.apply_state(raw, state)
    world = parse_world(applied)
    mac_world.check(applied)
    return world


# The picture


@dataclass
class Canvas:
    world: World
    width: int
    height: int
    pixels: bytearray  # row-major, 4 bytes a pixel: 0x00RRGGBB in the host's byte order


def pack_color(color):
    return color.to_bytes(4, sys.byteorder)


def window_box(world, window):
    scale = world.scale
    return (
        round(window.x * scale),
        round(window.y * scale),
        round((window.x + window.width) * scale),
        round((window.y + window.height) * scale),
    )


def fill_rect(pixels, width, height, box, color):
    x0, y0 = max(box[0], 0), max(box[1], 0)
    x1, y1 = min(box[2], width), min(box[3], height)
    if x0 >= x1 or y0 >= y1:
        return
    span = pack_color(color) * (x1 - x0)
    for y in range(y0, y1):
        start = (y * width + x0) * 4
        pixels[start : start + len(span)] = span


def checker_rect(pixels, width, height, box, first, second, square):
    # the phase belongs to the box's own corner, so a clipped box keeps its pattern
    x0, y0 = max(box[0], 0), max(box[1], 0)
    x1, y1 = min(box[2], width), min(box[3], height)
    if x0 >= x1 or y0 >= y1:
        return
    spans = []
    for parity in (0, 1):
        colors = (first, second) if parity == 0 else (second, first)
        spans.append(
            b"".join(
                pack_color(colors[((x - box[0]) // square) % 2]) for x in range(x0, x1)
            )
        )
    for y in range(y0, y1):
        span = spans[((y - box[1]) // square) % 2]
        start = (y * width + x0) * 4
        pixels[start : start + len(span)] = span


def luminance(color):
    return (299 * (color >> 16 & 255) + 587 * (color >> 8 & 255) + 114 * (color & 255)) // 1000


def shade(color, numerator, denominator):
    channels = [(color >> shift & 255) for shift in (16, 8, 0)]
    scaled = [c * numerator // denominator for c in channels]
    return scaled[0] << 16 | scaled[1] << 8 | scaled[2]


def tint(color, numerator, denominator):
    channels = [(color >> shift & 255) for shift in (16, 8, 0)]
    mixed = [c + (255 - c) * numerator // denominator for c in channels]
    return mixed[0] << 16 | mixed[1] << 8 | mixed[2]


def noise_color(x, y):
    h = ((x * 73856093) ^ (y * 19349663)) & 0xFFFFFFFF
    h = (h * NOISE_MULTIPLIER) & 0xFFFFFFFF
    h ^= h >> 15
    return h & 0xFFFFFF


def stripe_color(index):
    return (40 + index * 9) << 16 | (200 - index * 7) << 8 | (90 + (index * 13) % 120)


def draw_wallpaper(width, height):
    pixels = bytearray(pack_color(BACKGROUND) * (width * height))
    top = height - height // 4
    third = width // 3
    if top >= height or third == 0:
        return pixels
    rows = height - top
    reds = [(32 + x * 160 // third) << 16 for x in range(third)]
    stripes = array(
        "I", [stripe_color((x // STRIPE_WIDTH) % STRIPE_COLORS) for x in range(third)]
    ).tobytes()
    for y in range(top, height):
        green = (64 + (y - top) * 96 // rows) << 8 | 0x80
        row = array("I", [red | green for red in reds]).tobytes()
        row += stripes
        row += array("I", [noise_color(x, y) for x in range(2 * third, width)]).tobytes()
        start = (y * width + 0) * 4
        pixels[start : start + len(row)] = row
    return pixels


def draw_window(pixels, width, height, world, window):
    box = window_box(world, window)
    scale = world.scale
    border = max(1, round(BORDER_PT * scale))
    inner = (box[0] + border, box[1] + border, box[2] - border, box[3] - border)
    title = (inner[0], inner[1], inner[2], min(inner[1] + round(TITLE_PT * scale), inner[3]))
    body = (inner[0], title[3], inner[2], inner[3])
    stripe_x = body[0] + (body[2] - body[0]) // 4
    stripe = (stripe_x, body[1], min(stripe_x + round(STRIPE_PT * scale), body[2]), body[3])
    ink = 0xFFFFFF if luminance(window.color) < 128 else 0x000000
    fill_rect(pixels, width, height, box, shade(window.color, 3, 5))
    fill_rect(pixels, width, height, title, tint(window.color, 2, 5))
    fill_rect(pixels, width, height, body, window.color)
    checker_rect(
        pixels, width, height, stripe, ink, window.color, max(1, round(CHECKER_PT * scale))
    )


def draw_menubar(pixels, width, height, scale):
    bar = round(MENUBAR_PT * scale)
    edge = max(1, round(scale))
    fill_rect(pixels, width, height, (0, 0, width, bar), MENUBAR_FILL)
    fill_rect(pixels, width, height, (0, bar - edge, width, bar), MENUBAR_EDGE)
    for item in range(MENU_ITEMS):
        left = MENU_ITEM_X_PT + item * MENU_ITEM_STEP_PT
        box = (
            round(left * scale),
            round(MENU_ITEM_TOP_PT * scale),
            round((left + MENU_ITEM_WIDTH_PT) * scale),
            round(MENU_ITEM_BOTTOM_PT * scale),
        )
        fill_rect(pixels, width, height, box, MENU_ITEM)


class Painter:
    def __init__(self):
        self.wallpapers = {}

    def render(self, world):
        size = (world.width, world.height)
        if size not in self.wallpapers:
            self.wallpapers[size] = bytes(draw_wallpaper(*size))
        pixels = bytearray(self.wallpapers[size])
        for window in reversed(world.windows):
            draw_window(pixels, world.width, world.height, world, window)
        if world.menubar:
            draw_menubar(pixels, world.width, world.height, world.scale)
        return Canvas(world, world.width, world.height, pixels)


def fit(canvas, width, height):
    # a client that cannot be told of a new size keeps the one it has: cropped or padded
    pixels = bytearray(width * height * 4)
    columns = min(width, canvas.width) * 4
    for y in range(min(height, canvas.height)):
        pixels[y * width * 4 : y * width * 4 + columns] = canvas.pixels[
            y * canvas.width * 4 : y * canvas.width * 4 + columns
        ]
    return pixels


# Pixel formats


class PixelFormat:
    def __init__(self, bpp, depth, big_endian, maxima, shifts):
        if bpp not in (8, 16, 32):
            raise ProtocolError(f"{bpp} bits a pixel is not an RFB format")
        for maximum in maxima:
            if maximum == 0 or maximum & (maximum + 1):
                raise ProtocolError("a colour maximum is not 2^n - 1")
        mask = 0
        for maximum, shift in zip(maxima, shifts):
            if (maximum << shift) >> bpp:
                raise ProtocolError("a colour does not fit its pixel")
            mask |= maximum << shift
        self.bpp, self.depth, self.big_endian = bpp, depth, big_endian
        self.maxima, self.shifts = maxima, shifts
        self.order = "big" if big_endian else "little"
        self.size = bpp // 8
        self.typecode = {8: "B", 16: "H", 32: "I"}[bpp]
        self.cpixel_part = None
        if bpp == 32 and depth <= 24:
            if mask < 1 << 24:
                self.cpixel_part = "low"
            elif mask & 0xFF == 0:
                self.cpixel_part = "high"
        self.cpixel_size = 3 if self.cpixel_part else self.size
        self.values = {}
        self.cpixels = {}

    @classmethod
    def parse(cls, data):
        bpp, depth, big, true_color, rmax, gmax, bmax, rs, gs, bs = struct.unpack(
            ">BBBBHHHBBB3x", data
        )
        if not true_color:
            raise ProtocolError("a colour-map pixel format is not served")
        return cls(bpp, depth, bool(big), (rmax, gmax, bmax), (rs, gs, bs))

    def pack(self):
        return struct.pack(
            ">BBBBHHHBBB3x", self.bpp, self.depth, self.big_endian, 1, *self.maxima, *self.shifts
        )

    def value(self, color):
        cached = self.values.get(color)
        if cached is not None:
            return cached
        value = 0
        for channel, maximum, shift in zip((16, 8, 0), self.maxima, self.shifts):
            value |= ((color >> channel & 255) * maximum + 127) // 255 << shift
        self.values[color] = value
        return value

    def raw(self, color):
        return self.value(color).to_bytes(self.size, self.order)

    def cpixel(self, color):
        cached = self.cpixels.get(color)
        if cached is not None:
            return cached
        data = self.raw(color)
        if self.cpixel_part == "low":
            data = data[1:] if self.big_endian else data[:3]
        elif self.cpixel_part == "high":
            data = data[:3] if self.big_endian else data[1:]
        self.cpixels[color] = data
        return data

    def wire(self, pixels, stride, x, y, width, height):
        # the rectangle as the client's raw pixels
        ints = memoryview(pixels).cast("I")
        rows = [ints[(y + r) * stride + x : (y + r) * stride + x + width] for r in range(height)]
        colors = set()
        for row in rows:
            colors.update(row)
        table = {color: self.value(color) for color in colors}
        out = array(self.typecode)
        for row in rows:
            out.extend(map(table.__getitem__, row))
        if self.big_endian != (sys.byteorder == "big") and self.size > 1:
            out.byteswap()
        return out.tobytes()


SERVER_FORMAT = PixelFormat(32, 24, True, (255, 255, 255), (16, 8, 0))


# Encoders


def run_length_bytes(length):
    return (length - 1) // 255 + 1


def run_length(length):
    return b"\xff" * ((length - 1) // 255) + bytes([(length - 1) % 255])


def pack_indices(rows, index, bits):
    out = bytearray()
    per_byte = 8 // bits
    for row in rows:
        indices = [index[color] for color in row]
        for start in range(0, len(indices), per_byte):
            chunk = indices[start : start + per_byte]
            byte = 0
            for slot in range(per_byte):
                byte = byte << bits | (chunk[slot] if slot < len(chunk) else 0)
            out.append(byte)
    return out


def encode_tile(pixels, ints, stride, x, y, width, height, fmt):
    cp = fmt.cpixel_size
    raw_rows = [pixels[((y + r) * stride + x) * 4 : ((y + r) * stride + x + width) * 4] for r in range(height)]
    solid = raw_rows[0][:4] * width
    if all(row == solid for row in raw_rows):
        return b"\x01" + fmt.cpixel(int.from_bytes(raw_rows[0][:4], sys.byteorder))
    rows = [ints[(y + r) * stride + x : (y + r) * stride + x + width] for r in range(height)]
    flat = []
    for row in rows:
        flat.extend(row)
    palette = list(dict.fromkeys(flat))
    runs = [(color, len(list(group))) for color, group in itertools.groupby(flat)]
    count = len(palette)
    sizes = {"raw": 1 + len(flat) * cp}
    if count <= 16:
        bits = 1 if count == 2 else 2 if count <= 4 else 4
        sizes["packed"] = 1 + count * cp + height * ((width * bits + 7) // 8)
    sizes["plain-rle"] = 1 + sum(cp + run_length_bytes(length) for _, length in runs)
    if count <= 127:
        sizes["palette-rle"] = 1 + count * cp + sum(
            1 if length == 1 else 1 + run_length_bytes(length) for _, length in runs
        )
    choice = min(
        ("packed", "palette-rle", "plain-rle", "raw"),
        key=lambda kind: sizes.get(kind, float("inf")),
    )
    index = {color: slot for slot, color in enumerate(palette)}
    out = bytearray()
    if choice == "raw":
        out.append(0)
        for color in flat:
            out += fmt.cpixel(color)
    elif choice == "packed":
        out.append(count)
        for color in palette:
            out += fmt.cpixel(color)
        out += pack_indices(rows, index, 1 if count == 2 else 2 if count <= 4 else 4)
    elif choice == "plain-rle":
        out.append(128)
        for color, length in runs:
            out += fmt.cpixel(color) + run_length(length)
    else:
        out.append(128 + count)
        for color in palette:
            out += fmt.cpixel(color)
        for color, length in runs:
            if length == 1:
                out.append(index[color])
            else:
                out.append(128 | index[color])
                out += run_length(length)
    return bytes(out)


def encode_zrle(pixels, stride, box, fmt):
    ints = memoryview(pixels).cast("I")
    out = bytearray()
    for ty in range(box[1], box[3], TILE):
        for tx in range(box[0], box[2], TILE):
            out += encode_tile(
                pixels, ints, stride, tx, ty,
                min(TILE, box[2] - tx), min(TILE, box[3] - ty), fmt,
            )
    return bytes(out)


def cursor_rect(fmt):
    height = len(CURSOR_ART)
    width = len(CURSOR_ART[0])
    colors = {"X": 0x000000, ".": 0xFFFFFF, " ": 0x000000}
    data = bytearray()
    mask = bytearray()
    for line in CURSOR_ART:
        for char in line:
            data += fmt.raw(colors[char])
        for start in range(0, width, 8):
            byte = 0
            for slot in range(8):
                opaque = start + slot < width and line[start + slot] != " "
                byte = byte << 1 | opaque
            mask.append(byte)
    header = struct.pack(">HHHHi", 0, 0, width, height, ENCODING_CURSOR)
    return header + bytes(data) + bytes(mask)


def changed_rects(old, new, width, region):
    # rows that differ, merged into bands, each cut to the columns that changed
    x0, y0, x1, y1 = region
    bits = (x1 - x0) * 32
    rows = []
    for y in range(y0, y1):
        start = (y * width + x0) * 4
        end = (y * width + x1) * 4
        delta = int.from_bytes(old[start:end], "big") ^ int.from_bytes(new[start:end], "big")
        if not delta:
            continue
        first = (bits - delta.bit_length()) // 32
        last = (bits - 1 - ((delta & -delta).bit_length() - 1)) // 32
        rows.append((y, first, last))
    bands = []
    for y, first, last in rows:
        if bands and y - bands[-1][1] <= ROW_GAP + 1:
            band = bands[-1]
            band[1] = y
            band[2] = min(band[2], first)
            band[3] = max(band[3], last)
        else:
            bands.append([y, y, first, last])
    return [(x0 + band[2], band[0], x0 + band[3] + 1, band[1] + 1) for band in bands]


def contains(outer, inner):
    return outer[0] <= inner[0] and outer[1] <= inner[1] and outer[2] >= inner[2] and outer[3] >= inner[3]


def overlaps(a, b):
    return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]


def intersection(*boxes):
    return (
        max(box[0] for box in boxes),
        max(box[1] for box in boxes),
        min(box[2] for box in boxes),
        min(box[3] for box in boxes),
    )


def is_empty(box):
    return box[0] >= box[2] or box[1] >= box[3]


# Apple's login


def apple_login(shared_secret, ciphertext):
    key = hashlib.md5(shared_secret, usedforsecurity=False).digest()
    decryptor = Cipher(algorithms.AES(key), modes.ECB()).decryptor()
    plain = decryptor.update(ciphertext) + decryptor.finalize()
    user = plain[:CREDENTIAL_BYTES].split(b"\0", 1)[0]
    password = plain[CREDENTIAL_BYTES:].split(b"\0", 1)[0]
    return user, password


# The server


class Connection:
    def __init__(self, hub, reader, writer, number):
        self.hub, self.reader, self.writer, self.number = hub, reader, writer, number
        self.format = SERVER_FORMAT
        self.encodings = []
        self.size = (hub.canvas.width, hub.canvas.height)
        self.mirror = None
        self.shown_world = None
        self.requests = []
        self.cursor_sent = False
        self.cut_seen = object()
        self.live = False
        self.wake = asyncio.Event()
        self.streams = {}

    def close(self):
        self.writer.close()

    async def read(self, count):
        return await self.reader.readexactly(count)

    async def run(self):
        await self.handshake()
        pump = asyncio.create_task(self.pump())
        try:
            await self.serve_messages()
        finally:
            pump.cancel()

    async def handshake(self):
        self.writer.write(GREETING)
        version = await self.read(12)
        if version not in ACCEPTED_VERSIONS:
            raise ProtocolError(f"the client answered {version!r}")
        self.writer.write(bytes([len(SECURITY_TYPES)]) + SECURITY_TYPES)
        chosen = (await self.read(1))[0]
        if chosen != APPLE_LOGIN:
            self.fail_login(b"Security type not supported by the stand-in")
            raise ProtocolError(f"the client chose security type {chosen}")
        if not await self.login():
            self.writer.write(struct.pack(">II", 1, 0))
            raise Hangup
        self.writer.write(struct.pack(">I", 0))
        await self.read(1)
        self.size = (self.hub.canvas.width, self.hub.canvas.height)
        width, height = self.size
        self.writer.write(
            struct.pack(">HH", width, height)
            + SERVER_FORMAT.pack()
            + struct.pack(">I", len(DESKTOP_NAME))
            + DESKTOP_NAME.encode()
        )
        say(f"connection {self.number}: logged in, {width}x{height}")

    def fail_login(self, reason):
        self.writer.write(struct.pack(">II", 1, len(reason)) + reason)

    async def login(self):
        group = DH_GROUPS[self.hub.world.dh_group]
        size = group.key_bytes
        private = random.SystemRandom().randrange(2, group.prime - 1)
        public = pow(group.generator, private, group.prime)
        self.writer.write(
            struct.pack(">HH", group.generator, size)
            + group.prime.to_bytes(size, "big")
            + public.to_bytes(size, "big")
        )
        ciphertext = await self.read(2 * CREDENTIAL_BYTES)
        client_public = int.from_bytes(await self.read(size), "big")
        if not 1 < client_public < group.prime - 1:
            return False
        secret = pow(client_public, private, group.prime).to_bytes(size, "big")
        user, password = apple_login(secret, ciphertext)
        world = self.hub.world
        if world.refuse_login:
            say(f"connection {self.number}: login refused by the world")
            return False
        if user != world.user.encode() or password != world.password.encode():
            say(f"connection {self.number}: login refused: wrong user or password")
            return False
        return True

    async def serve_messages(self):
        handlers = {
            0: self.set_pixel_format,
            2: self.set_encodings,
            3: self.update_request,
            4: self.key_event,
            5: self.pointer_event,
            6: self.client_cut_text,
        }
        while True:
            kind = (await self.read(1))[0]
            handler = handlers.get(kind)
            if handler is None:
                raise ProtocolError(f"unknown client message {kind}")
            await handler()

    async def set_pixel_format(self):
        data = await self.read(19)
        self.format = PixelFormat.parse(data[3:])

    async def set_encodings(self):
        (count,) = struct.unpack(">xH", await self.read(3))
        self.encodings = list(struct.unpack(f">{count}i", await self.read(4 * count)))
        if ENCODING_CURSOR not in self.encodings:
            self.cursor_sent = False
        say(f"connection {self.number}: encodings {self.encodings}")

    async def update_request(self):
        incremental, x, y, width, height = struct.unpack(">BHHHH", await self.read(9))
        box = intersection((x, y, x + width, y + height), (0, 0, *self.size))
        self.live = True
        request = (bool(incremental), box)
        if not is_empty(box) and request not in self.requests:
            self.requests.append(request)
        self.wake.set()

    async def key_event(self):
        down, key = struct.unpack(">BxxI", await self.read(7))
        self.hub.record({"type": "key", "keysym": key, "down": bool(down)})

    async def pointer_event(self):
        buttons, x, y = struct.unpack(">BHH", await self.read(5))
        self.hub.record({"type": "pointer", "x": x, "y": y, "buttons": buttons})

    async def client_cut_text(self):
        (length,) = struct.unpack(">xxxI", await self.read(7))
        if length > MAX_CUT_TEXT:
            raise ProtocolError("ClientCutText is too long")
        text = (await self.read(length)).decode("latin-1")
        self.hub.record({"type": "cut-text", "text": text})

    async def pump(self):
        try:
            while True:
                await self.wake.wait()
                self.wake.clear()
                self.send_cut_text()
                self.send_update()
                await self.writer.drain()
        except asyncio.CancelledError:
            raise
        except Exception:
            traceback.print_exc()
            self.close()

    def send_cut_text(self):
        text = self.hub.world.cut_text
        if not self.live or text == self.cut_seen:
            return
        self.cut_seen = text
        if text is None:
            return
        data = text.encode("latin-1", "replace")
        self.writer.write(struct.pack(">BxxxI", MESSAGE_SERVER_CUT_TEXT, len(data)) + data)

    def pick_encoding(self):
        override = OVERRIDE_ENCODINGS.get(self.hub.world.encoding)
        if override == ENCODING_RAW or override in self.encodings:
            return override
        for encoding in self.encodings:
            if encoding in (ENCODING_ZRLE, ENCODING_ZLIB, ENCODING_RAW):
                return encoding
        return ENCODING_RAW

    def deflate(self, name, data):
        stream = self.streams.get(name)
        if stream is None:
            stream = self.streams[name] = zlib.compressobj(6)
        packed = stream.compress(data) + stream.flush(zlib.Z_SYNC_FLUSH)
        return struct.pack(">I", len(packed)) + packed

    def encode_rect(self, view, width, box, encoding):
        x, y = box[0], box[1]
        w, h = box[2] - box[0], box[3] - box[1]
        header = struct.pack(">HHHHi", x, y, w, h, encoding)
        if encoding == ENCODING_ZRLE:
            return header + self.deflate("zrle", encode_zrle(view, width, box, self.format))
        pixels = self.format.wire(view, width, x, y, w, h)
        if encoding == ENCODING_ZLIB:
            return header + self.deflate("zlib", pixels)
        return header + pixels

    def find_copies(self, view, width, height, region):
        old, new = self.shown_world, self.hub.canvas.world
        if old is None:
            return []
        before = {window.id: window_box(old, window) for window in old.windows}
        chosen = []
        for window in new.windows:
            was = before.get(window.id)
            now = window_box(new, window)
            if was is None or was[:2] == now[:2]:
                continue
            if was[2] - was[0] != now[2] - now[0] or was[3] - was[1] != now[3] - now[1]:
                continue
            dx, dy = now[0] - was[0], now[1] - was[1]
            dst = intersection(now, (0, 0, width, height), region)
            if is_empty(dst):
                continue
            src = (dst[0] - dx, dst[1] - dy, dst[2] - dx, dst[3] - dy)
            if src[0] < 0 or src[1] < 0 or src[2] > width or src[3] > height:
                continue
            if any(overlaps(src, other_dst) for other_dst, _ in chosen):
                continue
            if not self.rows_match(view, width, src, dst):
                continue
            chosen.append((dst, src))
        return chosen

    def rows_match(self, view, width, src, dst):
        columns = (dst[2] - dst[0]) * 4
        for offset in range(dst[3] - dst[1]):
            there = ((src[1] + offset) * width + src[0]) * 4
            here = ((dst[1] + offset) * width + dst[0]) * 4
            if self.mirror[there : there + columns] != view[here : here + columns]:
                return False
        return True

    def take_rows(self, view, width, box):
        columns = (box[2] - box[0]) * 4
        for y in range(box[1], box[3]):
            start = (y * width + box[0]) * 4
            self.mirror[start : start + columns] = view[start : start + columns]

    def send_update(self):
        if not self.live or not self.requests:
            return
        canvas = self.hub.canvas
        rects = []
        if ENCODING_CURSOR in self.encodings and not self.cursor_sent:
            rects.append(cursor_rect(self.format))
            self.cursor_sent = True
        size = (canvas.width, canvas.height)
        if ENCODING_DESKTOP_SIZE in self.encodings and size != self.size:
            # the last rectangle of its update; the next one is the whole new picture
            self.size = size
            self.mirror = None
            self.shown_world = None
            rects.append(struct.pack(">HHHHi", 0, 0, *size, ENCODING_DESKTOP_SIZE))
            self.write_update(rects)
            return
        width, height = self.size
        view = canvas.pixels if size == self.size else fit(canvas, width, height)
        forced, copies, damage = self.plan(view, width, height)
        if not (rects or forced or copies or damage):
            return
        for dst, src in copies:
            rects.append(
                struct.pack(">HHHHi", dst[0], dst[1], dst[2] - dst[0], dst[3] - dst[1], ENCODING_COPY_RECT)
                + struct.pack(">HH", src[0], src[1])
            )
        encoding = self.pick_encoding()
        for box in forced + damage:
            rects.append(self.encode_rect(view, width, box, encoding))
            self.take_rows(view, width, box)
        self.shown_world = canvas.world
        self.write_update(rects)

    def plan(self, view, width, height):
        # what to send for the pending requests: whole areas, copies, changed areas
        if self.mirror is None:
            self.mirror = bytearray(len(view))
            return [(0, 0, width, height)], [], []
        incremental = [box for inc, box in self.requests if inc]
        forced = [box for inc, box in self.requests if not inc]
        if not incremental:
            return forced, [], []
        region = (
            min(box[0] for box in incremental),
            min(box[1] for box in incremental),
            max(box[2] for box in incremental),
            max(box[3] for box in incremental),
        )
        copies = []
        if not forced and ENCODING_COPY_RECT in self.encodings:
            copies = self.find_copies(view, width, height, region)
            for dst, _ in copies:
                self.take_rows(view, width, dst)
        damage = [
            box
            for box in changed_rects(self.mirror, view, width, region)
            if not any(contains(whole, box) for whole in forced)
        ]
        return forced, copies, damage

    def write_update(self, rects):
        self.requests = []
        self.writer.write(
            struct.pack(">BxH", MESSAGE_FRAMEBUFFER_UPDATE, len(rects)) + b"".join(rects)
        )


class Hub:
    def __init__(self, world_path, log_path):
        self.world_path = world_path
        self.log = open(log_path, "a", buffering=1, encoding="utf-8")
        self.painter = Painter()
        self.world = load_world(world_path)
        self.canvas = self.painter.render(self.world)
        self.signature = mac_world.world_signature(world_path)
        self.failed_signature = None
        self.connections = set()
        self.numbers = itertools.count(1)

    def record(self, entry):
        self.log.write(json.dumps(entry) + "\n")

    def adopt(self, world):
        self.world = world
        self.canvas = self.painter.render(world)
        if world.drop:
            for connection in list(self.connections):
                connection.close()
        for connection in self.connections:
            connection.wake.set()

    async def watch(self):
        while True:
            await asyncio.sleep(WORLD_POLL)
            signature = mac_world.world_signature(self.world_path)
            if signature[0] is None or signature == self.signature:
                continue
            try:
                world = load_world(self.world_path)
            except (OSError, ValueError) as error:
                if signature != self.failed_signature:
                    say(f"the world is unreadable, keeping the last one: {error}")
                    self.failed_signature = signature
                continue
            self.signature = signature
            self.adopt(world)

    async def handle(self, reader, writer):
        if self.world.drop:
            writer.close()
            return
        connection = Connection(self, reader, writer, next(self.numbers))
        self.connections.add(connection)
        try:
            await connection.run()
        except (asyncio.IncompleteReadError, ConnectionError, Hangup):
            pass
        except ProtocolError as error:
            say(f"connection {connection.number}: {error}")
        except Exception:
            traceback.print_exc()
        finally:
            self.connections.discard(connection)
            writer.close()
            try:
                await writer.wait_closed()
            except (ConnectionError, OSError):
                pass


def write_line(path, text):
    scratch = f"{path}.{os.getpid()}"
    with open(scratch, "w", encoding="utf-8") as handle:
        handle.write(f"{text}\n")
    os.replace(scratch, path)


async def serve(args):
    hub = Hub(args.world, args.log)
    server = await asyncio.start_server(hub.handle, "127.0.0.1", 0)
    port = server.sockets[0].getsockname()[1]
    write_line(args.port_file, port)
    beside_world = args.world + ".port"
    if os.path.abspath(beside_world) != os.path.abspath(args.port_file):
        write_line(beside_world, port)
    write_line(mac_world.log_path_file(args.world), os.path.abspath(args.log))
    say(f"listening on 127.0.0.1:{port}")
    stop = asyncio.Event()
    loop = asyncio.get_running_loop()
    for number in (signal.SIGTERM, signal.SIGINT):
        loop.add_signal_handler(number, stop.set)
    watcher = asyncio.create_task(hub.watch())
    await stop.wait()
    watcher.cancel()
    server.close()
    for connection in list(hub.connections):
        connection.close()


def main():
    parser = argparse.ArgumentParser(description="The stand-in Mac's Screen Sharing server")
    parser.add_argument("--world", required=True)
    parser.add_argument("--port-file", required=True)
    parser.add_argument("--log", required=True)
    args = parser.parse_args()
    try:
        asyncio.run(serve(args))
    except (OSError, ValueError) as error:
        say(str(error))
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
