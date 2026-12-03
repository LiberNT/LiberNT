# SPDX-License-Identifier: GPL-2.0-or-later
"""Rebuild bitmaps.zip from a VistaThemePlasma checkout with Pillow and rsvg-convert."""
import argparse
import functools
import io
import subprocess
import zipfile
from pathlib import Path

from PIL import Image

SLICES = (("topleft", "top", "topright"), ("left", "center", "right"),
          ("bottomleft", "bottom", "bottomright"))


@functools.lru_cache(maxsize=256)
def element(path, name):
    # Fractional SVG bounds round up to a transparent column at 1x. That column
    # becomes a visible stripe when KSvg's center slice spans the entire pane.
    scale = 4
    data = subprocess.check_output(["rsvg-convert", "-z", str(scale), "--export-id", name, str(path)])
    image = Image.open(io.BytesIO(data)).convert("RGBA")
    size = tuple(max(1, round(length / scale)) for length in image.size)
    bounds = image.getbbox()
    if bounds:
        right = bounds[2] if image.width - bounds[2] < scale else image.width
        bottom = bounds[3] if image.height - bounds[3] < scale else image.height
        image = image.crop((0, 0, right, bottom))
    return scaled(image, size)


def scaled(image, size):
    return image.resize(size, Image.Resampling.LANCZOS)


def frame(path, prefix, width, height):
    """Assemble KSvg's nine named elements at their native border thickness."""
    prefix = prefix + "-" if prefix else ""
    rows = [[element(path, prefix + name) for name in row] for row in SLICES]
    xs = (0, rows[1][0].width, width - rows[1][2].width, width)
    ys = (0, rows[0][1].height, height - rows[2][1].height, height)
    out = Image.new("RGBA", (width, height))
    for y, row in enumerate(rows):
        for x, tile in enumerate(row):
            size = xs[x+1] - xs[x], ys[y+1] - ys[y]
            if min(size) > 0:
                out.alpha_composite(scaled(tile, size), (xs[x], ys[y]))
    return out


def backed(image, color):
    out = Image.new("RGBA", image.size, color)
    out.alpha_composite(image)
    return out.convert("RGB")


def atlas(images):
    first = images[0]
    out = Image.new(first.mode, (first.width, first.height * len(images)))
    for index, image in enumerate(images):
        assert image.size == first.size and image.mode == first.mode
        out.paste(image, (0, index * first.height))
    return out


def build(root, basic, controls):
    applets = root / "plasma/plasmoids"
    start = applets / "io.gitgud.catpswin56.vistastart/contents/ui"
    tasks = applets / "io.gitgud.catpswin56.vistatasks/contents/ui/svgs/tasks.svg"
    panel = applets / "io.gitgud.catpswin56.panel/contents/ui/svgs/vista-panel-background.svg"
    decor = root / "misc/smod-theme/decoration"
    svgs = start / "svgs"
    art = {}
    glass = (120, 122, 124)
    paper = (255, 255, 255)
    def png(path):
        return Image.open(path).convert("RGBA")

    button_states = ("normal", "prelight", "pressed", "insensitive", "default", "default")
    art["PushButton"] = atlas([png(controls / "Buttons" / ("button-" + state + ".png"))
                               for state in button_states])

    headers = []
    for suffix in ("", "-prelight", "-pressed"):
        source = png(controls / "ListHeaders" / ("list_header" + suffix + ".png")).convert("RGB")
        strip = source.crop((0, 0, 5, source.height))
        strip.paste(source.crop((source.width - 2, 0, source.width, source.height)), (3, 0))
        headers.append(strip)
    art["HeaderItem"] = atlas(headers * 4)

    # DWM supplies the blurred scene under the SMOD frame and reflection.
    reflection = png(root / "misc/reflection.png")
    # Vista draws the reflection over an opaque charcoal-blue surface when maximized.
    max_reflection = reflection.crop((0, 0, reflection.width, 28))
    max_reflection.putalpha(max_reflection.getchannel("A").point(lambda a: round(a * 0.5)))
    art["MaxCaption"] = backed(max_reflection, (13, 32, 51))
    reflection.putalpha(reflection.getchannel("A").point(lambda a: round(a * 0.75)))
    for name in ("Caption", "Left", "Right", "Bottom"):
        pieces = []
        for active in ("focused", "unfocused"):
            part = png(decor / "frame" / active / ("top" if name == "Caption" else name.lower()))
            if name == "Caption":
                width = 540
                strip = scaled(part.crop((9, 0, 10, part.height)), (width-18, part.height))
                top = Image.new("RGBA", (width, part.height))
                top.paste(part.crop((0, 0, 9, part.height)), (0, 0))
                top.paste(strip, (9, 0))
                top.paste(part.crop((10, 0, 19, part.height)), (width-9, 0))
                base = Image.new("RGBA", top.size, glass)
                base.alpha_composite(reflection.crop((0, 0, width, part.height)))
                base.alpha_composite(top)
                pieces.append(base.convert("RGB"))
            else:
                pieces.append(backed(part, glass))
        art[name] = atlas(pieces)

    for name, button, glyph in (("Close","close","close"), ("SmallClose","close-single","close"),
                                ("Max","maximize","maximize"), ("Min","minimize","minimize"),
                                ("Restore","maximize","restore")):
        pieces = []
        for focus in ("focused","unfocused"):
            for state in ("normal","hover","active","notresponding"):
                face = png(decor / "button" / focus / button / state)
                mark = png(decor / "glyphs" / glyph / ("disabled" if state == "notresponding" else state))
                x = (face.width - mark.width) // 2 + (1 if name == "Min" else 0)
                y = (face.height - mark.height) // 2 - 1
                face.alpha_composite(mark,(x,y))
                pieces.append(face)
        art[name] = atlas(pieces)

    for name in ("Caption", "SmallCaption", "MinCaption", "MaxCaption", "Left", "Right",
                 "Bottom", "Min", "Max", "Close", "SmallClose", "Restore"):
        sheet = "Basic" + name
        with Image.open(basic / (sheet + ".png")) as image:
            art[sheet] = image.convert("RGB")

    # The panel paints the shine layer two pixels below the top edge.
    bar = Image.new("RGBA",(24,30),(38,45,54,255))
    for part, box in (("south-center",(0,1,24,29)), ("south-top",(0,0,24,1)),
                      ("south-bottom",(0,29,24,30)), ("shine-south-center",(0,2,24,32))):
        x,y,r,b = box
        bar.alpha_composite(scaled(element(panel,part),(r-x,b-y)),(x,y))
    art["Bar"] = bar.convert("RGB")
    art["BarVertical"] = art["Bar"].transpose(Image.Transpose.ROTATE_90)
    task_states = ("normal","normal-hover","active-hover","normal","active","active-hover")
    art["Task"] = atlas([frame(tasks, state, 154, 26) for state in task_states])
    quick = applets / "io.gitgud.catpswin56.quicklaunch/contents/ui/svgs/button.svg"
    art["Quick"] = atlas([Image.new("RGBA", (24, 26)), frame(quick, "hover", 24, 26),
                          frame(quick, "pressed", 24, 26)])
    art["Orb"] = png(start / "orbs/orb_bottom.png")
    art["OrbMiddle"] = png(start / "orbs/orb_middle.png")
    art["OrbTop"] = png(start / "orbs/orb_top.png")
    menu = frame(svgs/"dialog.svgz", "", 206, 253)
    menu_base = Image.new("RGBA", menu.size,(137,140,146,255))
    menu_base.alpha_composite(scaled(reflection, menu.size))
    menu_base.alpha_composite(menu)
    art["Places"] = menu_base.convert("RGB")
    art["BasicPlaces"] = backed(menu, (108, 132, 153))
    art["Paper"] = frame(svgs/"background.svg","",112,88)
    art["Search"] = backed(frame(svgs/"lineedit.svg","base",110,24),paper)
    art["Program"] = atlas([frame(svgs/"menuitem.svg", state, 130, 23) for state in ("new","hover")])
    art["ProgramHot"] = frame(svgs/"menuitem.svg", "hover", 100, 34)
    art["PlaceHot"] = frame(svgs/"sidebaritem.svg", "menuitem", 98, 34)
    user = Image.new("RGBA",(64,64))
    user.paste(scaled(png(root/"misc/fallback-picture.png"),(48,48)),(8,8))
    user.alpha_composite(png(start/"pngs/user-frame.png"))
    art["User"] = user
    buttons = svgs / "startmenu-buttons.svg"
    for name, prefix, width, glyph_size in (("Power","shutdown",54,(16,17)),("Lock","lock",53,(15,16)),
                                            ("More","more",24,(20,21))):
        pieces = []
        for suffix in ("","-hover","-pressed"):
            face = frame(buttons,prefix+suffix,width,24)
            mark = scaled(element(buttons,prefix),glyph_size)
            shift = int(suffix == "-pressed")
            face.alpha_composite(mark,((width-mark.width)//2+shift,(24-mark.height)//2+shift))
            pieces.append(face)
        art[name] = atlas(pieces)
    return art


if __name__ == "__main__":
    cmd = argparse.ArgumentParser(description=__doc__)
    cmd.add_argument("upstream", type=Path)
    cmd.add_argument("basic", type=Path, help="reference sheets from render_basic.py")
    cmd.add_argument("controls", type=Path, help="gtk-2.0 from B00merang-Project/Windows-Vista")
    cmd.add_argument("archive", type=Path)
    args = cmd.parse_args()
    with zipfile.ZipFile(args.archive,"w") as archive:
        for name, image in sorted(build(args.upstream, args.basic, args.controls).items()):
            stream = io.BytesIO()
            image.save(stream, format="BMP")
            item = zipfile.ZipInfo(name + ".bmp")
            archive.writestr(item, stream.getvalue(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
