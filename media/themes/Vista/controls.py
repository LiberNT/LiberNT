# PROJECT:     LiberNT visual styles
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Generate nine-slice control surfaces and taskbar materials
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import struct


def gradient(width, height, colors, border=None, inset=None):
    stops = [bytes.fromhex(color) for color in colors]
    rows = []
    for y in range(height):
        pos = y * (len(stops) - 1) / (height - 1)
        low = int(pos)
        a, b = stops[low], stops[min(low + 1, len(stops) - 1)]
        color = bytes(round(i + (j - i) * (pos - low)) for i, j in zip(a, b))
        row = []
        for x in range(width):
            edge = min(x, width - x - 1, y, height - y - 1)
            stroke = border if edge == 0 else inset if edge == 1 else None
            row.append(bytes.fromhex(stroke) if stroke else color)
        rows.append(row)
    return rows


def bitmap(frames, vertical=False):
    rows = [row for frame in frames for row in (zip(*frame) if vertical else frame)]
    width, height = len(rows[0]), len(rows)
    channels = len(rows[0][0])
    stride = (width * channels + 3) & ~3
    data = b"".join(b"".join(rgb[2::-1] + rgb[3:] for rgb in row).ljust(stride, b"\0") for row in reversed(rows))
    return (struct.pack("<2sIII", b"BM", 54 + len(data), 0, 54) +
            struct.pack("<IiiHHIIiiII", 40, width, height, 1, 8 * channels, 0, len(data), 0, 0, 0, 0) + data)


def surfaces():
    tabs = [gradient(12, 22, stops, edge, "ffffff") for edge, stops in (
        ("898c95", ("f2f2f2", "e9e9e9", "dedede", "d7d7d7")),
        ("3c7fb1", ("eaf6ff", "d9f0fd", "bce5fc", "a7d9f5")),
        ("898c95", ("ffffff", "ffffff")), ("c9caca", ("f4f4f4", "ededed")),
        ("3c7fb1", ("ffffff", "e5f4fd")))]
    tabs[2][-1] = tabs[2][-2]
    yield "Tab", bitmap(tabs)
    for name, frames in (
            ("Progress", [gradient(8, 16, ("c7fac6", "87e88e", "43d350", "0cc31b", "61dc6a"))]),
            ("Track", [gradient(10, 16, ("cccccc", "eeeeee", "e5e5e5"), "b2b2b2", "f7f7f7")]),
            ("Thumb", [gradient(17, 16, stops, edge, "ffffff") for edge, stops in (
                ("979797", ("f6f6f6", "ebebeb", "d7d7d7", "c4c4c4")),
                ("3c7fb1", ("f0fbff", "d4f1ff", "b4e6fd", "a4d9f5")),
                ("15598a", ("c5e7f8", "a2d8f4", "6bbce9", "68b3df")),
                ("c8c8c8", ("f5f5f5", "eeeeee")))])):
        yield name, bitmap(frames)
        yield name + "Vert", bitmap(frames, True)
    for name, colors in (("Seven", ("374351", "35414d", "32404b", "333e4b", "313d49", "34414f")),
                         ("Metro", ("3d82b0", "66b4e8", "66b4e8")),
                         ("Preview", ("4a839f", "92c6df", "80b6d2"))):
        rows = gradient(8, 40, colors)
        if name == "Seven":
            rows[0] = [bytes.fromhex("1a2026")] * 8
            rows[1] = [bytes.fromhex("89919a")] * 8
        yield name + "Bar", bitmap([rows])
        yield name + "BarVertical", bitmap([rows], True)
    yield "SevenTask", bitmap([gradient(18, 38, stops, edge, line) for edge, line, stops in (
        ("18202a", "97a2ab", ("747c87", "606c78", "444f5a", "53616c")),
        ("355d85", "d6f5ff", ("96bbd5", "89adc9", "5f9cd4", "a4e9ff")),
        ("294966", "638bae", ("507495", "6289ab", "4276a2", "76bff2")),
        ("68829a", "94adc6", ("8cabc8", "7594b3")),
        ("111922", "a6b0bd", ("4c5561", "3e4853", "303d48", "667887")),
        ("2a526e", "d6f5ff", ("7699b7", "668eb2", "427eaf", "89dfff")))])
