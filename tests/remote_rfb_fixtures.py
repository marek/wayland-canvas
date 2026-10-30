#!/usr/bin/python3
"""Writes tests/remote_rfb_fixtures.h, the fixed bytes test_remote_rfb.cpp reads.

Run: /usr/bin/python3 tests/remote_rfb_fixtures.py > tests/remote_rfb_fixtures.h

Nothing here uses the RFB client's code. The bytes are made from Python's
hashlib, zlib and struct and from the `cryptography` package's AES:

  Apple's login: Diffie-Hellman on a fixed group with fixed private keys, the
  MD5 of the shared secret as the AES-128 key, and a credential block of fixed
  filler encrypted in ECB mode with no padding. The server's side is run too,
  and must read the same user name and password back.
  zlib rectangles: one deflate stream for the connection, flushed after each
  rectangle, as a server sends them.
  ZRLE rectangles: every tile subencoding, in one such stream.

The expected pixels come from the pictures drawn here before they are
encoded, as runs of (count, 0xRRGGBB).
"""

import hashlib
import struct
import sys
import zlib

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

# RFC 2409's group 2 (1024 bits), the size Screen Sharing uses
PRIME_1024 = int(
    "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74"
    "020BBEA63B139B22514A08798E3404DDEF9519B3CD3A431B302B0A6DF25F1437"
    "4FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED"
    "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE65381FFFFFFFFFFFFFFFF",
    16,
)
# RFC 3526's group 5 (1536 bits)
PRIME_1536 = int(
    "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74"
    "020BBEA63B139B22514A08798E3404DDEF9519B3CD3A431B302B0A6DF25F1437"
    "4FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7ED"
    "EE386BFB5A899FA5AE9F24117C4B1FE649286651ECE45B3DC2007CB8A163BF05"
    "98DA48361C55D39A69163FA8FD24CF5F83655D23DCA3AD961C62F356208552BB"
    "9ED529077096966D670C354E4ABC9804F1746C08CA237327FFFFFFFFFFFFFFFF",
    16,
)

# RFC 3526's group 16 (4096 bits): 512-byte keys, the longest the client takes
PRIME_4096 = int(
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
)

# The credential block as noVNC's _negotiateARDAuthAsync lays it out: 128
# bytes, the user name at 0 and the password at FIELD, each at most FIELD - 1
# bytes of UTF-8 and NUL-terminated.
FIELD = 64
BLOCK = 2 * FIELD


def stream(label, length):
    """`length` fixed bytes named by `label`."""
    out = b""
    counter = 0
    while len(out) < length:
        out += hashlib.sha256(f"{label}/{counter}".encode()).digest()
        counter += 1
    return out[:length]


def aes_ecb(key, block):
    encryptor = Cipher(algorithms.AES(key), modes.ECB()).encryptor()
    return encryptor.update(block) + encryptor.finalize()


def aes_ecb_decrypt(key, block):
    decryptor = Cipher(algorithms.AES(key), modes.ECB()).decryptor()
    return decryptor.update(block) + decryptor.finalize()


def credential_block(filler, user, password):
    assert len(user) < FIELD and len(password) < FIELD
    block = bytearray(filler)
    block[: len(user)] = user
    block[len(user)] = 0
    block[FIELD : FIELD + len(password)] = password
    block[FIELD + len(password)] = 0
    return bytes(block)


def login(name, prime, generator, user, password, short_keys):
    """The server's group and key, and the client's fixed private key and
    filler, with the 128-byte ciphertext then public key a client must send.
    `short_keys` picks keys whose big-endian bytes start with a zero byte, the
    case a client that does not pad them gets wrong."""
    n = (prime.bit_length() + 7) // 8
    limit = 1 << (8 * (n - 1))

    def pick(label, accept):
        index = 0
        while True:
            key = stream(f"{name}/{label}/{index}", n)
            if not short_keys or accept(int.from_bytes(key, "big")):
                return key
            index += 1

    client_private = pick("client", lambda a: pow(generator, a, prime) < limit)
    client_public = pow(generator, int.from_bytes(client_private, "big"), prime)
    server_private = pick(
        "server",
        lambda b: pow(pow(generator, b, prime), int.from_bytes(client_private, "big"), prime) < limit,
    )
    server_public = pow(generator, int.from_bytes(server_private, "big"), prime)

    secret = pow(server_public, int.from_bytes(client_private, "big"), prime)
    secret_bytes = secret.to_bytes(n, "big")
    if short_keys:
        assert secret_bytes[0] == 0 and client_public.to_bytes(n, "big")[0] == 0
    filler = stream(f"{name}/filler", BLOCK)
    cipher = aes_ecb(hashlib.md5(secret_bytes).digest(), credential_block(filler, user, password))
    public_bytes = client_public.to_bytes(n, "big")

    # the server's side: its secret from the client's public key, then the block
    server_secret = pow(client_public, int.from_bytes(server_private, "big"), prime).to_bytes(n, "big")
    assert server_secret == secret_bytes
    plain = aes_ecb_decrypt(hashlib.md5(server_secret).digest(), cipher)
    assert plain[: FIELD].split(b"\0")[0] == user and plain[FIELD:].split(b"\0")[0] == password

    return {
        "generator": generator,
        "prime": prime.to_bytes(n, "big"),
        "server_key": server_public.to_bytes(n, "big"),
        "private_key": client_private,
        "filler": filler,
        "expected": cipher + public_bytes,
        "user": user,
        "password": password,
    }


# --- pictures and their encodings

SCREEN_WIDTH = 200
SCREEN_HEIGHT = 170
TILE = 64


def cpixel(pixel):
    """A CPIXEL: the 3 low bytes of a 32-bit little-endian pixel."""
    return bytes([pixel & 255, pixel >> 8 & 255, pixel >> 16 & 255])


def run_length(length):
    """A run of `length` pixels: 255 for each 255 of length - 1, then the rest."""
    return bytes([255] * ((length - 1) // 255) + [(length - 1) % 255])


def runs_of(values):
    """The pixel values grouped as (count, value) while equal."""
    out = []
    for value in values:
        if out and out[-1][1] == value:
            out[-1][0] += 1
        else:
            out.append([1, value])
    return out


def tile_raw(width, height, colour):
    pixels = [colour(x, y) for y in range(height) for x in range(width)]
    return b"\x00" + b"".join(cpixel(p) for p in pixels), pixels


def tile_solid(width, height, colour):
    return b"\x01" + cpixel(colour), [colour] * (width * height)


def tile_packed(width, height, palette, index_at):
    size = len(palette)
    bits = 1 if size == 2 else 2 if size <= 4 else 4
    out = bytes([size]) + b"".join(cpixel(c) for c in palette)
    pixels = []
    for y in range(height):
        row = 0
        used = 0
        for x in range(width):
            index = index_at(x, y)
            assert index < size
            pixels.append(palette[index])
            row = row << bits | index
            used += bits
        pad = -used % 8
        out += (row << pad).to_bytes((used + pad) // 8, "big")
    return out, pixels


def tile_plain_rle(width, height, runs):
    """`runs` are (count, colour) filling the tile."""
    assert sum(count for count, _ in runs) == width * height
    out = b"\x80"
    pixels = []
    for count, colour in runs:
        out += cpixel(colour) + run_length(count)
        pixels += [colour] * count
    return out, pixels


def tile_palette_rle(width, height, palette, runs):
    """`runs` are (count, palette index) filling the tile; a run of one is
    sent as the bare index."""
    assert sum(count for count, _ in runs) == width * height
    out = bytes([128 + len(palette)]) + b"".join(cpixel(c) for c in palette)
    pixels = []
    for count, index in runs:
        out += bytes([index]) if count == 1 else bytes([index | 128]) + run_length(count)
        pixels += [palette[index]] * count
    return out, pixels


def assemble(width, height, tiles):
    """The rectangle's pixels from its tiles, in the order they are sent."""
    pixels = [0] * (width * height)
    tiles = iter(tiles)
    for ty in range(0, height, TILE):
        for tx in range(0, width, TILE):
            tile_pixels = next(tiles)
            tile_width = min(TILE, width - tx)
            tile_height = min(TILE, height - ty)
            for y in range(tile_height):
                for x in range(tile_width):
                    pixels[(ty + y) * width + tx + x] = tile_pixels[y * tile_width + x]
    return pixels


class Deflate:
    """One zlib stream for the connection, flushed after each rectangle."""

    def __init__(self):
        self.stream = zlib.compressobj(6)

    def body(self, data):
        packed = self.stream.compress(data) + self.stream.flush(zlib.Z_SYNC_FLUSH)
        return struct.pack(">I", len(packed)) + packed


def zrle_rectangles():
    deflate = Deflate()
    rectangles = []

    def add(x, y, width, height, tiles):
        encoded = b"".join(data for data, _ in tiles)
        rectangles.append({
            "x": x, "y": y, "width": width, "height": height, "encoding": 16,
            "body": deflate.body(encoded),
            "pixels": assemble(width, height, [pixels for _, pixels in tiles]),
        })

    # raw, every pixel its own
    add(0, 0, 7, 5, [tile_raw(7, 5, lambda x, y: x * 30 << 16 | y * 40 << 8 | (x + y) * 10)])
    # four solid tiles of the four sizes a 70 x 66 rectangle has
    add(10, 0, 70, 66, [
        tile_solid(64, 64, 0xCC3333), tile_solid(6, 64, 0x33CC33),
        tile_solid(64, 2, 0x3333CC), tile_solid(6, 2, 0xCCCC33),
    ])
    # packed palettes: 2 (one bit a pixel), 3 and 4 (two bits), 5 and 16 (four bits)
    add(100, 0, 10, 3, [tile_packed(10, 3, [0x112233, 0xEEDDCC], lambda x, y: 1 if (x * 7 + y * 3) % 5 < 2 else 0)])
    add(100, 10, 9, 4, [tile_packed(9, 4, [0xFF0000, 0x00FF00, 0x0000FF], lambda x, y: (x + 2 * y) % 3)])
    add(100, 20, 13, 3, [tile_packed(13, 3, [0x000001, 0x000100, 0x010000, 0x010101], lambda x, y: (x * y + x) % 4)])
    add(100, 30, 7, 5, [tile_packed(7, 5, [0x101010 * i + i for i in range(1, 6)], lambda x, y: (x + y * 2) % 5)])
    add(100, 40, 16, 4, [tile_packed(16, 4, [0x0A0B0C + 0x0F0F0F * i for i in range(16)], lambda x, y: (x + y * 4) % 16)])
    # plain RLE: a run of exactly 256 (255 then 0), runs of 40 and 1, and runs across rows
    add(0, 70, 64, 5, [tile_plain_rle(64, 5, [(256, 0x202020), (40, 0xA0B0C0), (1, 0x0000FF), (23, 0x202020)])])
    # palette RLE: a run over 255, single pixels, a run of two and a long last run
    add(0, 80, 64, 10, [tile_palette_rle(64, 10, [0x400000, 0x004000, 0x000040],
                                         [(300, 0), (1, 1), (1, 2), (2, 1), (336, 2)])])
    # one rectangle of six tiles of different kinds and sizes
    add(0, 100, 130, 66, [
        tile_raw(64, 64, lambda x, y: (y * 4) << 16 | (y * 4) << 8 | 0x40),
        tile_packed(64, 64, [0x808000, 0x008080, 0x800080], lambda x, y: (x // 8 + y // 8) % 3),
        tile_plain_rle(2, 64, [(100, 0x123456), (28, 0x654321)]),
        tile_palette_rle(64, 2, [0xFF8800, 0x0088FF], [(10, 0), (1, 1), (53, 0), (64, 1)]),
        tile_solid(64, 2, 0x777777),
        tile_raw(2, 2, lambda x, y: 0xFFFFFF if x == y else 0x000001),
    ])
    return rectangles


def damaged_zrle():
    """Rectangles whose ZRLE tiles are wrong, each in a stream of its own."""
    cases = []

    def add(name, width, height, tiles, said):
        cases.append({"name": name, "width": width, "height": height,
                      "body": Deflate().body(tiles), "said": said})

    add("kind", 8, 8, b"\x11" + bytes(3 * 64), "tile of kind 17")
    add("palette index", 4, 2, b"\x03" + cpixel(1) + cpixel(2) + cpixel(3) + bytes([0b11000110, 0b00011011]),
        "damaged picture")
    add("short raw tile", 4, 4, b"\x00" + bytes(3 * 15), "damaged picture")
    add("trailing bytes", 4, 4, b"\x01" + cpixel(5) + b"\x00", "damaged picture")
    add("run too long", 4, 4, b"\x80" + cpixel(5) + run_length(17), "damaged picture")
    add("palette run index", 4, 4, b"\x82" + cpixel(1) + cpixel(2) + bytes([2 | 128]) + run_length(16),
        "damaged picture")
    add("no tiles", 4, 4, b"", "damaged picture")
    return cases


def zlib_rectangles():
    deflate = Deflate()
    rectangles = []

    def add(x, y, width, height, colour):
        pixels = [colour(px, py) for py in range(height) for px in range(width)]
        data = b"".join(struct.pack("<I", p) for p in pixels)
        rectangles.append({"x": x, "y": y, "width": width, "height": height, "encoding": 6,
                           "body": deflate.body(data), "pixels": pixels})

    def gradient(x, y):
        return x * 20 << 16 | y * 50 << 8 | 0x33

    add(0, 0, 8, 4, gradient)
    # the same picture again: its deflate blocks point back into the first
    add(10, 6, 8, 4, gradient)
    add(2, 11, 3, 2, lambda x, y: 0x0000FF if x == y else 0x00FF00)
    return rectangles


# --- the C++ header

lines = []


def emit_bytes(name, data):
    lines.append(f"inline constexpr std::uint8_t {name}[] = {{")
    for at in range(0, len(data), 16):
        lines.append("\t" + ", ".join(f"0x{b:02x}" for b in data[at : at + 16]) + ",")
    lines.append("};")
    lines.append("")


def emit_runs(name, pixels):
    runs = runs_of(pixels)
    lines.append(f"inline constexpr Run {name}[] = {{")
    for at in range(0, len(runs), 6):
        lines.append("\t" + ", ".join(f"{{{count}, 0x{value:06x}}}" for count, value in runs[at : at + 6]) + ",")
    lines.append("};")
    lines.append("")


def cpp_string(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def cpp_bytes_text(data):
    """A string literal of UTF-8 `data`, in octal escapes where it is not ASCII."""
    out = ""
    for b in data:
        out += chr(b) if 32 <= b < 127 and chr(b) not in '"\\' else f"\\{b:03o}"
    return f'"{out}"'


def emit_login(name, vector):
    for part in ("prime", "server_key", "private_key", "filler", "expected"):
        emit_bytes(f"{name}_{part}", vector[part])
    lines.append(f"inline constexpr Login {name}{{{vector['generator']}, {name}_prime, {name}_server_key,")
    lines.append(f"\t{name}_private_key, {name}_filler, {name}_expected,")
    lines.append(f"\t{cpp_bytes_text(vector['user'])}, {cpp_bytes_text(vector['password'])}}};")
    lines.append("")


def emit_rectangles(name, rectangles):
    for i, rect in enumerate(rectangles):
        emit_bytes(f"{name}_body_{i}", rect["body"])
        emit_runs(f"{name}_pixels_{i}", rect["pixels"])
    lines.append(f"inline constexpr Rectangle {name}[] = {{")
    for i, r in enumerate(rectangles):
        lines.append(f"\t{{{r['x']}, {r['y']}, {r['width']}, {r['height']}, {r['encoding']}, "
                     f"{name}_body_{i}, {name}_pixels_{i}}},")
    lines.append("};")
    lines.append("")


def emit_damaged(name, cases):
    for i, case in enumerate(cases):
        emit_bytes(f"{name}_body_{i}", case["body"])
    lines.append(f"inline constexpr Damaged {name}[] = {{")
    for i, c in enumerate(cases):
        lines.append(f"\t{{{cpp_string(c['name'])}, {c['width']}, {c['height']}, {name}_body_{i}, {cpp_string(c['said'])}}},")
    lines.append("};")
    lines.append("")


def main():
    lines.append("// Generated by tests/remote_rfb_fixtures.py; run it again after changing it.")
    lines.append("// Bytes the RFB client's code did not make: see that script.")
    lines.append("")
    lines.append("#pragma once")
    lines.append("")
    lines.append("#include <cstdint>")
    lines.append("#include <span>")
    lines.append("#include <string_view>")
    lines.append("")
    lines.append("namespace fixtures {")
    lines.append("")
    lines.append("// `count` pixels of 0x00RRGGBB")
    lines.append("struct Run {")
    lines.append("\tstd::uint32_t count;")
    lines.append("\tstd::uint32_t pixel;")
    lines.append("};")
    lines.append("")
    lines.append("// What Apple's login is given, and what the client must send for it: the")
    lines.append("// ciphertext of the credential block, then the client's public key.")
    lines.append("struct Login {")
    lines.append("\tstd::uint16_t generator;")
    lines.append("\tstd::span<const std::uint8_t> prime, server_key, private_key, filler, expected;")
    lines.append("\tstd::string_view user, password;")
    lines.append("};")
    lines.append("")
    lines.append("// A rectangle's body as sent (a compressed encoding's with its length) and the")
    lines.append("// pixels it draws, row by row.")
    lines.append("struct Rectangle {")
    lines.append("\tint x, y, width, height;")
    lines.append("\tstd::int32_t encoding;")
    lines.append("\tstd::span<const std::uint8_t> body;")
    lines.append("\tstd::span<const Run> pixels;")
    lines.append("};")
    lines.append("")
    lines.append("// A ZRLE rectangle that must be refused, and a part of the sentence that says why.")
    lines.append("struct Damaged {")
    lines.append("\tstd::string_view name;")
    lines.append("\tint width, height;")
    lines.append("\tstd::span<const std::uint8_t> body;")
    lines.append("\tstd::string_view said;")
    lines.append("};")
    lines.append("")

    # the longest a user name and a password can be: 63 bytes each, the user's with two-byte characters
    longest_user = ("Marek Kudłacz " * 4 + "Mar").encode()
    assert len(longest_user) == FIELD - 1
    emit_login("login_1024", login("login-1024", PRIME_1024, 2, b"marek", b"secret", False))
    emit_login("login_1536_short_keys",
               login("login-1536", PRIME_1536, 2, longest_user, b"p" * (FIELD - 1), True))
    # the longest key the client takes, 512 bytes, on a generator other than 2
    emit_login("login_4096", login("login-4096", PRIME_4096, 5, b"marek", b"secret", False))

    lines.append(f"inline constexpr int zrle_screen_width = {SCREEN_WIDTH};")
    lines.append(f"inline constexpr int zrle_screen_height = {SCREEN_HEIGHT};")
    lines.append("")
    emit_rectangles("zrle", zrle_rectangles())
    emit_damaged("zrle_damaged", damaged_zrle())

    lines.append("inline constexpr int zlib_screen_width = 20;")
    lines.append("inline constexpr int zlib_screen_height = 14;")
    lines.append("")
    emit_rectangles("zlib", zlib_rectangles())

    lines.append("} // namespace fixtures")
    sys.stdout.write("\n".join(lines) + "\n")


main()
