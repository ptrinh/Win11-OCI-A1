#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tries docker/vnc_host.py without Windows: this program plays PocketNT's kernel, which gives the picture, and the viewers.

  docker run --rm --entrypoint python3 -v $PWD/docker:/t:ro IMAGE /t/test_vnc_host.py

It needs Linux, Python and numpy, and says "ok" for each thing that holds.
"""
import base64
import mmap
import os
import random
import socket
import struct
import sys
import tempfile
import threading
import time

os.environ["A1_FPS"] = "240"
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import measure
import vnc_host as v

W, H = 1000, 700
failed = 0


def says(what, good, more=""):
    global failed
    failed += not good
    print("ok  " if good else "FAIL", what, more, flush=True)


class Kernel:
    """The kernel's end of the socket: a picture in memory that both have, and the lines that say what changed."""

    def __init__(self, windows, seen):
        self.windows, self.heard, self.rng = windows, [], np.random.default_rng(5)
        self.told = self.taken = 0
        windows.s, self.s = socket.socketpair()
        threading.Thread(target=windows.follow, daemon=True).start()
        threading.Thread(target=self.hear, daemon=True).start()
        self.picture(W, H)
        self.say("h 1")
        wait(lambda: windows.there)

    def hear(self):
        for line in self.s.makefile():
            self.heard.append(line.rstrip("\n"))
            self.taken += line == "g\n"

    def say(self, line):
        self.s.sendall(line.encode() + b"\n")

    def picture(self, w, h):
        fd = os.memfd_create("picture")
        os.ftruncate(fd, w * h * 4)
        self.px = np.frombuffer(mmap.mmap(fd, w * h * 4), np.uint8).reshape(h, w, 4)
        self.px[:] = (self.rng.integers(0, 4, (h, w, 4)) * 60).astype(np.uint8)
        socket.send_fds(self.s, [f"f {w} {h} {w * 4} 0\n".encode()], [fd])
        os.close(fd)
        wait(lambda: self.windows.size == (w, h))

    def changed(self, x, y, w, h):
        n = self.windows.stats["frames"]
        self.told += 1
        self.say(f"d {x} {y} {w} {h}")
        wait(lambda: self.windows.stats["frames"] > n)


def wait(until, seconds=10):
    end = time.monotonic() + seconds
    while not until():
        if time.monotonic() > end:
            return False
        time.sleep(0.005)
    return True


def viewer(port, **more):
    x = measure.Viewer(port=port, encoding=7, **more)
    x.start()
    return x


def same(x, kernel):
    """Whether the viewer's picture becomes the kernel's."""
    h, w = kernel.px.shape[:2]
    return wait(lambda: x.canvas is not None and len(x.canvas) == w * h * 4
                and np.array_equal(np.frombuffer(bytes(x.canvas), np.uint8).reshape(h, w, 4)[:, :, :3], kernel.px[:, :, :3]), 5)


def ask(port, text, headers=""):
    s = socket.create_connection(("127.0.0.1", port))
    s.settimeout(5)
    s.sendall((text + "\r\nHost: screen:8080\r\n" + headers + "\r\n").encode())
    data = b""
    try:
        while part := s.recv(65536):
            data += part
            if b" 101 " in data[:20] and b"\r\n\r\n" in data:
                return data, s
    except OSError:
        pass
    return data, s


UPGRADE = "Upgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Protocol: binary\r\nSec-WebSocket-Key: " + base64.b64encode(b"0123456789abcdef").decode() + "\r\n"


def main():
    folder = tempfile.mkdtemp()
    web = os.path.join(folder, "web")
    os.makedirs(os.path.join(web, "core"))
    for name, text in (("web/index.html", "the page"), ("web/core/rfb.js", "export default 1"), ("secret", "a secret")):
        with open(os.path.join(folder, name), "w") as f:
            f.write(text)
    windows = v.Windows([])
    kernel = Kernel(windows, True)
    rfb = socket.create_server(("127.0.0.1", 0))
    port = rfb.getsockname()[1]
    web_port = v.listen(windows, rfb, "", web, 0).getsockname()[1]
    locked = socket.create_server(("127.0.0.1", 0))
    locked_web = v.listen(windows, locked, "letmein", web, 0).getsockname()[1]
    random.seed(3)

    # -- the picture, after everything that may happen to it --
    a, b = viewer(port, keep=True), viewer(port, keep=True)
    os.environ["A1_MEASURE_COPY"] = "0"
    plain = viewer(port, keep=True)
    os.environ["A1_MEASURE_COPY"] = "1"
    says("the first picture, three viewers", same(a, kernel) and same(b, kernel) and same(plain, kernel))
    for i in range(300):
        what = random.random()
        if what < 0.4:      # a page scrolls
            x, y, w, h, by = random.randrange(200), random.randrange(150), random.randrange(300, 800), random.randrange(200, 550), random.randrange(1, 90)
            part = kernel.px[y:y + h, x:x + w]
            if random.random() < 0.5:
                part[:-by] = part[by:].copy()
                part[-by:] = kernel.rng.integers(0, 255, part[-by:].shape)
            else:
                part[by:] = part[:-by].copy()
                part[:by] = kernel.rng.integers(0, 255, part[:by].shape)
        elif what < 0.7:    # a window is dragged
            w, h, dx, dy = 400, 300, random.randrange(-60, 60), random.randrange(-60, 60)
            x0, y0 = random.randrange(100, 500), random.randrange(100, 300)
            piece = kernel.px[y0:y0 + h, x0:x0 + w].copy()
            kernel.px[y0:y0 + h, x0:x0 + w] = random.randrange(255)
            kernel.px[y0 + dy:y0 + dy + h, x0 + dx:x0 + dx + w] = piece
            kernel.say(f"c {x0} {y0}")
            kernel.say(f"c {x0 + dx} {y0 + dy}")
            x, y, w, h = min(x0, x0 + dx), min(y0, y0 + dy), w + abs(dx), h + abs(dy)
        else:               # something small is drawn
            x, y, w, h = random.randrange(900), random.randrange(600), random.randrange(1, 100), random.randrange(1, 100)
            kernel.px[y:y + h, x:x + w] = random.randrange(255)
        kernel.changed(x, y, w, h)
    says("300 changes: every viewer has the picture", same(a, kernel) and same(b, kernel) and same(plain, kernel))
    says("some of it went as copies, and none to the viewer without them", a.copied > 0 and plain.copied == 0, f"{a.copied >> 10} K pixels")
    n = a.bytes
    kernel.changed(0, 0, W, H)
    time.sleep(0.2)
    says("nothing is sent for a part that looks the same", a.bytes == n)
    kernel.picture(800, 600)
    says("another size", same(a, kernel) and same(b, kernel))

    # -- one that takes nothing --
    stuck = measure.Viewer(port=port, encoding=0)
    stuck.s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
    for _ in range(50):
        stuck.ask(0)
    time.sleep(0.5)
    for i in range(20):
        kernel.say("p " + "clipboard " * 1000 + str(i))
    kernel.px[:300] = 77
    began = time.monotonic()
    kernel.changed(0, 0, 800, 300)
    says("a viewer that takes nothing holds up no other one", same(a, kernel) and time.monotonic() - began < 2, f"{time.monotonic() - began:.2f} s")

    # -- one that is gone in the middle of a drag --
    rough = viewer(port)
    wait(lambda: rough.frames)
    rough.pointer(50, 60, 1)
    wait(lambda: "m 50 60 1" in kernel.heard)
    rough.s.shutdown(socket.SHUT_RDWR)
    says("its button is let go", wait(lambda: "m 50 60 0" in kernel.heard))
    x = viewer(port)
    wait(lambda: x.frames)
    x.s.sendall(struct.pack(">B3xI", 6, 1 << 31))
    says("a clipboard of 2 GB is not waited for", wait(lambda: not x.is_alive()))

    # -- the web's side --
    data, _ = ask(web_port, "GET / HTTP/1.1")
    says("the page", data.startswith(b"HTTP/1.1 200") and data.endswith(b"the page"))
    tag = data.split(b"ETag: ")[1].split(b"\r\n")[0].decode()
    says("the page again", ask(web_port, "GET / HTTP/1.1", f"If-None-Match: {tag}\r\n")[0].startswith(b"HTTP/1.1 304"))
    data, _ = ask(web_port, "GET /core/rfb.js?v=1 HTTP/1.1")
    says("a script, with its type", b"text/javascript" in data and data.endswith(b"export default 1"))
    for path in ("/../secret", "/core/../../secret", "/%2e%2e/secret", "/..%2fsecret", "//" + folder + "/secret", "/%2f" + folder + "/secret", "/core/%00", "/core", "/nothing"):
        data, _ = ask(web_port, f"GET {path} HTTP/1.1")
        says(f"not outside the folder: {path[:24]}", data.startswith(b"HTTP/1.1 404") and b"a secret" not in data)
    says("only GET and HEAD", ask(web_port, "POST / HTTP/1.1")[0].startswith(b"HTTP/1.1 405"))
    says("endless headers are cut", b"200" not in ask(web_port, "GET / HTTP/1.1", "X: " + "y" * 200000 + "\r\n")[0])
    says("a page from elsewhere does not get the screen", ask(web_port, "GET /websockify HTTP/1.1", UPGRADE + "Origin: http://elsewhere.example\r\n")[0].startswith(b"HTTP/1.1 403"))
    os.environ["A1_WEB_ORIGINS"] = "elsewhere.example"
    says("unless it is named", ask(web_port, "GET /websockify HTTP/1.1", UPGRADE + "Origin: http://elsewhere.example\r\n")[0].startswith(b"HTTP/1.1 101"))
    data, s = ask(web_port, "GET /websockify HTTP/1.1", UPGRADE + "Origin: http://screen:8080\r\n")
    says("its own page does", b"HZnQ7w4yyq2OFYq3BHnQZcZ9dhQ=" in data or data.startswith(b"HTTP/1.1 101"))
    says("the server speaks first", (data.split(b"\r\n\r\n")[1] or s.recv(100))[:1] == b"\x82")
    s.sendall(struct.pack(">BBQ", 0x82, 0xFF, 1 << 40) + b"\0" * 4)
    says("a frame of 1 TB ends the connection", ended(s))
    data, s = ask(locked_web, "GET /websockify HTTP/1.1", UPGRADE)
    time.sleep(0.2)
    got = data.split(b"\r\n\r\n")[1]
    while len(got) < 14:
        got += s.recv(100)
    mask = b"\0" * 4
    s.sendall(b"\x82\x8c" + mask + b"RFB 003.008\n")
    says("with a password, a browser is asked for it", s.recv(100) == b"\x82\x02\x01\x02")
    s.sendall(b"\x82\x81" + mask + b"\x01")
    says("and does not come in without", ended(s))

    # -- the password --
    os.environ["A1_VNC_PASSWORD"] = "letmein"
    good = viewer(locked.getsockname()[1], keep=True)
    says("the right password", same(good, kernel))
    os.environ["A1_VNC_PASSWORD"] = "wrong"
    try:
        viewer(locked.getsockname()[1])
        says("a wrong password", False)
    except SystemExit:
        says("a wrong password", True)

    # -- nobody looks, somebody comes --
    for x in (a, b, plain, good, stuck):
        x.s.shutdown(socket.SHUT_RDWR)
    says("Windows is told when nobody looks", wait(lambda: not windows.clients and not windows.seen and "z 0 0" in kernel.heard))
    for _ in range(40):
        c = viewer(port)
        threading.Thread(target=c.s.shutdown, args=(socket.SHUT_RDWR,)).start()
        d = viewer(port, keep=True)
        wait(lambda: len(windows.clients) == 1)
        time.sleep(0.02)
        if not windows.seen:
            break
        d.s.shutdown(socket.SHUT_RDWR)
        wait(lambda: not windows.clients)
    else:
        d = viewer(port, keep=True)
    says("and when one leaves as another comes, it is still there", wait(lambda: windows.seen) and same(d, kernel))
    time.sleep(0.2)
    says("one answer for each picture, however often viewers came and went", kernel.told == kernel.taken, f"{kernel.told} and {kernel.taken}")
    going = [True]

    def draw():   # as the kernel does when it has waited for a second
        while going:
            kernel.px[100:400, 100:600] = random.randrange(255)
    busy = threading.Thread(target=draw)
    busy.start()
    for _ in range(100):
        kernel.changed(50, 50, 600, 500)
    going.clear()
    busy.join()
    kernel.changed(50, 50, 600, 500)
    says("a picture that is drawn into while it is read comes right in the end", same(d, kernel))
    for what, module in ("zlib-ng", v.zlib_ng), ("zlib alone", None):
        if what == "zlib-ng" and not module:
            print("--   zlib-ng is not installed here")
            continue
        v.zlib_ng = module
        viewers = [viewer(port, keep=True) for _ in range(2)]
        for _ in range(60):
            x, y = random.randrange(kernel.px.shape[1] - 400), random.randrange(kernel.px.shape[0] - 300)
            kernel.px[y:y + 300, x:x + 400] = np.random.default_rng(x).integers(0, random.choice((4, 256)), (300, 400, 4), np.uint8)
            kernel.changed(x, y, 400, 300)
        says(f"compressed by {what}", all(same(x, kernel) for x in viewers))
    print(f"{failed} failed" if failed else "all as it should be")
    return 1 if failed else 0


def ended(s):
    s.settimeout(5)
    try:
        while s.recv(65536):
            pass
        return True
    except TimeoutError:
        return False
    except OSError:
        return True


if __name__ == "__main__":
    sys.exit(main())
