#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Measures what docs/oci-a1.md reports, from inside the container (python3, no packages).

  measure.py snapshot                      processes, memory of the cgroup, disk
  measure.py idle [SECONDS]                processor time of the cgroup and of each program while nothing is touched
  measure.py quiet [SECONDS]               the same with no viewer connected
  measure.py drag X1 Y1 X2 Y2 [SECONDS]    holds the left button at X1,Y1 and moves to X2,Y2 and back, 60 steps a second;
                                           counts the frames a VNC viewer is sent meanwhile
  measure.py wheel X Y [SECONDS]           turns the wheel at X,Y, 20 notches a second, down then up
  measure.py watch [SECONDS]               only counts frames, while something else moves the picture
  measure.py click X Y [left|right] [twice]   a click through VNC
  measure.py type WORD...                  keys through VNC: text, or Return, Tab, Escape, Super, Alt+F4, Ctrl+A, Down, Up, PageDown
  measure.py shot FILE.bmp                 the picture a viewer gets

A frame is one update of the VNC server, asked for again as soon as one arrived: what a viewer can show.
The pointer is moved through VNC, as a viewer moves it.
"""
import collections, os, socket, struct, subprocess, sys, threading, time, zlib

TICK = os.sysconf("SC_CLK_TCK")


def read(path, default=""):
    try:
        with open(path) as f:
            return f.read()
    except OSError:
        return default


def cgroup():
    stat = dict(l.split() for l in read("/sys/fs/cgroup/memory.stat").splitlines() if l)
    cpu = dict(l.split() for l in read("/sys/fs/cgroup/cpu.stat").splitlines() if l)
    return {
        "anon_mb": int(stat.get("anon", 0)) >> 20, "file_mb": int(stat.get("file", 0)) >> 20,
        "shmem_mb": int(stat.get("shmem", 0)) >> 20, "current_mb": int(read("/sys/fs/cgroup/memory.current", "0") or 0) >> 20,
        "cpu_usec": int(cpu.get("usage_usec", 0)), "throttled_usec": int(cpu.get("throttled_usec", 0)),
    }


def processes():
    """pid -> (name, ticks, rss_kb, pss-free). The name is that of the Windows program where the command line has one."""
    out = {}
    for pid in filter(str.isdigit, os.listdir("/proc")):
        stat = read(f"/proc/{pid}/stat")
        if not stat:
            continue
        comm = stat[stat.index("(") + 1:stat.rindex(")")]
        rest = stat[stat.rindex(")") + 2:].split()
        args = read(f"/proc/{pid}/cmdline").split("\0")
        name = comm
        for a in args:
            base = a.replace("\\", "/").rsplit("/", 1)[-1].lower()
            if base.endswith((".exe", ".scr")):
                name = base
                break
        if name == comm and comm.startswith("python") and len(args) > 1:
            name = os.path.basename(args[1]) or comm
        rss = 0
        for l in read(f"/proc/{pid}/status").splitlines():
            if l.startswith("RssAnon:"):
                rss = int(l.split()[1])
        out[int(pid)] = (name, int(rest[11]) + int(rest[12]), rss)
    out.pop(os.getpid(), None)
    return out


def by_name(procs, field):
    total = collections.Counter()
    for name, ticks, rss in procs.values():
        total[name] += (ticks, rss)[field]
    return total


def snapshot():
    p = processes()
    c = cgroup()
    count = collections.Counter(name for name, _, _ in p.values())
    rss = by_name(p, 1)
    print(f"processes: {len(p)}")
    for name, kb in rss.most_common():
        print(f"  {kb / 1024:8.1f} MB anon  x{count[name]:<2} {name}")
    print(f"cgroup: anon {c['anon_mb']} MB, file {c['file_mb']} MB (of it shmem {c['shmem_mb']} MB), charged {c['current_mb']} MB")
    data = os.environ.get("A1_DATA", "/data")
    try:
        print("disk:", subprocess.run(["du", "-sm", data], capture_output=True, text=True).stdout.split()[0], "MB in", data)
    except (IndexError, OSError):
        pass


class Viewer(threading.Thread):
    """A VNC viewer that shows nothing: it counts the updates and their bytes. With keep it has the picture, too (Tight and copies)."""

    def __init__(self, port=5900, encoding=16, keep=False):
        super().__init__(daemon=True)
        self.picture = self.canvas = None
        self.covered = 0
        self.keep, self.unzip = keep, zlib.decompressobj()
        self.copied = 0
        self.frames = self.bytes = self.pixels = 0
        self.running = True
        s = self.s = socket.create_connection(("127.0.0.1", port))
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.get(12)
        s.sendall(b"RFB 003.008\n")
        kinds = self.get(self.get(1)[0])
        if 1 in kinds:
            s.sendall(b"\x01")
        else:  # VncAuth, with the password in A1_VNC_PASSWORD of this command
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            from vnc_host import vnc_auth_response
            s.sendall(b"\x02")
            s.sendall(vnc_auth_response(os.environ.get("A1_VNC_PASSWORD", ""), self.get(16)))
        if struct.unpack(">I", self.get(4))[0]:
            raise SystemExit("the VNC server refused")
        s.sendall(b"\x01")
        self.w, self.h = struct.unpack(">HH", self.get(4))
        self.get(16)
        self.get(struct.unpack(">I", self.get(4))[0])
        # What viewers ask for: the bytes of a pixel as Windows has them. Then the encodings: Tight (7), as noVNC,
        # or ZRLE (16) where the server has no Tight without JPEG to count simply, or Raw (0) for a picture to keep.
        s.sendall(struct.pack(">B3xBBBBHHHBBB3x", 0, 32, 24, 0, 1, 255, 255, 255, 16, 8, 0))
        kinds = [encoding, 0, -223] + ([1] if os.environ.get("A1_MEASURE_COPY", "1") == "1" else [])
        s.sendall(struct.pack(f">BxH{len(kinds)}i", 2, len(kinds), *kinds))
        self.lock = threading.Lock()

    def pointer(self, x, y, mask=0):
        with self.lock:
            self.s.sendall(struct.pack(">BBHH", 5, mask, x, y))

    def compact(self):
        n = self.get(1)[0]
        if n & 0x80:
            b = self.get(1)[0]
            n = n & 0x7F | (b & 0x7F) << 7
            if b & 0x80:
                n |= self.get(1)[0] << 14
        return n

    def get(self, n):
        b = bytearray()
        while len(b) < n:
            part = self.s.recv(min(1 << 20, n - len(b)))
            if not part:
                raise EOFError
            b += part
        return bytes(b)

    def ask(self, incremental=1):
        with self.lock:
            self.s.sendall(struct.pack(">BBHHHH", 3, incremental, 0, 0, self.w, self.h))

    def run(self):
        try:
            self.ask(0)
            while self.running:
                kind = self.get(1)[0]
                if kind == 0:
                    rects = struct.unpack(">xH", self.get(3))[0]
                    area = 0
                    for _ in range(rects):
                        x, y, w, h, enc = struct.unpack(">HHHHi", self.get(12))
                        if enc == 16:
                            n = struct.unpack(">I", self.get(4))[0]
                            self.get(n)
                            self.bytes += n
                            area += w * h
                        elif enc == 0:
                            data = self.get(w * h * 4)
                            if self.canvas is None or len(self.canvas) != self.w * self.h * 4:
                                self.canvas, self.covered = bytearray(self.w * self.h * 4), 0
                            for row in range(h):  # servers send the first picture in one piece or in several
                                at = ((y + row) * self.w + x) * 4
                                self.canvas[at:at + w * 4] = data[row * w * 4:(row + 1) * w * 4]
                            self.covered += w * h
                            if self.covered >= self.w * self.h:
                                self.picture = bytes(self.canvas)
                            self.bytes += len(data)
                            area += w * h
                        elif enc == 1:  # a copy of what the viewer has
                            fx, fy = struct.unpack(">HH", self.get(4))
                            self.bytes += 4
                            self.copied += w * h
                            area += w * h
                            if self.keep:
                                rows = [self.canvas[((fy + i) * self.w + fx) * 4:((fy + i) * self.w + fx + w) * 4] for i in range(h)]
                                for i, row in enumerate(rows):
                                    self.canvas[((y + i) * self.w + x) * 4:((y + i) * self.w + x + w) * 4] = row
                        elif enc == 7:  # Tight without JPEG: a fill, or zlib with a length
                            how = self.get(1)[0] >> 4
                            if how == 8:
                                rgb = self.get(3) * (w * h)
                                self.bytes += 3
                            elif how < 8 and not how & 4:
                                n = w * h * 3 if w * h * 3 < 12 else self.compact()
                                rgb = self.get(n)
                                if self.keep and w * h * 3 >= 12:
                                    rgb = self.unzip.decompress(rgb)
                                self.bytes += n
                            else:
                                raise EOFError
                            if self.keep:
                                if self.canvas is None or len(self.canvas) != self.w * self.h * 4:
                                    self.canvas = bytearray(self.w * self.h * 4)
                                px = bytearray(w * h * 4)
                                px[0::4], px[1::4], px[2::4] = rgb[2::3], rgb[1::3], rgb[0::3]
                                for row in range(h):
                                    at = ((y + row) * self.w + x) * 4
                                    self.canvas[at:at + w * 4] = px[row * w * 4:(row + 1) * w * 4]
                            area += w * h
                        elif enc == -223:
                            self.w, self.h = w, h
                    if area:
                        self.frames += 1
                        self.pixels += area
                    self.ask()
                elif kind == 2:
                    pass
                elif kind == 3:
                    self.get(struct.unpack(">3xI", self.get(7))[0])
                else:
                    raise EOFError
        except (EOFError, OSError):
            pass


def timed(seconds, act=None, viewer=None):
    """Runs act(elapsed) until the time is over; says what the cgroup and each program used meanwhile."""
    if viewer is None:
        viewer = connect()
    elif viewer is False:  # nobody looks
        viewer = type("Nobody", (), {"frames": 0, "bytes": 0, "pixels": 0, "w": 1, "h": 1, "running": True})()
    time.sleep(1.5)  # the first, whole picture
    p0, c0, t0 = processes(), cgroup(), time.monotonic()
    f0, b0, x0 = viewer.frames, viewer.bytes, viewer.pixels
    while (now := time.monotonic() - t0) < seconds:
        if act:
            act(now)
        else:
            time.sleep(0.2)
    took = time.monotonic() - t0
    p1, c1 = processes(), cgroup()
    frames, sent, pixels = viewer.frames - f0, viewer.bytes - b0, viewer.pixels - x0
    viewer.running = getattr(viewer, "keep", False)  # one that is checked goes on
    cpu = (c1["cpu_usec"] - c0["cpu_usec"]) / 1e6 / took * 100
    throttled = (c1["throttled_usec"] - c0["throttled_usec"]) / 1e6 / took * 100
    print(f"{took:.1f} s: {frames / took:.1f} frames/s to the viewer, {sent / took / 1024:.0f} KB/s, "
          f"{pixels / max(frames, 1) / (viewer.w * viewer.h) * 100:.0f} % of the screen a frame ({viewer.w}x{viewer.h})")
    if getattr(viewer, "copied", 0):
        print(f"of the pixels {viewer.copied / max(viewer.pixels, 1) * 100:.0f} % were copies of what the viewer had")
    print(f"processor: {cpu:.1f} % of one core for the whole container (held back by the limit {throttled:.0f} % of the time)")
    used = collections.Counter()
    for pid, (name, ticks, _) in p1.items():
        used[name] += ticks - (p0[pid][1] if pid in p0 and p0[pid][0] == name else 0)
    for name, ticks in used.most_common(8):
        if ticks:
            print(f"  {ticks / TICK / took * 100:6.1f} %  {name}")
    print(f"memory: anon {c1['anon_mb']} MB")


def check(viewer):
    """A1_MEASURE_CHECK=1: whether the picture that the viewer put together is the one that the server has."""
    time.sleep(1)
    v = Viewer(encoding=0)
    v.start()
    time.sleep(1.5)
    a, b = bytes(viewer.canvas), v.picture
    wrong = sum(a[i:i + 3] != b[i:i + 3] for i in range(0, len(b), 4)) if b and len(a) == len(b) else -1
    print(f"check: {wrong} pixels differ from the server's picture")
    v.running = False


def connect():
    """A viewer that counts, with the encoding that fits the server: Tight where it has no JPEG in it (vnc_host.py), else ZRLE."""
    v = Viewer(encoding=int(os.environ.get("A1_MEASURE_ENCODING", "7" if os.environ.get("A1_VIEWER", "direct") == "direct" else "16")),
               keep=os.environ.get("A1_MEASURE_CHECK") == "1")
    v.start()
    return v


def main():
    a = sys.argv[1:]
    verb = a[0] if a else "snapshot"
    if verb == "snapshot":
        snapshot()
    elif verb in ("idle", "watch"):
        timed(float(a[1]) if len(a) > 1 else 60)
    elif verb == "quiet":
        timed(float(a[1]) if len(a) > 1 else 60, viewer=False)
    elif verb == "shot":
        v = Viewer(encoding=0)
        v.start()
        for _ in range(100):
            if v.picture:
                break
            time.sleep(0.1)
        time.sleep(0.3)
        if not v.picture:
            raise SystemExit("no picture")
        with open(a[1], "wb") as f:
            f.write(b"BM" + struct.pack("<IHHI", 54 + len(v.picture), 0, 0, 54) + struct.pack("<IiiHHIIiiII", 40, v.w, -v.h, 1, 32, 0, len(v.picture), 2835, 2835, 0, 0))
            f.write(v.picture)
    elif verb == "click":
        v = connect()
        x, y = map(int, a[1:3])
        mask = {"left": 1, "middle": 2, "right": 4}[a[3] if len(a) > 3 else "left"]
        v.pointer(x, y)
        time.sleep(0.15)
        for _ in range(2 if len(a) > 4 and a[4] == "twice" else 1):
            v.pointer(x, y, mask)
            time.sleep(0.06)
            v.pointer(x, y)
            time.sleep(0.12)
        time.sleep(0.3)
    elif verb == "type":
        v = connect()
        for word in a[1:]:
            keys = {"Return": 0xFF0D, "Tab": 0xFF09, "Escape": 0xFF1B, "Super": 0xFFEB, "Alt+F4": (0xFFE9, 0xFFC1), "Ctrl+A": (0xFFE3, 0x61),
                    "Down": 0xFF54, "Up": 0xFF52, "Space": 0x20, "PageDown": 0xFF56}.get(word)
            for k in ([keys] if isinstance(keys, int) else [keys] if keys else [ord(c) for c in word]):
                combo = k if isinstance(k, tuple) else (k,)
                for key in combo:
                    v.s.sendall(struct.pack(">BBxxI", 4, 1, key))
                    time.sleep(0.02)
                for key in reversed(combo):
                    v.s.sendall(struct.pack(">BBxxI", 4, 0, key))
                    time.sleep(0.02)
            time.sleep(0.2)
        time.sleep(0.3)
    elif verb == "drag":
        x1, y1, x2, y2 = map(int, a[1:5])
        seconds = float(a[5]) if len(a) > 5 else 10
        v = connect()
        v.pointer(x1, y1)
        time.sleep(0.3)
        v.pointer(x1, y1, 1)
        time.sleep(0.3)
        period = 2.0  # there and back

        def act(t):
            k = (t % period) / period
            k = 2 * k if k < 0.5 else 2 - 2 * k
            v.pointer(round(x1 + (x2 - x1) * k), round(y1 + (y2 - y1) * k), 1)
            time.sleep(1 / 60)
        timed(seconds, act, v)
        v.pointer(x1, y1, 1)
        time.sleep(0.3)
        v.pointer(x1, y1)
        time.sleep(0.3)
        if v.keep:
            check(v)
    elif verb == "wheel":
        x, y = map(int, a[1:3])
        seconds = float(a[3]) if len(a) > 3 else 10
        v = connect()
        v.pointer(x, y)
        time.sleep(0.3)

        def act(t):
            button = 16 if int(t / 2.5) % 2 == 0 else 8
            v.pointer(x, y, button)
            v.pointer(x, y)
            time.sleep(1 / 20)
        timed(seconds, act, v)
        if v.keep:
            check(v)
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
