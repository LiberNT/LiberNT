#!/usr/bin/env python3
"""
PROJECT:     LiberNT shell
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Render the package status icons from the Fluent glyphs
COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
"""

import math
import re
import struct
from pathlib import Path

HERE = Path(__file__).resolve().parent
FLUENT = HERE / "fluent"
SIZES = (16, 20, 24, 32, 40, 48)
ICONS = (
    ("waiting", "clock_20_regular", (0x8A, 0x8A, 0x8A)),
    ("download", "arrow_download_20_regular", (0x00, 0x5F, 0xB8)),
    ("installing", "arrow_sync_20_regular", (0x00, 0x5F, 0xB8)),
    ("done", "checkmark_circle_20_filled", (0x0F, 0x7B, 0x0F)),
    ("failed", "error_circle_20_filled", (0xC4, 0x2B, 0x1C)),
)


def svg_contours(name):
    text = (FLUENT / ("ic_fluent_%s.svg" % name)).read_text()
    box = float(re.search(r'viewBox="0 0 ([\d.]+)', text).group(1))
    toks = re.findall(r"[MLHVCZ]|-?(?:\d+\.?\d*|\.\d+)", re.search(r' d="([^"]+)"', text).group(1))
    contours, cur = [], []
    x = y = 0.0
    i = 0
    cmd = None

    def num():
        nonlocal i
        i += 1
        return float(toks[i - 1])

    while i < len(toks):
        if toks[i] in "MLHVCZ":
            cmd = toks[i]
            i += 1
            if cmd == "Z":
                if cur:
                    contours.append(cur)
                    x, y = cur[0]
                cur = []
                continue
        if cmd == "M":
            if cur:
                contours.append(cur)
            x, y = num(), num()
            cur = [(x, y)]
            cmd = "L"
        elif cmd == "L":
            x, y = num(), num()
            cur.append((x, y))
        elif cmd == "H":
            x = num()
            cur.append((x, y))
        elif cmd == "V":
            y = num()
            cur.append((x, y))
        elif cmd == "C":
            p = [num() for _ in range(6)]
            for k in range(1, 17):
                t = k / 16.0
                u = 1.0 - t
                cur.append((u * u * u * x + 3 * u * u * t * p[0] + 3 * u * t * t * p[2] + t * t * t * p[4],
                            u * u * u * y + 3 * u * u * t * p[1] + 3 * u * t * t * p[3] + t * t * t * p[5]))
            x, y = p[4], p[5]
    if cur:
        contours.append(cur)
    return box, contours


def coverage(contours, scale, s, sub=16):
    edges = []
    for c in contours:
        pts = [(px * scale, py * scale) for px, py in c]
        for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]):
            if y0 != y1:
                edges.append((x0, y0, x1, y1))
    cov = [0.0] * (s * s)
    for j in range(s * sub):
        yc = (j + 0.5) / sub
        xs = sorted((x0 + (yc - y0) * (x1 - x0) / (y1 - y0), 1 if y1 > y0 else -1)
                    for x0, y0, x1, y1 in edges if min(y0, y1) <= yc < max(y0, y1))
        row = (j // sub) * s
        wind = 0
        for k in range(len(xs) - 1):
            wind += xs[k][1]
            if not wind:
                continue
            a, b = max(xs[k][0], 0.0), min(xs[k + 1][0], float(s))
            for px in range(int(math.floor(a)), int(math.ceil(b))):
                cov[row + px] += (min(b, px + 1) - max(a, px)) / sub
    return [min(1.0, v) for v in cov]


def frame(glyph, rgb, s):
    box, contours = svg_contours(glyph)
    return [rgb + (int(round(a * 255)),) for a in coverage(contours, s / box, s)]


def ico(frames):
    head = struct.pack("<HHH", 0, 1, len(frames))
    dirs, blobs = b"", b""
    off = 6 + 16 * len(frames)
    for s, px in frames:
        xor = b"".join(bytes((b, g, r, a)) for y in reversed(range(s))
                       for r, g, b, a in px[y * s:(y + 1) * s])
        stride = ((s + 31) // 32) * 4
        mask = bytes(stride * s)
        bih = struct.pack("<IiiHHIIiiII", 40, s, 2 * s, 1, 32, 0, len(xor) + len(mask), 0, 0, 0, 0)
        blob = bih + xor + mask
        dirs += struct.pack("<BBBBHHII", s, s, 0, 0, 1, 32, len(blob), off + len(blobs))
        blobs += blob
    return head + dirs + blobs


def main():
    for name, glyph, rgb in ICONS:
        (HERE / ("status_%s.ico" % name)).write_bytes(ico([(s, frame(glyph, rgb, s)) for s in SIZES]))


if __name__ == "__main__":
    main()
