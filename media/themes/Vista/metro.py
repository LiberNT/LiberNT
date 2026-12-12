# PROJECT:     LiberNT visual styles
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the flat and glass Metro non-client surfaces
# COPYRIGHT:   Copyright 2026 LiberNT contributors

from pathlib import Path
import zipfile

from controls import bitmap


GLYPHS = {
    "Close": ("Dismiss", "filled", 12),
    "Min": ("Subtract", "filled", 12),
    "Max": ("Rectangle Landscape", "regular", 12),
    "Restore": ("Square Multiple", "regular", 16),
    "Help": ("Question", "regular", 16),
}

FACES = {"Close": 45, "SmallClose": 28, "Min": 28, "Max": 26}
FRAMES = {
    "Metro": (("69c1f1", "5094b8", "59a4cd"), ("ebebeb", "d3d3d3", "dadada")),
    "Preview": (("80b6d2", "2f5366", "d8edf7"), ("bedbea", "768994", "ebf4f9")),
}


def frame(part, colors):
    fill, outer, inner = map(bytes.fromhex, colors)
    if part in ("Left", "Right"):
        row = [outer] + [fill] * 6 + [inner]
        return [row if part == "Left" else row[::-1]] * 3
    edge = [outer] + [fill] * 19 + [outer]
    seam = [outer] + [fill] * 6 + [inner] * 7 + [fill] * 6 + [outer]
    if part == "Bottom":
        return [seam] + [edge] * 6 + [[outer] * 21]
    return [[outer] * 21] + [edge] * 10 + [seam]


def surfaces():
    for name, colors in FRAMES.items():
        for side in ("Caption", "Left", "Right", "Bottom"):
            yield name + side, bitmap([frame(side, palette) for palette in colors])

    for name, width in FACES.items():
        if name.endswith("Close"):
            colors = ("c75050ff", "e04343ff", "993d3dff", "bcbcbcff",
                      "bcbcbcff", "e04343ff", "993d3dff", "bcbcbcff")
        else:
            colors = ("00000000", "3665b3ff", "3d6099ff", "00000000") * 2
        yield "Metro" + name, bitmap([[[bytes.fromhex(color)] * width] * 20 for color in colors])

    with zipfile.ZipFile(Path(__file__).with_name("metro-glyphs.zip")) as icons:
        for name, (_, _, smallest) in GLYPHS.items():
            color = "ffffff" if name == "Close" else "282828"
            colors = (color, "ffffff", "ffffff", "929292") * 2
            for size in range(smallest, 25, 4):
                key = f"Metro{name}{size}"
                alpha = icons.read(key)
                if len(alpha) != size * size:
                    raise ValueError(key)
                frames = []
                for shade in colors:
                    pixels = [bytes.fromhex(shade) + bytes([a]) for a in alpha]
                    frames.append([pixels[i:i + size] for i in range(0, len(pixels), size)])
                yield key, bitmap(frames)


def import_icons(source, archive):
    import io
    import resvg_py
    from PIL import Image

    with zipfile.ZipFile(archive, "w") as icons:
        for name, (folder, weight, smallest) in GLYPHS.items():
            stem = folder.lower().replace(" ", "_")
            for size in range(smallest, 25, 4):
                path = source / folder / "SVG" / f"ic_fluent_{stem}_{size}_{weight}.svg"
                png = resvg_py.svg_to_bytes(svg_path=str(path), skip_system_fonts=True)
                with Image.open(io.BytesIO(png)) as icon:
                    if icon.size != (size, size):
                        raise ValueError(path)
                    icons.writestr(zipfile.ZipInfo(f"Metro{name}{size}"),
                                   icon.getchannel("A").tobytes(), zipfile.ZIP_DEFLATED)


if __name__ == "__main__":
    import sys
    import_icons(Path(sys.argv[1]), Path(sys.argv[2]))
