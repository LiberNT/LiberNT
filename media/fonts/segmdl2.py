#!/usr/bin/env python3
# PROJECT:     LiberNT fonts
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Build segmdl2.ttf from the caption symbols and the Fluent UI System Icons
# COPYRIGHT:   Copyright 2026 LiberNT
"""
usage: segmdl2.py <directory>

<directory> holds FluentSystemIcons-{Regular,Filled}.{ttf,json} from the fonts directory of
https://github.com/microsoft/fluentui-system-icons. segmdl2.map gives each character its icon,
segmdl2.ttx holds the caption symbols. The outlines are the original ones. Windows sizes its icons without
the padding around the live area of the 20 and 24 pixel assets, so that area fills the em here too.
"""

import json
import os
import sys

from fontTools.ttLib import TTFont
from fontTools.ttLib.tables._g_l_y_f import Glyph, GlyphCoordinates
from fontTools.ttLib.tables.ttProgram import Program

# size of the asset: size of its live area
LIVE_AREA = {20: 16, 24: 20}

HERE = os.path.dirname(os.path.abspath(__file__))


def copy_outline(glyf, name, source_em, em, size):
    scale = em / source_em * size / LIVE_AREA.get(size, size)
    coordinates, ends, flags = glyf[name].getCoordinates(glyf)
    points, new_flags, new_ends = [], bytearray(), []
    start = 0
    for end in ends:
        contour = [tuple(round((v - source_em / 2) * scale + em / 2) for v in point)
                   for point in coordinates[start:end + 1]]
        # the Fluent fonts mark the corners of each cell with contours that have no area
        if len(set(x for x, _ in contour)) > 1 and len(set(y for _, y in contour)) > 1:
            points += contour
            new_flags += flags[start:end + 1]
            new_ends.append(len(points) - 1)
        start = end + 1
    glyph = Glyph()
    glyph.numberOfContours = len(new_ends)
    glyph.coordinates = GlyphCoordinates(points)
    glyph.flags = new_flags
    glyph.endPtsOfContours = new_ends
    glyph.program = Program()
    glyph.program.fromBytecode(b"")
    return glyph


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)

    font = TTFont(recalcTimestamp=False)
    font.importXML(os.path.join(HERE, "segmdl2.ttx"))
    em = font["head"].unitsPerEm
    glyf = font["glyf"]
    order = list(font.getGlyphOrder())
    cmaps = [table.cmap for table in font["cmap"].tables if table.isUnicode()]

    fonts = {}
    for style in ("Regular", "Filled"):
        path = os.path.join(sys.argv[1], "FluentSystemIcons-" + style)
        source = TTFont(path + ".ttf")
        with open(path + ".json", encoding="utf-8") as names:
            fonts[style.lower()] = (source["glyf"], source.getBestCmap(), json.load(names), source["head"].unitsPerEm)

    with open(os.path.join(HERE, "segmdl2.map"), encoding="utf-8") as lines:
        entries = [line.split()[:2] for line in lines if line.strip() and not line.startswith("#")]

    for code, icon in entries:
        code = int(code, 16)
        assert not any(code in cmap for cmap in cmaps)
        size, style = icon.rsplit("_", 2)[1:]
        source, cmap, names, source_em = fonts[style]
        if icon not in order:
            glyph = copy_outline(source, cmap[names[icon]], source_em, em, int(size))
            order.append(icon)
            glyf.glyphs[icon] = glyph
            glyph.recalcBounds(glyf)
            font["hmtx"][icon] = (em, glyph.xMin)
        for table in cmaps:
            table[code] = icon

    font.setGlyphOrder(order)
    glyf.glyphOrder = order
    font.save(os.path.join(HERE, "segmdl2.ttf"), reorderTables=True)


if __name__ == "__main__":
    main()
