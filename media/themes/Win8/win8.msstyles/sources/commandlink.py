# PROJECT:     LiberNT Win8 visual style
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Generate the command link background and Fluent arrow glyph bitmaps
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

import os
import re
import struct
import sys

from PIL import Image, ImageDraw

KEY = (255, 0, 255)
SUPERSAMPLE = 16
GLYPHS = (20, 24, 28)

# Normal, Hot, Pressed, Disabled, Defaulted, DefaultedAnimating: (ring, fill)
BACKGROUNDS = {
    "NORMAL": (
        (KEY, KEY),
        ((60, 60, 60), KEY),
        ((80, 80, 80), (60, 60, 60)),
        (KEY, KEY),
        ((24, 54, 78), KEY),
        ((24, 54, 78), KEY),
    ),
    "LIGHT": (
        (KEY, KEY),
        ((229, 229, 229), KEY),
        ((204, 204, 204), (229, 229, 229)),
        (KEY, KEY),
        ((191, 221, 245), KEY),
        ((191, 221, 245), KEY),
    ),
}

# Normal, Hot, Pressed, Disabled, Defaulted
GLYPH_COLORS = {
    "NORMAL": ((96, 205, 255), (153, 235, 255), (0, 120, 215), (153, 153, 153), (96, 205, 255)),
    "LIGHT": ((0, 120, 215), (7, 74, 229), (6, 32, 115), (204, 204, 204), (0, 120, 215)),
}


def save_bmp24(rows, path):
    height, width = len(rows), len(rows[0])
    stride = (width * 3 + 3) & ~3
    data = bytearray()
    for row in reversed(rows):
        line = bytearray()
        for r, g, b in row:
            line += bytes((b, g, r))
        data += line + bytes(stride - len(line))
    header = struct.pack("<2sIHHI", b"BM", 54 + len(data), 0, 0, 54)
    info = struct.pack("<IiiHHIIiiII", 40, width, height, 1, 24, 0, len(data), 2835, 2835, 0, 0)
    open(path, "wb").write(header + info + data)


def save_bmp32(pixels, width, height, path):
    data = bytearray()
    for y in reversed(range(height)):
        for x in range(width):
            r, g, b, a = pixels[y * width + x]
            data += bytes((b, g, r, a))
    info = struct.pack("<IiiHHIIiiII", 124, width, height, 1, 32, 3, len(data), 0, 0, 0, 0)
    info += struct.pack("<IIIII", 0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000, 0x73524742)
    info += bytes(124 - len(info))
    offset = 14 + len(info)
    header = struct.pack("<2sIHHI", b"BM", offset + len(data), 0, 0, offset)
    open(path, "wb").write(header + info + data)


def svg_path(path):
    text = open(path).read()
    view = [float(v) for v in re.search(r'viewBox="([^"]+)"', text).group(1).split()]
    d = re.search(r' d="([^"]+)"', text).group(1)
    tokens = re.findall(r"[A-Za-z]|-?\d*\.?\d+(?:e-?\d+)?", d)
    contours, points, pos, i, cmd = [], [], (0.0, 0.0), 0, None
    while i < len(tokens):
        if tokens[i].isalpha():
            cmd = tokens[i]
            i += 1
            if cmd == "Z":
                contours.append(points)
                points = []
                continue
        if cmd == "M" or cmd == "L":
            pos = (float(tokens[i]), float(tokens[i + 1]))
            if cmd == "M" and points:
                contours.append(points)
                points = []
            points.append(pos)
            i += 2
            if cmd == "M":
                cmd = "L"
        elif cmd == "H":
            pos = (float(tokens[i]), pos[1])
            points.append(pos)
            i += 1
        elif cmd == "V":
            pos = (pos[0], float(tokens[i]))
            points.append(pos)
            i += 1
        elif cmd == "C":
            c = [float(t) for t in tokens[i:i + 6]]
            p0, p1, p2, p3 = pos, (c[0], c[1]), (c[2], c[3]), (c[4], c[5])
            for n in range(1, 33):
                t = n / 32.0
                u = 1.0 - t
                points.append((u * u * u * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t * t * t * p3[0],
                               u * u * u * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t * t * t * p3[1]))
            pos = p3
            i += 6
        else:
            raise ValueError("unsupported path command %s in %s" % (cmd, path))
    if points:
        contours.append(points)
    return view, contours


def coverage(path, size):
    view, contours = svg_path(path)
    scale = size * SUPERSAMPLE / view[2]
    big = Image.new("L", (size * SUPERSAMPLE, size * SUPERSAMPLE), 0)
    draw = ImageDraw.Draw(big)
    for contour in contours:
        draw.polygon([((x - view[0]) * scale, (y - view[1]) * scale) for x, y in contour], fill=255)
    return big.resize((size, size), Image.BOX)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "..", "bitmaps")
    icons = os.path.join(here, "fluentui-system-icons")
    for variant, states in BACKGROUNDS.items():
        rows = []
        for ring, fill in states:
            rows += [[ring] * 3, [ring, fill, ring], [ring] * 3]
        save_bmp24(rows, os.path.join(folder, "%s_COMMANDLINK.bmp" % variant))
    for size in GLYPHS:
        mask = coverage(os.path.join(icons, "ic_fluent_arrow_right_%d_regular.svg" % size), size)
        for variant, colors in GLYPH_COLORS.items():
            pixels = []
            for color in colors:
                pixels += [color + (mask.getpixel((x, y)),) if mask.getpixel((x, y)) else (0, 0, 0, 0)
                           for y in range(size) for x in range(size)]
            save_bmp32(pixels, size, size * len(colors),
                       os.path.join(folder, "%s_FLUENT_COMMANDLINKGLYPH%d.bmp" % (variant, size)))


if __name__ == "__main__":
    main()
