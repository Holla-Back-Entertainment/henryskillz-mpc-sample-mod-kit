#!/usr/bin/env python3
"""Screen-stream client for hs-screen.so (TCP 8091): decodes frames, prints rates, saves a PNG.

    python3 hss_client.py [--host 192.168.155.1] [--port 8091] [--seconds 10] [--png out.png] [--packets]

Stdlib only. Prints the hello, then one line per second: updates (packet groups that arrived
together), packets, rows and bytes. --packets also prints every packet header."""
import argparse, socket, struct, sys, time, zlib


def png(path, w, h, rgb):
    raw = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def to_rgb(frame, w, h, fmt):
    out = bytearray(w * h * 3)
    if fmt == 2:                                    # XRGB8888 LE: B G R X
        out[0::3] = frame[2::4]; out[1::3] = frame[1::4]; out[2::3] = frame[0::4]
    else:                                           # RGB565 LE
        for i in range(w * h):
            v = frame[2 * i] | frame[2 * i + 1] << 8
            r, g, b = v >> 11, (v >> 5) & 63, v & 31
            out[3 * i:3 * i + 3] = bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="192.168.155.1")
    ap.add_argument("--port", type=int, default=8091)
    ap.add_argument("--seconds", type=float, default=10)
    ap.add_argument("--png")
    ap.add_argument("--packets", action="store_true")
    a = ap.parse_args()

    s = socket.create_connection((a.host, a.port), timeout=5)
    buf = bytearray()
    def need(n):
        while len(buf) < n:
            d = s.recv(1 << 16)
            if not d:
                raise SystemExit("closed by the device")
            buf.extend(d)
    need(9)
    if buf[:4] != b"HSS1":
        raise SystemExit("bad hello %r" % bytes(buf[:9]))
    w, h, fmt = struct.unpack_from("<HHB", buf, 4)
    del buf[:9]
    bpp = 2 if fmt == 1 else 4
    rb = w * bpp
    print(f"hello: {w}x{h} format {fmt} ({'RGB565' if fmt == 1 else 'XRGB8888'})", flush=True)
    frame = bytearray(w * h * bpp)

    s.settimeout(0.05)
    t0 = last = time.time()
    tot = {"updates": 0, "packets": 0, "rows": 0, "bytes": 9}
    sec = dict(tot, bytes=0)
    first_full = None
    while time.time() - t0 < a.seconds:
        try:
            d = s.recv(1 << 16)
            if not d:
                raise SystemExit("closed by the device")
            buf.extend(d)
        except socket.timeout:
            d = b""
        got = 0
        while len(buf) >= 8:
            if buf[:4] != b"HSR1":
                raise SystemExit("bad packet %r" % bytes(buf[:8]))
            y0, n = struct.unpack_from("<HH", buf, 4)
            if len(buf) < 8 + n * rb:
                break
            frame[y0 * rb:(y0 + n) * rb] = buf[8:8 + n * rb]
            del buf[:8 + n * rb]
            if first_full is None:
                first_full = (y0, n, round((time.time() - t0) * 1000))
            if a.packets:
                print(f"  {time.time() - t0:7.3f}s HSR1 rows {y0}..{y0 + n - 1} ({n})", flush=True)
            got += 1
            for k in (tot, sec):
                k["packets"] += 1; k["rows"] += n; k["bytes"] += 8 + n * rb
        if got:
            tot["updates"] += 1; sec["updates"] += 1
        if time.time() - last >= 1:
            print(f"{time.time() - t0:5.1f}s  updates {sec['updates']:3d}/s  packets {sec['packets']:3d}  rows {sec['rows']:5d}  bytes {sec['bytes']:8d}/s", flush=True)
            sec = dict.fromkeys(sec, 0)
            last = time.time()
    dt = time.time() - t0
    print(f"total {dt:.1f}s: first packet rows {first_full[0]}..{first_full[0] + first_full[1] - 1} at {first_full[2]} ms; "
          f"updates {tot['updates']} ({tot['updates'] / dt:.1f}/s), packets {tot['packets']}, rows {tot['rows']}, "
          f"bytes {tot['bytes']} ({tot['bytes'] / dt:.0f} B/s)" if first_full else "no packets")
    if a.png:
        png(a.png, w, h, to_rgb(frame, w, h, fmt))
        print("png:", a.png)


if __name__ == "__main__":
    main()
