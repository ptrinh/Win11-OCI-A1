#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The screen of Windows on PocketNT as a VNC server, without an X server in between.

PocketNT's kernel serves its desktop to a "display" over a socket (kernel/src/win32k/host.cpp):
the picture is memory that both map, the kernel says which part of it changed, and waits until
the display has taken it. Upstream's display is pocketnt-desktop, a window of SDL; on a server
without a GPU that window, an X server and a VNC server each copy the whole picture for every
change. This program is that display itself and speaks VNC (RFB 3.8): the part that changed is
compressed once and sent, and nothing is composed while nobody looks.

  vnc_host.py serve [PROGRAM...]   start Windows and serve it (the entrypoint does)
  vnc_host.py open FILE...         open a program or a document (a path of Linux) in the running Windows
  vnc_host.py run PROGRAM [ARG...] start a program of Windows by its name or Windows path
  vnc_host.py end                  shut Windows down as from Start
  vnc_host.py shot FILE.png        write the picture to a file (.png or .bmp)
  vnc_host.py stats                counters, as JSON

Settings (environment): A1_RESOLUTION, A1_SCALE, A1_VIEWER_RESIZE, A1_MAX_PIXELS, A1_FPS, A1_VNC_PORT (5900), A1_VNC_PASSWORD,
A1_VNC_ZLIB (the level of compression, 1 to 9, or rle; 1 is zlib-ng's level 2 where that is installed), A1_IDLE_HIDE (1: tell Windows that nobody
looks while no viewer is connected), A1_VNC_COPY (0: send what moved again instead of a copy), A1_WEB (the folder with noVNC's
files), A1_WEB_PORT (8080), A1_WEB_ORIGINS, POCKETNT_ROOT, and all that PocketNT reads itself.

Encodings, by what the viewer offers: Tight (zlib and fills, what noVNC uses), else Zlib (what
Apache Guacamole offers by default), else Raw. The pointer's shape goes to viewers that draw it
themselves. The size follows a viewer that asks for one (noVNC with resize=remote).
The VNC authentication (DES) and the handshake are from the author's iDroid-OCI-A1 fork.
"""
import json
import mmap
import os
import signal
import socket
import struct
import sys
import threading
import time
import zlib

import numpy as np

# The same format as zlib's for 45 to 70 % of its processor time. Without it, zlib does the work.
try:
    from zlib_ng import zlib_ng
except ImportError:
    zlib_ng = None

CONTROL = "\0a1.vnc-host"
ENC_RAW, ENC_COPY_RECT, ENC_ZLIB, ENC_TIGHT = 0, 1, 6, 7
ENC_CURSOR, ENC_DESKTOP_SIZE, ENC_EXT_DESKTOP_SIZE = -239, -223, -308

# ---- keys: X11 keysym -> Windows virtual-key code, as pocketnt-desktop maps a US keyboard ----
VK = {
    0xFF08: 0x08, 0xFF09: 0x09, 0xFE20: 0x09, 0xFF0D: 0x0D, 0xFF8D: 0x0D, 0xFF1B: 0x1B, 0xFFFF: 0x2E,
    0xFF50: 0x24, 0xFF51: 0x25, 0xFF52: 0x26, 0xFF53: 0x27, 0xFF54: 0x28, 0xFF55: 0x21, 0xFF56: 0x22,
    0xFF57: 0x23, 0xFF63: 0x2D, 0xFF67: 0x5D, 0xFFE1: 0x10, 0xFFE2: 0x10, 0xFFE3: 0x11, 0xFFE4: 0x11,
    0xFFE9: 0x12, 0xFFEA: 0x12, 0xFFE7: 0x12, 0xFFE8: 0x12, 0xFFEB: 0x5B, 0xFFEC: 0x5B, 0xFFE5: 0x14,
    0xFF7F: 0x90, 0xFF14: 0x91, 0xFF13: 0x13, 0xFF61: 0x2C, 0xFFAA: 0x6A, 0xFFAB: 0x6B, 0xFFAD: 0x6D,
    0xFFAE: 0x6E, 0xFFAF: 0x6F, 0x20: 0x20,
}
for _i in range(12):
    VK[0xFFBE + _i] = 0x70 + _i
for _i in range(10):
    VK[0xFFB0 + _i] = 0x60 + _i
    VK[0x30 + _i] = 0x30 + _i
    VK[ord(")!@#$%^&*("[_i])] = 0x30 + _i
for _i in range(26):
    VK[0x61 + _i] = VK[0x41 + _i] = 0x41 + _i
for _vk, _pair in {0xBD: "-_", 0xBB: "=+", 0xDB: "[{", 0xDD: "]}", 0xDC: "\\|", 0xBA: ";:", 0xDE: "'\"",
                   0xC0: "`~", 0xBC: ",<", 0xBE: ".>", 0xBF: "/?"}.items():
    for _c in _pair:
        VK[ord(_c)] = _vk
CTRL, ALT, START = 0x11, 0x12, 0x5B


def types(vk):
    return vk == 0x20 or 0x30 <= vk <= 0x39 or 0x41 <= vk <= 0x5A or vk >= 0xBA


# ---- the pointer's shapes, for viewers that draw it: X black, . white; the hot spot ----
ARROW = (0, 0, """
X
XX
X.X
X..X
X...X
X....X
X.....X
X......X
X.......X
X........X
X.....XXXXX
X..X..X
X.X X..X
XX  X..X
X    X..X
     X..X
      XX
""")
IBEAM = (3, 8, """
XXX XXX
...X...
XXX.XXX
  X.X
  X.X
  X.X
  X.X
  X.X
  X.X
  X.X
  X.X
  X.X
  X.X
  X.X
XXX.XXX
...X...
XXX XXX
""")
HAND = (5, 0, """
     XX
    X..X
    X..X
    X..X
    X..XXX
    X..X..XXX
 XX X..X..X..X
X..XX........X
X...X........X
 X..X........X
  X..........X
  X.........X
   X........X
    X......X
    X......X
    XXXXXXXX
""")
EAST_WEST = (8, 4, """
   XX       XX
  X.X       X.X
 X..XXXXXXXXX..X
X...............X
 X..XXXXXXXXX..X
  X.X       X.X
   XX       XX
""")
NORTH_SOUTH = (4, 8, """
    X
   X.X
  X...X
 X.....X
XXXX.XXXX
   X.X
   X.X
   X.X
   X.X
   X.X
XXXX.XXXX
 X.....X
  X...X
   X.X
    X
""")
MOVE = (8, 8, """
        X
       X.X
      X...X
     XXX.XXX
   X   X.X   X
  XX   X.X   XX
 X.XXXXX.XXXXX.X
X...............X
 X.XXXXX.XXXXX.X
  XX   X.X   XX
   X   X.X   X
     XXX.XXX
      X...X
       X.X
        X
""")
NWSE = (6, 6, """
XXXXXXX
X.....X
X....X
X.....X
X..X...X
X.X X...X  X
XX   X...XX.X
      X...X.X
       X....X
      X.....X
       X....X
      X.....X
      XXXXXXX
""")
NESW = (6, 6, "\n".join(line.ljust(13)[::-1].rstrip() for line in NWSE[2].strip("\n").split("\n")))
SHAPES = {32512: ARROW, 32513: IBEAM, 32649: HAND, 32644: EAST_WEST, 32645: NORTH_SOUTH, 32646: MOVE, 32642: NWSE, 32643: NESW}


def cursor_picture(shape):
    """(hot x, hot y, w, h, BGRX pixels as an array, mask bytes) of one shape."""
    hx, hy, art = SHAPES.get(shape, ARROW)
    rows = art.strip("\n").split("\n")
    w, h = max(len(r) for r in rows), len(rows)
    pixels = np.zeros((h, w, 4), np.uint8)
    mask = bytearray(((w + 7) // 8) * h)
    for y, row in enumerate(rows):
        for x, c in enumerate(row):
            if c == " ":
                continue
            mask[y * ((w + 7) // 8) + x // 8] |= 0x80 >> (x % 8)
            if c == ".":
                pixels[y, x, :3] = 255
    return hx, hy, w, h, pixels, bytes(mask)


# ---- DES, for VNC authentication only ----
_PC1 = (57, 49, 41, 33, 25, 17, 9, 1, 58, 50, 42, 34, 26, 18, 10, 2, 59, 51, 43, 35, 27, 19, 11, 3, 60, 52, 44, 36, 63, 55, 47, 39,
        31, 23, 15, 7, 62, 54, 46, 38, 30, 22, 14, 6, 61, 53, 45, 37, 29, 21, 13, 5, 28, 20, 12, 4)
_PC2 = (14, 17, 11, 24, 1, 5, 3, 28, 15, 6, 21, 10, 23, 19, 12, 4, 26, 8, 16, 7, 27, 20, 13, 2, 41, 52, 31, 37, 47, 55, 30, 40,
        51, 45, 33, 48, 44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32)
_IP = (58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4, 62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40, 32, 24, 16, 8,
       57, 49, 41, 33, 25, 17, 9, 1, 59, 51, 43, 35, 27, 19, 11, 3, 61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7)
_FP = (40, 8, 48, 16, 56, 24, 64, 32, 39, 7, 47, 15, 55, 23, 63, 31, 38, 6, 46, 14, 54, 22, 62, 30, 37, 5, 45, 13, 53, 21, 61, 29,
       36, 4, 44, 12, 52, 20, 60, 28, 35, 3, 43, 11, 51, 19, 59, 27, 34, 2, 42, 10, 50, 18, 58, 26, 33, 1, 41, 9, 49, 17, 57, 25)
_E = (32, 1, 2, 3, 4, 5, 4, 5, 6, 7, 8, 9, 8, 9, 10, 11, 12, 13, 12, 13, 14, 15, 16, 17, 16, 17, 18, 19, 20, 21, 20, 21, 22, 23,
      24, 25, 24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32, 1)
_P = (16, 7, 20, 21, 29, 12, 28, 17, 1, 15, 23, 26, 5, 18, 31, 10, 2, 8, 24, 14, 32, 27, 3, 9, 19, 13, 30, 6, 22, 11, 4, 25)
_SHIFTS = (1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1)
_S = (
    (14, 4, 13, 1, 2, 15, 11, 8, 3, 10, 6, 12, 5, 9, 0, 7, 0, 15, 7, 4, 14, 2, 13, 1, 10, 6, 12, 11, 9, 5, 3, 8, 4, 1, 14, 8, 13, 6,
     2, 11, 15, 12, 9, 7, 3, 10, 5, 0, 15, 12, 8, 2, 4, 9, 1, 7, 5, 11, 3, 14, 10, 0, 6, 13),
    (15, 1, 8, 14, 6, 11, 3, 4, 9, 7, 2, 13, 12, 0, 5, 10, 3, 13, 4, 7, 15, 2, 8, 14, 12, 0, 1, 10, 6, 9, 11, 5, 0, 14, 7, 11, 10,
     4, 13, 1, 5, 8, 12, 6, 9, 3, 2, 15, 13, 8, 10, 1, 3, 15, 4, 2, 11, 6, 7, 12, 0, 5, 14, 9),
    (10, 0, 9, 14, 6, 3, 15, 5, 1, 13, 12, 7, 11, 4, 2, 8, 13, 7, 0, 9, 3, 4, 6, 10, 2, 8, 5, 14, 12, 11, 15, 1, 13, 6, 4, 9, 8,
     15, 3, 0, 11, 1, 2, 12, 5, 10, 14, 7, 1, 10, 13, 0, 6, 9, 8, 7, 4, 15, 14, 3, 11, 5, 2, 12),
    (7, 13, 14, 3, 0, 6, 9, 10, 1, 2, 8, 5, 11, 12, 4, 15, 13, 8, 11, 5, 6, 15, 0, 3, 4, 7, 2, 12, 1, 10, 14, 9, 10, 6, 9, 0, 12,
     11, 7, 13, 15, 1, 3, 14, 5, 2, 8, 4, 3, 15, 0, 6, 10, 1, 13, 8, 9, 4, 5, 11, 12, 7, 2, 14),
    (2, 12, 4, 1, 7, 10, 11, 6, 8, 5, 3, 15, 13, 0, 14, 9, 14, 11, 2, 12, 4, 7, 13, 1, 5, 0, 15, 10, 3, 9, 8, 6, 4, 2, 1, 11, 10,
     13, 7, 8, 15, 9, 12, 5, 6, 3, 0, 14, 11, 8, 12, 7, 1, 14, 2, 13, 6, 15, 0, 9, 10, 4, 5, 3),
    (12, 1, 10, 15, 9, 2, 6, 8, 0, 13, 3, 4, 14, 7, 5, 11, 10, 15, 4, 2, 7, 12, 9, 5, 6, 1, 13, 14, 0, 11, 3, 8, 9, 14, 15, 5, 2,
     8, 12, 3, 7, 0, 4, 10, 1, 13, 11, 6, 4, 3, 2, 12, 9, 5, 15, 10, 11, 14, 1, 7, 6, 0, 8, 13),
    (4, 11, 2, 14, 15, 0, 8, 13, 3, 12, 9, 7, 5, 10, 6, 1, 13, 0, 11, 7, 4, 9, 1, 10, 14, 3, 5, 12, 2, 15, 8, 6, 1, 4, 11, 13, 12,
     3, 7, 14, 10, 15, 6, 8, 0, 5, 9, 2, 6, 11, 13, 8, 1, 4, 10, 7, 9, 5, 0, 15, 14, 2, 3, 12),
    (13, 2, 8, 4, 6, 15, 11, 1, 10, 9, 3, 14, 5, 0, 12, 7, 1, 15, 13, 8, 10, 3, 7, 4, 12, 5, 6, 11, 0, 14, 9, 2, 7, 11, 4, 1, 9,
     12, 14, 2, 0, 6, 10, 13, 15, 3, 5, 8, 2, 1, 14, 7, 4, 10, 8, 13, 15, 12, 9, 0, 3, 5, 6, 11),
)


def _permute(value, table, width):
    out = 0
    for pos in table:
        out = (out << 1) | ((value >> (width - pos)) & 1)
    return out


def des_encrypt_block(key, block):
    k = _permute(int.from_bytes(key, "big"), _PC1, 64)
    c, d = k >> 28, k & 0xFFFFFFF
    subkeys = []
    for s in _SHIFTS:
        c = ((c << s) | (c >> (28 - s))) & 0xFFFFFFF
        d = ((d << s) | (d >> (28 - s))) & 0xFFFFFFF
        subkeys.append(_permute((c << 28) | d, _PC2, 56))
    v = _permute(int.from_bytes(block, "big"), _IP, 64)
    left, right = v >> 32, v & 0xFFFFFFFF
    for sk in subkeys:
        x = _permute(right, _E, 32) ^ sk
        f = 0
        for i in range(8):
            six = (x >> (42 - 6 * i)) & 0x3F
            row = ((six >> 4) & 2) | (six & 1)
            f = (f << 4) | _S[i][row * 16 + ((six >> 1) & 0xF)]
        left, right = right, left ^ _permute(f, _P, 32)
    return _permute((right << 32) | left, _FP, 64).to_bytes(8, "big")


def vnc_auth_response(password, challenge):
    raw = password.encode("latin-1", "replace")[:8].ljust(8, b"\0")
    key = bytes(int(f"{b:08b}"[::-1], 2) for b in raw)
    return des_encrypt_block(key, challenge[:8]) + des_encrypt_block(key, challenge[8:16])


def compressor():
    how = os.environ.get("A1_VNC_ZLIB", "1")
    if how == "rle":   # only runs of equal bytes and Huffman codes: more bytes than level 1
        return zlib.compressobj(1, zlib.DEFLATED, 15, 9, zlib.Z_RLE)
    level = min(9, max(1, int(how)))
    # Its level 2 and not 1, which is for a third more bytes than zlib's 1. This one is for fewer.
    return zlib_ng.compressobj(2) if level == 1 and zlib_ng else zlib.compressobj(level)


def compact(n):
    """Tight's length of one to three bytes."""
    if n < 128:
        return bytes([n])
    if n < 16384:
        return bytes([n & 0x7F | 0x80, n >> 7])
    return bytes([n & 0x7F | 0x80, (n >> 7) & 0x7F | 0x80, n >> 14])


def longest(good, near):
    """The longest run of true values in a row of them that holds the place "near", as (from, to)."""
    if not good[near]:
        return 0, 0
    before, after = np.flatnonzero(~good[:near]), np.flatnonzero(~good[near:])
    return (int(before[-1]) + 1 if before.size else 0), near + (int(after[0]) if after.size else len(good) - near)


def changed_box(old, new):
    """The box (x, y, w, h) around what differs between two pictures of the same size, or None."""
    differs = old != new
    rows = np.flatnonzero(differs.any(1))
    if not rows.size:
        return None
    top, bottom = int(rows[0]), int(rows[-1]) + 1
    columns = np.flatnonzero(differs[top:bottom].any(0))
    return int(columns[0]), top, int(columns[-1]) + 1 - int(columns[0]), bottom - top


def alike(old, new, dx, dy):
    """How much of a picture, by a sample of its pixels, shows what the old one had dx, dy away: 0 to 1."""
    h, w = new.shape
    x0, x1, y0, y1 = max(0, dx), min(w, w + dx), max(0, dy), min(h, h + dy)
    if x1 - x0 < 64 or y1 - y0 < 32:
        return 0
    return float(np.count_nonzero(new[y0:y1:9, x0:x1:7] == old[y0 - dy:y1 - dy:9, x0 - dx:x1 - dx:7])) / (((y1 - y0 + 8) // 9) * ((x1 - x0 + 6) // 7))


def same_moved(old, new, dx, dy):
    """The box (x, y, w, h) of the new picture that shows what the old one had dx, dy away, around the middle; or None."""
    h, w = new.shape
    x0, x1, y0, y1 = max(0, dx), min(w, w + dx), max(0, dy), min(h, h + dy)
    if x1 - x0 < 64 or y1 - y0 < 32:
        return None
    a, b = new[y0:y1, x0:x1], old[y0 - dy:y1 - dy, x0 - dx:x1 - dx]
    mx, my = (x1 - x0) // 2, (y1 - y0) // 2
    if not np.array_equal(a[my - 8:my + 8, mx - 16:mx + 16], b[my - 8:my + 8, mx - 16:mx + 16]):
        return None
    same = a == b
    # First the columns that are the same in the rows around the middle, then the rows that are the same in all of those, then
    # the columns again for all of these rows.
    left, right = longest(same[my - 8:my + 8].all(0), mx)
    top, bottom = longest(same[:, left:right].all(1), my)
    left, right = longest(same[top:bottom].all(0), mx)
    if (right - left) * (bottom - top) < 16384:
        return None
    return x0 + left, y0 + top, right - left, bottom - top


_WEIGHTS = np.random.default_rng(1).integers(1, 1 << 31, 64, np.uint32) * np.uint32(2) + np.uint32(1)


def scrolled(old, new):
    """By how many rows the middle of a picture moved up (negative) or down; 0: it did not."""
    h, w = new.shape
    if w < 192 or h < 96:
        return 0
    at = w // 2 - 32
    a = (old[:, at:at + 64] * _WEIGHTS).sum(1, dtype=np.uint32).tolist()
    b = (new[:, at:at + 64] * _WEIGHTS).sum(1, dtype=np.uint32).tolist()
    where = {}
    for i, v in enumerate(a):
        where[v] = -1 if v in where else i   # only rows that are there once say where they went
    votes = {}
    for i, v in enumerate(b):
        was = where.get(v, -1)
        if was >= 0:
            votes[i - was] = votes.get(i - was, 0) + 1
    if not votes:
        return 0
    best = max(votes, key=votes.get)
    return best if votes[best] >= 8 else 0


def unite(rects, limit=6):
    """Rectangles (x, y, w, h) without those inside others; one box around all when there are many."""
    if len(rects) <= 1:
        return rects
    if len(rects) > limit:
        x0 = min(r[0] for r in rects)
        y0 = min(r[1] for r in rects)
        return [(x0, y0, max(r[0] + r[2] for r in rects) - x0, max(r[1] + r[3] for r in rects) - y0)]
    kept = []
    for r in sorted(set(rects), key=lambda r: -r[2] * r[3]):
        if not any(k[0] <= r[0] and k[1] <= r[1] and k[0] + k[2] >= r[0] + r[2] and k[1] + k[3] >= r[1] + r[3] for k in kept):
            kept.append(r)
    return kept


class Windows:
    """The kernel's process, its picture, and what goes to and from it."""

    def __init__(self, programs):
        self.home = os.environ.get("POCKETNT_HOME", "/opt/pocketnt")
        self.root = os.environ.get("POCKETNT_ROOT", "/data/rootfs")
        self.fps = min(240, max(1, int(os.environ.get("A1_FPS", "30"))))
        w, h = (os.environ.get("A1_RESOLUTION", "1280x800") + "x").split("x")[:2]
        self.want = (int(w), int(h))
        # A1_SCALE: the size of text and icons, 100 to 300 (per cent; 100 is 96 DPI), or auto: 100, and a viewer that asks
        # for a screen wider than A1_HIDPI_WIDTH (one on a display with two device pixels for each point, which asks for
        # all of them) gets half of it each way, which the viewer shows at twice the size. A1_VIEWER_RESIZE=0: the screen
        # stays A1_RESOLUTION whatever a viewer asks for. A1_MAX_PIXELS: the most a viewer's request may make the screen.
        scale = os.environ.get("A1_SCALE", "auto")
        self.auto_scale = scale == "auto"
        self.dpi = 96 if self.auto_scale else 96 * min(300, max(100, int(scale))) // 100
        self.viewer_resize = os.environ.get("A1_VIEWER_RESIZE", "1") == "1"
        self.hidpi_width = int(os.environ.get("A1_HIDPI_WIDTH", "2000"))
        self.max_pixels = max(640 * 400, int(os.environ.get("A1_MAX_PIXELS", "2304000")))
        self.idle_hide = os.environ.get("A1_IDLE_HIDE", "1") == "1"
        self.programs = programs
        self.lock = threading.Condition()
        self.send_lock = threading.Lock()
        self.shadow = None            # (h, w, 4) BGRX: what viewers are sent, whole at any time
        self.size = (0, 0)
        self.generation = 0           # counts the pictures' sizes
        self.clients = []
        self.cursor = 32512
        self.there = False            # the desktop is ready
        self.ended = False
        self.clip = None
        self.seen = True
        self.look_lock = threading.Lock()
        self.memory = None
        self.stats = {"frames": 0, "pixels": 0, "updates": 0, "bytes": 0, "started": time.time()}
        self.last_given = 0.0
        self.points = []              # where the pointer was lately: what is dragged moves as it does
        self.dragged = (0, 0)
        self.copies = os.environ.get("A1_VNC_COPY", "1") == "1"

    # -- start --
    def begin(self):
        name = f"pocketnt.desktop.{os.getpid()}.1"
        state = os.path.join(os.environ.get("XDG_STATE_HOME", "/data/state"), "pocketnt")
        os.makedirs(state, exist_ok=True)
        log = os.path.join(state, "kernel.log")
        if os.path.exists(log):
            os.replace(log, log + ".last")
        args = [self.home + "/pocketnt", "--root", self.root, "--no-console", "--log", log, "--session", name]
        if os.environ.get("POCKETNT_VERBOSE"):
            args.append("-v")
        self.kernel = os.fork()
        if self.kernel == 0:
            os.setpgid(0, 0)
            os.environ.setdefault("POCKETNT_DPI", str(self.dpi))
            os.environ.setdefault("POCKETNT_HZ", str(self.fps))
            os.dup2(os.open("/dev/null", os.O_RDONLY), 0)
            os.execv(args[0], args)
        self.s = None
        for _ in range(3000):
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            try:
                s.connect("\0" + name)
                self.s = s
                break
            except OSError:
                s.close()
            if os.waitpid(self.kernel, os.WNOHANG)[0]:
                raise SystemExit("Windows does not start: " + log + " has the kernel's log.")
            time.sleep(0.01)
        if not self.s:
            raise SystemExit("Windows does not answer: " + log + " has the kernel's log.")
        threading.Thread(target=self.follow, daemon=True).start()
        self.say(f"z {self.want[0]} {self.want[1]} {self.dpi}")
        self.say("g")
        self.run(["pntshell.exe"])

    def say(self, line):
        with self.send_lock:
            try:
                self.s.sendall(line.encode("utf-8", "replace") + b"\n")
            except OSError:
                pass

    def run(self, program):
        self.say("r\t" + "\t".join(program))

    def open(self, path):
        self.run(["pntshell.exe", "open", "Z:" + os.path.realpath(path).replace("/", "\\")])

    def end(self):
        if self.there and not self.ended:
            self.run(["pntshell.exe", "end"])
        else:
            self.kill()

    def kill(self):
        try:
            os.killpg(self.kernel, signal.SIGTERM)
        except OSError:
            pass

    def look(self):
        """Whether anybody sees the picture: Windows composes none otherwise. One at a time, or a viewer that leaves while
        another one comes would have the last word."""
        with self.look_lock:
            now = bool(self.clients)
            if not self.idle_hide or now == self.seen or not self.there:
                return
            self.seen = now
            # No "g" with it: the kernel counts one for each of its "d". One too many, and it takes the count for that of a
            # display that has stopped: it waits for a second, and from then on draws into the picture while it is read here.
            self.say(f"z {self.want[0]} {self.want[1]} {self.dpi}" if now else "z 0 0")

    def resize(self, w, h):
        """What a viewer asks the screen to be. Returns whether it is taken at all."""
        if not self.viewer_resize:
            return False
        if self.auto_scale and w > self.hidpi_width:
            w, h = w // 2, h // 2
        if w * h > self.max_pixels:
            f = (self.max_pixels / (w * h)) ** 0.5
            w, h = int(w * f), int(h * f)
        w, h = min(4096, max(640, w)) & ~1, min(4096, max(400, h)) & ~1
        if (w, h) != self.want:
            self.want = (w, h)
            self.say(f"z {w} {h} {self.dpi}")
        return True

    # -- what the kernel says --
    def follow(self):
        buf = b""
        fds = []
        while True:
            try:
                data, got, _, _ = socket.recv_fds(self.s, 1 << 16, 4)
            except OSError:
                break
            if not data:
                break
            fds += got
            buf += data
            *lines, buf = buf.split(b"\n")
            for raw in lines:
                line = raw.decode("utf-8", "replace")
                if line.startswith("f ") and fds:
                    self.frame(line, fds.pop(0))
                else:
                    self.line(line)
        with self.lock:
            self.ended = True
            self.lock.notify_all()
        for c in list(self.clients):
            c.wake()

    def frame(self, line, fd):
        try:
            w, h, stride, start = map(int, line.split()[1:5])
            size = os.fstat(fd).st_size
            memory = mmap.mmap(fd, size, mmap.MAP_SHARED, mmap.PROT_READ)
        finally:
            os.close(fd)
        view = np.frombuffer(memory, np.uint8, stride * h, start).reshape(h, stride)[:, :w * 4].reshape(h, w, 4)
        with self.lock:
            self.memory, self.view = memory, view
            self.shadow = view.copy()
            self.view32, self.shadow32 = (a.view(np.uint32)[:, :, 0] for a in (view, self.shadow))   # a pixel as one number
            self.size = (w, h)
            self.generation += 1
            self.lock.notify_all()
        for c in list(self.clients):
            c.wake()

    def line(self, line):
        if line.startswith("d "):
            try:
                x, y, w, h = map(int, line.split()[1:5])
            except ValueError:
                return
            sw, sh = self.size
            x, y = max(0, x), max(0, y)
            w, h = min(w, sw - x), min(h, sh - y)
            if w > 0 and h > 0 and self.shadow is not None:
                with self.lock:
                    self.stats["frames"] += 1
                    self.stats["pixels"] += w * h
                    # Read once. The kernel waits for the "g", but for a second at most, and what it drew between two looks
                    # would be taken for sent.
                    new = self.view32[y:y + h, x:x + w].copy()
                    copy, rects = self.what_changed(x, y, self.shadow32[y:y + h, x:x + w], new)
                    self.shadow32[y:y + h, x:x + w] = new
                    if copy or rects:   # with the lock: a viewer's picture is the shadow of some moment, or a copy in it would go wrong
                        for c in list(self.clients):
                            c.damage(copy, rects)
            # The next picture is composed once this one was taken: so many a second, and no more.
            wait = self.last_given + 1 / self.fps - time.monotonic()
            if wait > 0:
                time.sleep(wait)
            self.last_given = time.monotonic()
            self.say("g")
        elif line.startswith("c "):   # the pointer, as the picture that comes next knows it
            try:
                self.points = (self.points + [tuple(map(int, line.split()[1:3]))])[-5:]
            except ValueError:
                pass
        elif line.startswith("q "):
            try:
                self.cursor = int(line.split()[1])
            except ValueError:
                return
            for c in list(self.clients):
                c.wake()
        elif line.startswith("h "):
            self.there = True
            for p in self.programs:
                self.open(p) if os.path.exists(p) else self.run([p])
            self.look()
        elif line.startswith("p "):
            text, i, t = line[2:], 0, []
            while i < len(text):
                if text[i] == "\\" and i + 1 < len(text):
                    i += 1
                    t.append("\n" if text[i] == "n" else text[i])
                else:
                    t.append(text[i])
                i += 1
            self.clip = "".join(t)
            for c in list(self.clients):
                c.cut(self.clip)
        elif line.startswith("x"):
            with self.lock:
                self.ended = True
        elif line.startswith("s "):
            print("[a1] Windows says:", line[2:], flush=True)

    def what_changed(self, x, y, old, new):
        """What a viewer needs for the part that the kernel says changed: (x, y, w, h, from x, from y) of a piece that only
        moved, or None, and the boxes that are new. The kernel's part is the union of all that programs drew again, which is often
        more than what looks different: a window that is dragged or a page that scrolls is the same picture at another place."""
        h, w = new.shape
        copy = None
        if self.copies and w * h >= 40000 and any(ENC_COPY_RECT in c.encodings for c in self.clients):
            # A window follows the pointer, but a picture or two behind it: any two of the last places may be the ones.
            p = self.points
            ways = {(a[0] - b[0], a[1] - b[1]) for i, a in enumerate(p) for b in p[:i]}
            # Once one was found, the part that changed tells: it is as large as the window with its shadow, and the way it went.
            ax, ay = w - self.dragged[0], h - self.dragged[1]
            if 0 <= ax < 400 and 0 <= ay < 400:
                ways |= {(sx * ax, sy * (ay + near)) for sx in (1, -1) for sy in (1, -1) for near in (-1, 0, 1)}
            ways.add((0, scrolled(old, new)))
            ways.discard((0, 0))
            # An empty area looks the same wherever it went, so the sample does not always tell the right one from its neighbours.
            for score, way in sorted(((alike(old, new, *way), way) for way in ways), reverse=True)[:4]:
                box = same_moved(old, new, *way) if score > 0.5 else None
                if box and (not copy or box[2] * box[3] > copy[2] * copy[3]):
                    copy, by = box, way
                if copy and copy[2] * copy[3] > w * h * 3 // 4:
                    break
        if not copy:
            box = changed_box(old, new)
            return None, [(x + box[0], y + box[1], box[2], box[3])] if box else []
        cx, cy, cw, ch = copy
        self.dragged = (w - abs(by[0]), h - abs(by[1]))
        rects = []
        for bx, by_, bw, bh in ((0, 0, w, cy), (0, cy + ch, w, h - cy - ch), (0, cy, cx, ch), (cx + cw, cy, w - cx - cw, ch)):
            if bw > 0 and bh > 0:
                box = changed_box(old[by_:by_ + bh, bx:bx + bw], new[by_:by_ + bh, bx:bx + bw])
                if box:
                    rects.append((x + bx + box[0], y + by_ + box[1], box[2], box[3]))
        self.stats["copied"] = self.stats.get("copied", 0) + cw * ch
        return (x + cx, y + cy, cw, ch, x + cx - by[0], y + cy - by[1]), rects

    def give_clip(self, text):
        if not self.there or not text or text == self.clip or len(text) > 1 << 20:
            return
        self.clip = text
        self.say("p " + text.replace("\\", "\\\\").replace("\r\n", "\n").replace("\r", "\n").replace("\n", "\\n"))

    def bmp(self, path):
        with self.lock:
            if self.shadow is None:
                return False
            h, w = self.shadow.shape[:2]
            data = self.shadow.tobytes()
        if path.lower().endswith(".png"):
            rows = np.zeros((h, 1 + w * 3), np.uint8)   # a 0 before each row: no filter
            rows[:, 1:] = np.frombuffer(data, np.uint8).reshape(h, w, 4)[:, :, 2::-1].reshape(h, w * 3)
            with open(path, "wb") as f:
                f.write(b"\x89PNG\r\n\x1a\n")
                for kind, part in ((b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)), (b"IDAT", zlib.compress(rows.tobytes(), 6)), (b"IEND", b"")):
                    f.write(struct.pack(">I", len(part)) + kind + part + struct.pack(">I", zlib.crc32(kind + part)))
            return True
        with open(path, "wb") as f:
            f.write(b"BM" + struct.pack("<IHHI", 54 + len(data), 0, 0, 54) + struct.pack("<IiiHHIIiiII", 40, w, -h, 1, 32, 0, len(data), 2835, 2835, 0, 0))
            f.write(data)
        return True


class Client:
    def __init__(self, windows, sock, password):
        self.windows, self.sock, self.password = windows, sock, password
        self.cond = threading.Condition()
        self.send_lock = threading.Lock()
        self.wanted = False
        self.dirty = []
        self.copies = []              # pieces that moved, one after the other, before all that is in dirty
        self.full = True
        self.closed = False
        self.encodings = []
        self.bpp, self.big, self.shifts, self.maxes, self.depth = 32, False, (16, 8, 0), (255, 255, 255), 24
        self.size = (0, 0)
        self.generation = -1
        self.shape = None
        self.streams = [compressor() for _ in range(2)]
        self.buttons, self.at = 0, (0, 0)
        self.text = None     # the clipboard of Windows, to be sent
        self.down = {}
        self.mods = set()
        self.answer = None   # to a viewer that asked for a size

    def recv(self, n):
        buf = bytearray()
        while len(buf) < n:
            chunk = self.sock.recv(n - len(buf))
            if not chunk:
                raise EOFError
            buf += chunk
        return bytes(buf)

    def send(self, data):
        with self.send_lock:
            self.sock.sendall(data)
        self.windows.stats["bytes"] += len(data)

    def wake(self):
        with self.cond:
            self.cond.notify_all()

    def damage(self, copy, rects):
        with self.cond:
            if copy and not self.full:
                x, y, cw, ch, fx, fy = copy
                if ENC_COPY_RECT in self.encodings and len(self.copies) < 8:
                    # What the viewer does not have yet of the piece goes with it: the same boxes, moved as it is.
                    for bx, by, bw, bh in list(self.dirty):
                        x0, y0, x1, y1 = max(bx, fx), max(by, fy), min(bx + bw, fx + cw), min(by + bh, fy + ch)
                        if x1 > x0 and y1 > y0:
                            self.dirty.append((x0 + x - fx, y0 + y - fy, x1 - x0, y1 - y0))
                    self.copies.append(copy)
                else:
                    self.dirty.append(copy[:4])
            self.dirty += rects
            if len(self.dirty) > 64:
                self.dirty = unite(self.dirty, 1)
            self.cond.notify_all()

    def cut(self, text):
        """Left to this viewer's own thread: the one that calls is the kernel's, and a viewer that takes nothing would hold up all."""
        with self.cond:
            self.text = text
            self.cond.notify_all()

    def handshake(self):
        self.send(b"RFB 003.008\n")
        line = self.recv(12)
        try:
            minor = int(line[8:11])
        except ValueError:
            return False
        kind = 2 if self.password else 1
        if minor >= 7:
            self.send(bytes([1, kind]))
            if self.recv(1)[0] != kind:
                return False
        else:
            self.send(struct.pack(">I", kind))
        if kind == 2:
            import hmac
            challenge = os.urandom(16)
            self.send(challenge)
            if not hmac.compare_digest(self.recv(16), vnc_auth_response(self.password, challenge)):
                self.send(struct.pack(">I", 1))
                if minor >= 8:
                    reason = b"Authentication failed"
                    self.send(struct.pack(">I", len(reason)) + reason)
                time.sleep(1.0)
                return False
            self.send(struct.pack(">I", 0))
        elif minor >= 8:
            self.send(struct.pack(">I", 0))
        self.recv(1)
        w = self.windows
        with w.lock:
            end = time.monotonic() + 60
            while w.shadow is None and not w.ended and time.monotonic() < end:
                w.lock.wait(1)
            self.size = w.size if w.shadow is not None else w.want
            self.generation = w.generation
        name = b"Win11-OCI-A1"
        self.send(struct.pack(">HHBBBBHHHBBB3xI", self.size[0], self.size[1], 32, 24, 0, 1, 255, 255, 255, 16, 8, 0, len(name)) + name)
        return True

    # -- viewer to Windows --
    def read_loop(self):
        w = self.windows
        while True:
            kind = self.recv(1)[0]
            if kind == 0:
                bpp, depth, big, true, rm, gm, bm, rs, gs, bs = struct.unpack(">BBBBHHHBBB", self.recv(19)[3:16])
                if not true or bpp != 32 or (rm, gm, bm) != (255, 255, 255):
                    raise EOFError("only 32 bits a pixel")
                with self.cond:
                    self.bpp, self.depth, self.big, self.shifts, self.maxes = bpp, depth, bool(big), (rs, gs, bs), (rm, gm, bm)
                    self.full, self.shape = True, None
            elif kind == 2:
                (n,) = struct.unpack(">xH", self.recv(3))
                with self.cond:
                    self.encodings = list(struct.unpack(f">{n}i", self.recv(4 * n)))
                    self.shape = None
                    if ENC_EXT_DESKTOP_SIZE in self.encodings and self.answer is None:
                        self.answer = (0, 0)
            elif kind == 3:
                incremental = self.recv(9)[0]
                with self.cond:
                    self.wanted = True
                    if not incremental:
                        self.full = True
                    self.cond.notify_all()
            elif kind == 4:
                down, keysym = struct.unpack(">BxxI", self.recv(7))
                self.key(keysym, bool(down))
            elif kind == 5:
                mask, x, y = struct.unpack(">BHH", self.recv(5))
                self.pointer(mask, x, y)
            elif kind == 6:
                (n,) = struct.unpack(">3xI", self.recv(7))
                if n > 1 << 20:
                    raise EOFError("a clipboard of more than 1 MB")
                w.give_clip(self.recv(n).decode("latin-1"))
            elif kind == 251:  # SetDesktopSize
                width, height, screens = struct.unpack(">xHHBx", self.recv(7))
                self.recv(16 * screens)
                taken = w.resize(width, height)
                with self.cond:
                    self.answer = (1, 0 if taken else 1)  # 1: "resize is administratively prohibited"
                    self.cond.notify_all()
            else:
                raise EOFError(f"unknown message {kind}")

    def key(self, keysym, down):
        w = self.windows
        if not down:
            vk = self.down.pop(keysym, 0)
            if vk:
                self.mods.discard(vk)
                w.say(f"k {vk} 0")
            return
        vk = VK.get(keysym, 0)
        char = keysym if 0x20 <= keysym <= 0x7E or 0xA0 <= keysym <= 0xFF else keysym - 0x1000000 if 0x1000100 <= keysym <= 0x110FFFF else 0
        if not vk:
            if char and not self.mods:
                w.say("t " + chr(char))
            return
        self.down[keysym] = vk
        if vk in (CTRL, ALT, START):
            self.mods.add(vk)
        if char and char <= 0xFFFF and not self.mods and types(vk):
            w.say(f"k {vk} 1 {char}")
        else:
            w.say(f"k {vk} 1")

    def pointer(self, mask, x, y):
        w = self.windows
        pressed = mask & ~self.buttons
        for bit, line in ((8, "w 120"), (16, "w -120"), (32, "h -120"), (64, "h 120")):
            if pressed & bit:
                w.say(line)
        held = (mask & 1) | ((mask & 4) >> 1) | ((mask & 2) << 1)  # left, right, middle as Windows counts them
        w.say(f"m {x} {y} {held}")
        self.buttons, self.at = mask, (x, y)

    # -- Windows to viewer --
    def layout(self):
        """The order of a pixel's bytes for this viewer, as an index into B, G, R, X."""
        at = {16: 2, 8: 1, 0: 0, 24: 3}
        try:
            r, g, b = (at[s] for s in self.shifts)
        except KeyError:
            raise EOFError("pixel layout not supported")
        order = [3, 3, 3, 3]
        order[r], order[g], order[b] = 2, 1, 0   # byte positions little-endian: red's byte holds R (index 2 of BGRX), ...
        return order[::-1] if self.big else order

    def pixels(self, part):
        order = self.layout()
        return part.tobytes() if order == [0, 1, 2, 3] else part[:, :, order].tobytes()

    def encode(self, part, x, y):
        h, w = part.shape[:2]
        head = struct.pack(">HHHH", x, y, w, h)
        if ENC_TIGHT in self.encodings and self.depth == 24 and w <= 2048:
            flat = part.reshape(-1, 4)
            first = flat[0]
            if w * h <= 1 << 16 and not (flat != first).any():
                return head + struct.pack(">i", ENC_TIGHT) + b"\x80" + bytes((int(first[2]), int(first[1]), int(first[0])))
            # A colour at a time: an index with a step of -1 copies pixel by pixel, which took eight times as long.
            planes = np.empty((h, w, 3), np.uint8)
            planes[:, :, 0], planes[:, :, 1], planes[:, :, 2] = part[:, :, 2], part[:, :, 1], part[:, :, 0]
            rgb = planes.tobytes()
            if len(rgb) < 12:
                return head + struct.pack(">i", ENC_TIGHT) + b"\x00" + rgb
            z = self.streams[0]
            data = z.compress(rgb) + z.flush(zlib.Z_SYNC_FLUSH)
            return head + struct.pack(">i", ENC_TIGHT) + b"\x00" + compact(len(data)) + data
        if ENC_ZLIB in self.encodings:
            z = self.streams[1]
            data = z.compress(self.pixels(part)) + z.flush(zlib.Z_SYNC_FLUSH)
            return head + struct.pack(">iI", ENC_ZLIB, len(data)) + data
        return head + struct.pack(">i", ENC_RAW) + self.pixels(part)

    def screen(self, reason, status, w, h):
        return struct.pack(">HHHHi", reason, status, w, h, ENC_EXT_DESKTOP_SIZE) + struct.pack(">B3xIHHHHI", 1, 1, 0, 0, w, h, 0)

    def write_loop(self):
        w = self.windows
        gap = 1.0 / w.fps
        while not self.closed and not w.ended:
            began = time.monotonic()
            with self.cond:
                while not self.closed and not w.ended and self.text is None and not (
                        self.wanted and (self.dirty or self.copies or self.full or self.generation != w.generation or self.answer is not None
                                         or (self.shape != w.cursor and ENC_CURSOR in self.encodings))):
                    self.cond.wait(1.0)
                if self.closed or w.ended:
                    return
                text, self.text = self.text, None
            if text is not None:
                data = text.encode("latin-1", "replace")
                self.send(struct.pack(">B3xI", 3, len(data)) + data)
                continue
            rects, alone = [], False
            with w.lock:
                with self.cond:   # in one with the pixels: nothing is drawn between the list and them
                    dirty, self.dirty = self.dirty, []
                    copies, self.copies = self.copies, []
                    full, self.full = self.full, False
                    answer, self.answer = self.answer, None
                    self.wanted = False
                sw, sh = w.size
                if self.generation != w.generation or (sw, sh) != self.size:
                    self.generation = w.generation
                    if (sw, sh) != self.size:
                        if ENC_EXT_DESKTOP_SIZE in self.encodings:
                            rects.append(self.screen(0, 0, sw, sh))
                            answer = None
                        elif ENC_DESKTOP_SIZE in self.encodings:
                            rects.append(struct.pack(">HHHHi", 0, 0, sw, sh, ENC_DESKTOP_SIZE))
                        else:
                            raise EOFError("the screen changed its size and the viewer cannot follow")
                        self.size = (sw, sh)
                        alone = True
                    full = True
                if answer is not None:
                    rects.append(self.screen(answer[0], answer[1], sw, sh))
                if not full:
                    rects += [struct.pack(">HHHHiHH", *c[:4], ENC_COPY_RECT, *c[4:]) for c in copies]
                boxes = [(0, 0, sw, sh)] if full else unite(dirty)
                if alone:
                    # The size goes alone and the picture with the next update, as from TigerVNC: of pixels in the same
                    # update, Guacamole's guacd 1.6.0 was seen not to show some that are outside the old size.
                    boxes = []
                    with self.cond:
                        self.full = True
                parts = []
                for x, y, bw, bh in boxes:
                    bw, bh = min(bw, sw - x), min(bh, sh - y)
                    for at in range(0, max(bw, 0), 2048):  # Tight takes no rectangle wider than 2048
                        if bh > 0:
                            parts.append((w.shadow[y:y + bh, x + at:x + min(bw, at + 2048)].copy(), x + at, y))
            for part, x, y in parts:
                rects.append(self.encode(part, x, y))
            if self.shape != w.cursor and ENC_CURSOR in self.encodings:
                self.shape = w.cursor
                if self.shape == 0:
                    rects.append(struct.pack(">HHHHi", 0, 0, 0, 0, ENC_CURSOR))
                else:
                    hx, hy, cw, ch, pixels, mask = cursor_picture(self.shape)
                    rects.append(struct.pack(">HHHHi", hx, hy, cw, ch, ENC_CURSOR) + self.pixels(pixels) + mask)
            if not rects:
                with self.cond:
                    self.wanted = True
                continue
            self.send(struct.pack(">BxH", 0, len(rects)) + b"".join(rects))
            w.stats["updates"] += 1
            left = gap - (time.monotonic() - began)
            if left > 0:
                time.sleep(left)

    def run(self):
        w = self.windows
        joined = False
        late = threading.Timer(60 + 30, self.hang_up)   # a stranger who sends a byte now and then; Windows may take the 60 to start
        late.daemon = True
        late.start()
        try:
            self.sock.settimeout(30)
            if not self.handshake():
                return
            late.cancel()
            self.sock.settimeout(None)
            w.clients.append(self)
            joined = True
            w.look()
            if w.clip:
                self.cut(w.clip)
            threading.Thread(target=self.writer, daemon=True).start()
            self.read_loop()
        except (EOFError, OSError, struct.error):
            pass
        finally:
            late.cancel()
            self.closed = True
            self.wake()
            for vk in self.down.values():
                w.say(f"k {vk} 0")
            if self.buttons & 7:   # gone in the middle of a drag
                w.say(f"m {self.at[0]} {self.at[1]} 0")
            if joined:
                w.clients.remove(self)
                w.look()
            try:
                self.sock.close()
            except OSError:
                pass

    def writer(self):
        try:
            self.write_loop()
        except (EOFError, OSError):
            pass
        finally:
            self.closed = True
            self.hang_up()

    def hang_up(self):
        try:
            self.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass


class WebSocket:
    """The server's end of a browser's WebSocket, used like the socket of a VNC viewer: what noVNC sends and gets, in binary frames."""

    def __init__(self, sock):
        self.sock, self.got, self.lock = sock, bytearray(), threading.Lock()
        self.settimeout, self.shutdown, self.close = sock.settimeout, sock.shutdown, sock.close

    def exactly(self, n):
        data = bytearray()
        while len(data) < n:
            part = self.sock.recv(n - len(data))
            if not part:
                raise EOFError
            data += part
        return data

    def frame(self, kind, data):
        n = len(data)
        head = struct.pack(">BB", 0x80 | kind, n) if n < 126 else struct.pack(">BBH", 0x80 | kind, 126, n) if n < 1 << 16 else struct.pack(">BBQ", 0x80 | kind, 127, n)
        with self.lock:
            self.sock.sendall(head + data)

    def recv(self, n):
        while not self.got:
            first, size = self.exactly(2)
            length = size & 0x7F
            if length == 126:
                (length,) = struct.unpack(">H", self.exactly(2))
            elif length == 127:
                (length,) = struct.unpack(">Q", self.exactly(8))
            kind = first & 15
            # A browser always masks. noVNC sends 10 KB at most in one, and the longest message that is taken is 1 MB of clipboard.
            if not size & 0x80 or length > (125 if kind & 8 else 1 << 21):
                return b""
            mask = self.exactly(4)
            data = self.exactly(length)
            key = bytes(mask) * (length // 4 + 1)
            data = (int.from_bytes(data, "little") ^ int.from_bytes(key[:length], "little")).to_bytes(length, "little")
            if kind == 8:
                return b""
            if kind == 9:
                self.frame(10, data)
            elif kind in (0, 1, 2):
                self.got += data
        data = bytes(self.got[:n])
        del self.got[:n]
        return data

    def sendall(self, data):
        self.frame(2, data)


TYPES = {"html": "text/html; charset=utf-8", "js": "text/javascript", "css": "text/css", "json": "application/json", "svg": "image/svg+xml",
         "png": "image/png", "ico": "image/x-icon", "woff": "font/woff", "woff2": "font/woff2", "ttf": "font/ttf", "oga": "audio/ogg", "mp3": "audio/mpeg"}


def pages(folder):
    """name -> file of all that is served. A request only chooses among these names: no path is made from what it says."""
    found = {}
    for at, _, files in os.walk(folder, followlinks=True):
        for f in files:
            path = os.path.join(at, f)
            if os.path.isfile(path):
                found[os.path.relpath(path, folder)] = path
    return found


def welcome(heads):
    """Whether the page that opens the WebSocket is this server's. Any page in the same browser can open one to 127.0.0.1, and
    the browser does not stop it: it only says in Origin where the page is from. A1_WEB_ORIGINS: other names, or *, for a
    proxy that changes Host."""
    origin = heads.get("origin", "").lower()
    if not origin:   # not a browser
        return True
    name = origin.partition("://")[2]
    more = os.environ.get("A1_WEB_ORIGINS", "").lower().replace(",", " ").split()
    return bool(name) and name in (heads.get("host", "").lower(), heads.get("x-forwarded-host", "").lower()) or "*" in more or origin in more or name in more


def browser(windows, sock, password, files):
    """One connection of a browser: noVNC's files, or its WebSocket. Without a process of websockify for it, which took 21 MB."""
    import base64
    import hashlib
    from urllib.parse import unquote
    try:
        data, end = b"", time.monotonic() + 15
        while b"\r\n\r\n" not in data:
            sock.settimeout(max(0.1, end - time.monotonic()))
            part = sock.recv(4096)
            if not part or len(data) > 1 << 15 or time.monotonic() > end:
                return sock.close()
            data += part
        sock.settimeout(None)   # from here accept()'s limit holds: 30 s in which nothing is taken
        lines = data.split(b"\r\n\r\n")[0].decode("latin-1").split("\r\n")
        words = lines[0].split(" ")
        heads = {k.strip().lower(): v.strip() for k, _, v in (line.partition(":") for line in lines[1:])}

        def answer(status, kind="text/plain", body=b"", more=""):
            head = f"HTTP/1.1 {status}\r\nContent-Length: {len(body)}\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\nContent-Type: {kind}\r\n{more}\r\n"
            sock.sendall(head.encode("latin-1") + (body if words[0] == "GET" else b""))
            sock.close()
        if "websocket" in heads.get("upgrade", "").lower() and "sec-websocket-key" in heads:
            if not password and not welcome(heads):
                print(f"[a1] a page of {heads['origin'][:200]!r} asked for the screen and was refused. If that is your proxy's name: A1_WEB_ORIGINS, or a password (A1_VNC_PASSWORD)", flush=True)
                return answer("403 Forbidden")
            accept = base64.b64encode(hashlib.sha1((heads["sec-websocket-key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode()
            kinds = [p.strip() for p in heads.get("sec-websocket-protocol", "").split(",")]
            sock.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept +
                          ("\r\nSec-WebSocket-Protocol: binary" if "binary" in kinds else "") + "\r\n\r\n").encode())
            return Client(windows, WebSocket(sock), password).run()
        if words[0] not in ("GET", "HEAD") or len(words) < 2:
            return answer("405 Method Not Allowed")
        file = files.get(unquote(words[1].split("?")[0]).lstrip("/") or "index.html")
        if not file:
            return answer("404 Not Found")
        with open(file, "rb") as f:
            stat = os.fstat(f.fileno())
            tag = f'"{stat.st_mtime_ns:x}-{stat.st_size:x}"'
            same = heads.get("if-none-match") == tag
            body = b"" if same else f.read()
        answer("304 Not Modified" if same else "200 OK", TYPES.get(file.rsplit(".", 1)[-1], "application/octet-stream"), body,
               f"Cache-Control: no-cache\r\nETag: {tag}\r\n")
    except (OSError, EOFError, ValueError):
        sock.close()


def control(windows):
    """Commands from "vnc_host.py open ..." and the like, over a socket that only this container has."""
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.bind(CONTROL)
    s.listen(8)
    while True:
        c, _ = s.accept()
        try:
            c.settimeout(10)
            words = c.makefile().readline().rstrip("\n").split("\t")
            verb, rest = words[0], words[1:]
            answer = "ok"
            if verb == "open":
                for p in rest:
                    windows.open(p)
            elif verb == "run":
                # Through the desktop, as Start does it: a console program then gets a window.
                windows.run(["pntshell.exe", "run", rest[0]] + ([" ".join(rest[1:])] if rest[1:] else []))
            elif verb == "raw":
                windows.run(rest)
            elif verb == "end":
                windows.end()
            elif verb == "shot":
                answer = "ok" if windows.bmp(rest[0]) else "no picture yet"
            elif verb == "stats":
                answer = json.dumps({**windows.stats, "size": windows.size, "viewers": len(windows.clients), "there": windows.there, "seen": windows.seen})
            else:
                answer = "unknown"
            c.sendall(answer.encode() + b"\n")
        except (OSError, IndexError):
            pass
        finally:
            c.close()


def ask(words):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        s.connect(CONTROL)
    except OSError:
        print("Windows is not running here (A1_VIEWER=direct).", file=sys.stderr)
        return 1
    s.sendall("\t".join(words).encode() + b"\n")
    print(s.makefile().readline().rstrip("\n"))
    return 0


def listen(windows, listener, password, web=None, web_port=8080):
    """Takes viewers at the listener, and browsers at web_port when there is a folder with noVNC's files."""
    def accept(listener, serve_one):
        while True:
            try:
                sock, _ = listener.accept()
                # A viewer whose computer sleeps or is gone is noticed, and one that takes nothing for 30 seconds is let go.
                for level, name, value in ((socket.IPPROTO_TCP, socket.TCP_NODELAY, 1), (socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1),
                                           (socket.IPPROTO_TCP, socket.TCP_KEEPIDLE, 60), (socket.IPPROTO_TCP, socket.TCP_KEEPINTVL, 15),
                                           (socket.IPPROTO_TCP, socket.TCP_KEEPCNT, 4), (socket.SOL_SOCKET, socket.SO_SNDTIMEO, struct.pack("ll", 30, 0))):
                    sock.setsockopt(level, name, value)
            except OSError:
                time.sleep(0.1)   # one that was gone before it was taken, or no more files to open: the next may do
                continue
            threading.Thread(target=serve_one, args=(sock,), daemon=True).start()
    threading.Thread(target=accept, args=(listener, lambda sock: Client(windows, sock, password).run()), daemon=True).start()
    if web:
        files = pages(web)
        door = socket.create_server(("0.0.0.0", web_port))
        threading.Thread(target=accept, args=(door, lambda sock: browser(windows, sock, password, files)), daemon=True).start()
        return door


def serve(programs):
    windows = Windows(programs)
    password = os.environ.pop("A1_VNC_PASSWORD", "")
    listener = socket.create_server(("0.0.0.0", int(os.environ.get("A1_VNC_PORT", "5900"))))
    windows.begin()
    threading.Thread(target=control, args=(windows,), daemon=True).start()
    listen(windows, listener, password, os.environ.get("A1_WEB"), int(os.environ.get("A1_WEB_PORT", "8080")))

    stopping = []
    signal.signal(signal.SIGTERM, lambda *_: stopping.append(time.monotonic()))
    signal.signal(signal.SIGINT, lambda *_: stopping.append(time.monotonic()))
    asked = False
    while True:
        pid, status = os.waitpid(windows.kernel, os.WNOHANG)
        if pid:
            break
        if stopping and not asked:
            asked = True
            windows.end()
        if stopping and time.monotonic() - stopping[0] > float(os.environ.get("A1_STOP_SECONDS", "20")):
            windows.kill()
        time.sleep(0.2)
    windows.kill()
    return 0 if stopping or os.WIFEXITED(status) and os.WEXITSTATUS(status) == 0 else 1


def main():
    a = sys.argv[1:]
    if not a or a[0] in ("-h", "--help"):
        print(__doc__)
        return 0
    if a[0] == "serve":
        return serve(a[1:])
    if a[0] == "open":
        return ask(["open"] + [os.path.realpath(p) for p in a[1:]])
    if a[0] in ("run", "raw", "end", "shot", "stats"):
        return ask(a)
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
