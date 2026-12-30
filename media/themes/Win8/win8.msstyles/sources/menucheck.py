# PROJECT:     LiberNT Win8 visual style
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Generate the Fluent menu check mark and radio bullet bitmaps
# COPYRIGHT:   Copyright 2026 LiberNT

import os
import sys

from commandlink import coverage, save_bmp32

# Cell size, check mark icon size, bullet icon size
SIZES = ((16, 16, 20), (20, 20, 20), (24, 24, 24))

# Check mark, check mark disabled, bullet, bullet disabled
STATES = (("checkmark", "regular", (240, 240, 240)), ("checkmark", "regular", (128, 128, 128)),
          ("circle_small", "filled", (240, 240, 240)), ("circle_small", "filled", (128, 128, 128)))


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "..", "bitmaps")
    icons = os.path.join(here, "fluentui-system-icons")
    for cell, check, bullet in SIZES:
        pixels = []
        for name, style, color in STATES:
            size = check if name == "checkmark" else bullet
            mask = coverage(os.path.join(icons, "ic_fluent_%s_%d_%s.svg" % (name, size, style)), size)
            edge = (size - cell) // 2
            mask = mask.crop((edge, edge, edge + cell, edge + cell))
            pixels += [color + (mask.getpixel((x, y)),) if mask.getpixel((x, y)) else (0, 0, 0, 0)
                       for y in range(cell) for x in range(cell)]
        save_bmp32(pixels, cell, cell * len(STATES),
                   os.path.join(folder, "NORMAL_FLUENT_MENUCHECK%d.bmp" % cell))


if __name__ == "__main__":
    main()
