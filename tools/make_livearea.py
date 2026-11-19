#!/usr/bin/env python3
"""Generates Crescent's LiveArea images (8-bit indexed PNGs, as the Vita shell requires).

    python3 tools/make_livearea.py            # writes into sce_sys/

Pure standard library: draws a night gradient with the crescent mark. Replace the outputs with
real artwork whenever you like; keep them palette PNGs at the same sizes.
"""
import math
import os
import struct
import sys
import zlib

TOP = (40, 30, 78)       # gradient top-left
BOTTOM = (8, 7, 18)      # gradient bottom-right
MOON = (246, 196, 92)    # crescent gold
GRAD_LEVELS = 224
MOON_LEVELS = 32         # anti-aliasing steps between background and moon


def lerp(a, b, t):
    return tuple(int(round(x + (y - x) * t)) for x, y in zip(a, b))


def palette():
    pal = [lerp(TOP, BOTTOM, i / (GRAD_LEVELS - 1)) for i in range(GRAD_LEVELS)]
    # moon ramp blended over a mid-gradient colour; good enough for the edge pixels
    mid = lerp(TOP, BOTTOM, 0.45)
    pal += [lerp(mid, MOON, (i + 1) / MOON_LEVELS) for i in range(MOON_LEVELS)]
    return pal


def crescent_coverage(x, y, cx, cy, r):
    """0..1 coverage of a crescent: disc minus an offset disc, 2x2 supersampled."""
    total = 0.0
    for sx in (0.25, 0.75):
        for sy in (0.25, 0.75):
            px, py = x + sx, y + sy
            in_outer = (px - cx) ** 2 + (py - cy) ** 2 <= r * r
            bx, by, br = cx + r * 0.5, cy - r * 0.32, r * 0.82
            in_bite = (px - bx) ** 2 + (py - by) ** 2 <= br * br
            total += 1.0 if in_outer and not in_bite else 0.0
    return total / 4


def render(w, h, moon_r, moon_cx, moon_cy):
    rows = []
    for y in range(h):
        row = bytearray([0])  # filter type 0
        for x in range(w):
            c = crescent_coverage(x, y, moon_cx, moon_cy, moon_r) if moon_r else 0.0
            if c > 0.06:
                row.append(GRAD_LEVELS + min(MOON_LEVELS - 1, int(c * MOON_LEVELS)))
            else:
                t = (x / max(w - 1, 1)) * 0.35 + (y / max(h - 1, 1)) * 0.65
                row.append(min(GRAD_LEVELS - 1, int(t * (GRAD_LEVELS - 1))))
        rows.append(bytes(row))
    return b"".join(rows)


def write_png(path, w, h, pixels, pal):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0)  # 8-bit, colour type 3 (indexed)
    plte = b"".join(bytes(c) for c in pal)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"PLTE", plte)
    png += chunk(b"IDAT", zlib.compress(pixels, 9)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "sce_sys")
    live = os.path.join(root, "livearea", "contents")
    os.makedirs(live, exist_ok=True)
    pal = palette()
    jobs = [
        (os.path.join(root, "icon0.png"), 128, 128, 40, 64, 64),
        (os.path.join(live, "bg.png"), 840, 500, 120, 640, 210),
        (os.path.join(live, "startup.png"), 280, 158, 46, 140, 79),
    ]
    for path, w, h, r, cx, cy in jobs:
        write_png(path, w, h, render(w, h, r, cx, cy), pal)
        print(f"wrote {os.path.relpath(path)} ({w}x{h})")


if __name__ == "__main__":
    main()
