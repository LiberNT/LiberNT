#!/usr/bin/env python3
#
# PROJECT:     LiberNT themes
# LICENSE:     MIT (https://spdx.org/licenses/MIT)
# PURPOSE:     Generate the Frutiger Aero Plasma style, Kvantum theme and Aurorae decoration from 7.css values
# COPYRIGHT:   Copyright 2026 LiberNT
#

import json
import math
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NAME = "FrutigerAero"
STYLE = "frutiger-aero"

# gui/_variables.scss, _button.scss, _window.scss, _menu.scss, _listview.scss, _balloon.scss, _progressbar.scss of 7.css
BORDER, BORDER_HOT, BORDER_PRESSED, BORDER_DISABLED = "#8e8f8f", "#3c7fb1", "#6d91ab", "#adb2b5"
SURFACE = "#f0f0f0"
BUTTON = [(0, "#f2f2f2"), (45, "#f2f2f2"), (45, "#ebebeb"), (100, "#cfcfcf")]
BUTTON_HOT = [(0, "#eaf6fd"), (45, "#eaf6fd"), (45, "#bee6fd"), (100, "#a7d9f5")]
BUTTON_PRESSED = [(0, "#e5f4fc"), (30, "#c4e5f6"), (50, "#c4e5f6"), (50, "#98d1ef"), (100, "#68b3db")]
ITEM_BORDER = "#aaddfa"
ITEM = [(0, "#ffffff99"), (90, "#e6ecf5cc"), (100, "#ffffffcc")]
HEADER = [(0, "#ffffff"), (45, "#ffffff"), (45, "#fafafa"), (100, "#f0f0f0")]
HEADER_HOT = [(0, "#f3f9fc"), (45, "#f3f9fc"), (45, "#e4f0f8"), (100, "#d9eaf5")]
CONTROL = [(0, "#ffffff80"), (45, "#ffffff4d"), (50, "#0000001a"), (75, "#0000001a"), (100, "#ffffff80")]
CONTROL_HOT = [(0, "#b6d9ee"), (50, "#b6d9ee"), (50, "#1a6ca1"), (100, "#2aceda")]
CONTROL_PRESSED = [(0, "#86a7bc"), (50, "#86a7bc"), (50, "#092747"), (100, "#0bfdfa")]
CLOSE = [(0, "#e0a197e5"), (25, "#cf796a"), (50, "#cf796a"), (50, "#d54f36"), (100, "#d54f36")]
CLOSE_HOT = [(0, "#fb9d8b"), (25, "#ee6d56"), (50, "#ee6d56"), (50, "#d42809"), (100, "#e48740")]
CLOSE_PRESSED = [(0, "#d1a894"), (25, "#b67562"), (50, "#b67562"), (50, "#7d0d01"), (100, "#ac6620")]
PROGRESS = [(0, "#f3f3f3"), (20, "#fcfcfc"), (40, "#dbdbdb"), (40, "#cacaca"), (100, "#d5d5d5")]
PROGRESS_FILL = [(0, "#acebb5"), (20, "#b2f1bb"), (40, "#99dda5"), (40, "#0bd82c"), (100, "#5fe574")]
# color-schemes/FrutigerAero.colors, [WM] and [Colors:Selection]
GLASS, GLASS_INACTIVE, FOCUS = "#aad7f5", "#d7e8f4", "#2696dc"


def num(value):
    return f"{value:.4f}".rstrip("0").rstrip(".")


def paint(color, name="fill"):
    if color is None:
        return f'{name}="none"'
    if len(color) == 9:
        return f'{name}="{color[:7]}" {name}-opacity="{num(int(color[7:], 16) / 255)}"'
    return f'{name}="{color}"'


class Sheet:
    def __init__(self):
        self.defs, self.body, self.y, self.width = [], [], 0, 400

    def add(self, text):
        self.body.append(text)

    def gradient(self, stops, y1, y2):
        name = f"g{len(self.defs) + 1}"
        items = "".join(f'<stop offset="{num(at / 100)}" {paint(color, "stop").replace("stop=", "stop-color=")}/>'
                        for at, color in stops)
        self.defs.append(f'<linearGradient id="{name}" gradientUnits="userSpaceOnUse" x1="0" y1="{num(y1)}" x2="0" '
                         f'y2="{num(y2)}">{items}</linearGradient>')
        return f'fill="url(#{name})"'

    def rect(self, x, y, w, h, fill):
        return f'<rect x="{num(x)}" y="{num(y)}" width="{num(w)}" height="{num(h)}" {fill}/>'

    def hint(self, name, w, h):
        self.add(f'<rect id="{name}" x="300" y="{num(self.y)}" width="{num(w)}" height="{num(h)}" fill="none"/>')
        self.y += h + 4

    def margins(self, prefix, size):
        top, right, bottom, left = size
        for side, w, h in (("top", 1, top), ("bottom", 1, bottom), ("left", left, 1), ("right", right, 1)):
            if w and h:
                self.hint(f"{prefix}hint-{side}-margin", w, h)

    def text(self):
        defs = f'<defs>{"".join(self.defs)}</defs>\n' if self.defs else ""
        height = num(self.y + 4)
        return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.width}" height="{height}" '
                f'viewBox="0 0 {self.width} {height}">\n{defs}' + "\n".join(self.body) + "\n</svg>\n")

    def frame(self, prefix, stops, border=None, light=None, radius=(3, 3, 3, 3), margin=(4, 4, 4, 4), sides="trbl",
              center="center", middle=20):
        """One nine-piece frame; radius is tl, tr, br, bl, margin and sides are top, right, bottom, left"""
        top, right, bottom, left = margin
        x0, y0, x1, y1 = 10, self.y, 10 + left, self.y + top
        x2, y2 = x1 + 8, y1 + middle
        x3, y3 = x2 + right, y2 + bottom
        stops = stops if isinstance(stops, list) else [(0, stops), (100, stops)]
        flat = len({color for _, color in stops}) == 1
        first, last = paint(stops[0][1]), paint(stops[-1][1])
        body = first if flat else self.gradient(stops, y1, y2)
        lines = [(border, 0)] if border else []
        if light:
            lines.append((light, 1 if border else 0))
        depth = len(lines)

        def corner(cx, cy, dx, dy, w, h, r, horizontal, vertical, fill):
            def outline(inset):
                ix, iy = (inset if vertical else 0), (inset if horizontal else 0)
                size = max(r - inset, 0)
                px, py = cx + dx * ix, cy + dy * iy
                ex, ey = cx + dx * w, cy + dy * h
                arc = f"A{num(size)},{num(size)} 0 0 {1 if dx * dy > 0 else 0} {num(px + dx * size)},{num(py)} " if size else ""
                return (f"M{num(ex)},{num(ey)} L{num(px)},{num(ey)} L{num(px)},{num(py + dy * size)} {arc}"
                        f"L{num(ex)},{num(py)} Z")

            text = f'<path d="{outline(0)}" fill="none"/>'
            for color, inset in lines:
                text += f'<path d="{outline(inset)} {outline(inset + 1)}" fill-rule="evenodd" {paint(color)}/>'
            return text + f'<path d="{outline(depth)}" {fill}/>'

        t, r, b, l = ("t" in sides), ("r" in sides), ("b" in sides), ("l" in sides)
        pieces = {}
        if top and left:
            pieces["topleft"] = corner(x0, y0, 1, 1, left, top, radius[0], t, l, first)
        if top and right:
            pieces["topright"] = corner(x3, y0, -1, 1, right, top, radius[1], t, r, first)
        if bottom and left:
            pieces["bottomleft"] = corner(x0, y3, 1, -1, left, bottom, radius[3], b, l, last)
        if bottom and right:
            pieces["bottomright"] = corner(x3, y3, -1, -1, right, bottom, radius[2], b, r, last)

        def edge(x, y, w, h, on, fill, axis, far):
            inset = depth if on else 0
            text = f'<rect x="{num(x)}" y="{num(y)}" width="{num(w)}" height="{num(h)}" fill="none"/>'
            for color, at in lines if on else []:
                if axis == "x":
                    text += self.rect(x + w - 1 - at if far else x + at, y, 1, h, paint(color))
                else:
                    text += self.rect(x, y + h - 1 - at if far else y + at, w, 1, paint(color))
            if axis == "x":
                return text + self.rect(x if far else x + inset, y, w - inset, h, fill)
            return text + self.rect(x, y if far else y + inset, w, h - inset, fill)

        if top:
            pieces["top"] = edge(x1, y0, 8, top, t, first, "y", False)
        if bottom:
            pieces["bottom"] = edge(x1, y2, 8, bottom, b, last, "y", True)
        if left:
            pieces["left"] = edge(x0, y1, left, middle, l, body, "x", False)
        if right:
            pieces["right"] = edge(x2, y1, right, middle, r, body, "x", True)
        for name, text in pieces.items():
            self.add(f'<g id="{prefix}{name}">{text}</g>')
        self.add(f'<g id="{prefix}{center}">{self.rect(x1, y1, 8, middle, body)}</g>')
        self.y = y3 + 6

    def shadow(self, size, color, strength):
        """Soft shadow tiles around the frame with the falloff of a Gaussian"""
        steps = [(at, f"{color}{round(255 * strength * math.exp(-((at / 100) * 2.2) ** 2) * (1 - (at / 100) ** 4)):02x}")
                 for at in range(0, 101, 10)]
        x, y, s, w = 10, self.y, size, 8

        def stops():
            return "".join(f'<stop offset="{num(at / 100)}" stop-color="{c[:7]}" stop-opacity="{num(int(c[7:], 16) / 255)}"/>'
                           for at, c in steps)

        cells = {"topleft": (x, y, s, s, x + s, y + s), "topright": (x + s + w, y, s, s, x + s + w, y + s),
                 "bottomleft": (x, y + s + w, s, s, x + s, y + s + w),
                 "bottomright": (x + s + w, y + s + w, s, s, x + s + w, y + s + w)}
        for name, (cx, cy, cw, ch, fx, fy) in cells.items():
            grad = f"s{len(self.defs) + 1}"
            self.defs.append(f'<radialGradient id="{grad}" gradientUnits="userSpaceOnUse" cx="{num(fx)}" cy="{num(fy)}" '
                             f'r="{s}">{stops()}</radialGradient>')
            self.add(f'<g id="shadow-{name}">{self.rect(cx, cy, cw, ch, f"""fill="url(#{grad})" """.strip())}</g>')
        edges = {"top": (x + s, y, w, s, 0, y + s, 0, y), "bottom": (x + s, y + s + w, w, s, 0, y + s + w, 0, y + 2 * s + w),
                 "left": (x, y + s, s, w, x + s, 0, x, 0), "right": (x + s + w, y + s, s, w, x + s + w, 0, x + 2 * s + w, 0)}
        for name, (cx, cy, cw, ch, gx1, gy1, gx2, gy2) in edges.items():
            grad = f"s{len(self.defs) + 1}"
            self.defs.append(f'<linearGradient id="{grad}" gradientUnits="userSpaceOnUse" x1="{num(gx1)}" y1="{num(gy1)}" '
                             f'x2="{num(gx2)}" y2="{num(gy2)}">{stops()}</linearGradient>')
            self.add(f'<g id="shadow-{name}">{self.rect(cx, cy, cw, ch, f"""fill="url(#{grad})" """.strip())}</g>')
        self.add(f'<g id="shadow-center">{self.rect(x + s, y + s, w, w, paint(None))}</g>')
        self.y = y + 2 * s + w + 6
        self.margins("shadow-", (s, s, s, s))


def write(path, text):
    target = ROOT / path
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text, encoding="utf-8", newline="\n")


def metadata(ident, name, description, **extra):
    return json.dumps({"KPlugin": {"Authors": [{"Name": "LiberNT"}], "Category": "", "Description": description,
                                   "Id": ident, "License": "MIT", "Name": name, "Version": "1.0"}, **extra},
                      indent=4) + "\n"


def plasma():
    base = f"plasma/desktoptheme/{STYLE}/"

    def surface(path, stops, border, light, radius, margin, pad, shadow, sides="trbl", opaque=False, mask=True):
        sheet = Sheet()
        sheet.frame("", stops, border, light, (radius,) * 4, (margin,) * 4, sides)
        sheet.margins("", pad)
        if mask:
            sheet.frame("mask-", "#000000", None, None, (radius,) * 4, (margin,) * 4)
        sheet.shadow(shadow, "#000000", 0.38)
        write(base + path, sheet.text())

    glass = [(0, "#f2faffd9"), (40, "#dceffbb8"), (40, "#c3e2f5b8"), (100, "#b4daf3b8")]
    solid = [(0, "#f2faff"), (40, "#dceffb"), (40, "#c3e2f5"), (100, "#b4daf3")]
    bar = [(0, "#f2faffbf"), (45, "#cde8f8a6"), (45, "#aad7f5a6"), (100, "#bfe2f7a6")]
    bar_solid = [(at, color[:7]) for at, color in bar]
    tip = [(0, "#ffffff"), (100, "#ebebeb")]
    for folder, dialog, panel in (("", solid, bar_solid), ("translucent/", glass, bar), ("opaque/", solid, bar_solid)):
        surface(folder + "dialogs/background.svg", dialog, "#0000008c", "#ffffffcc", 6, 8, (8, 8, 8, 8), 14)
        surface(folder + "widgets/panel-background.svg", panel, "#00000073", "#ffffffcc", 0, 2, (2, 2, 2, 2), 8, "t")
        surface(folder + "widgets/tooltip.svg", tip, "#00000066", "#ffffffcc", 3, 4, (4, 6, 4, 6), 6)

    def sheet_of(path, frames, extra=None):
        sheet = Sheet()
        for prefix, stops, border, light, pad in frames:
            sheet.frame(prefix, stops, border, light)
            if pad:
                sheet.margins(prefix, pad)
        if extra:
            extra(sheet)
        write(base + "widgets/" + path, sheet.text())

    pad, tight = (4, 8, 4, 8), (3, 4, 3, 4)
    tool = [(0, "#ffffffb3"), (45, "#ffffff66"), (45, "#ffffff33"), (100, "#ffffff80")]
    sheet_of("button.svg", [("normal-", BUTTON, BORDER, "#ffffffcc", pad), ("hover-", BUTTON_HOT, BORDER_HOT, "#ffffffcc", pad),
                            ("pressed-", BUTTON_PRESSED, BORDER_PRESSED, "#0000001a", pad),
                            ("focus-", "#ffffff00", FOCUS, None, None),
                            ("toolbutton-hover-", ITEM, ITEM_BORDER, "#ffffffcc", tight),
                            ("toolbutton-pressed-", BUTTON_PRESSED, BORDER_PRESSED, "#0000001a", tight),
                            ("toolbutton-focus-", "#ffffff00", FOCUS, None, None)])
    sheet_of("lineedit.svg", [("base-", "#ffffff", "#abadb3", None, (3, 5, 3, 5)), ("focus-", "#ffffff00", "#3d7bad", None, None)])
    selected = [(0, "#eaf6fd"), (100, "#c4e5f6")]
    items = [("hover-", ITEM, ITEM_BORDER, "#ffffffcc", tight), ("selected-", selected, "#7da2ce", "#ffffff99", tight),
             ("selected+hover-", [(0, "#dcf0fb"), (100, "#a7d9f5")], "#7da2ce", "#ffffff99", tight),
             ("pressed-", BUTTON_PRESSED, BORDER_PRESSED, "#0000001a", tight)]
    sheet_of("viewitem.svg", items)
    sheet_of("listitem.svg", [("normal-", "#ffffff00", None, None, tight), items[0], items[3]])
    sheet_of("background.svg", [("", solid, "#0000008c", "#ffffffcc", (6, 6, 6, 6))])
    sheet_of("frame.svg", [("", "#ffffff99", "#0000004d", "#ffffff99", tight)])
    sheet_of("plasmoidheading.svg", [("header-", "#ffffff4d", None, None, tight), ("footer-", "#ffffff66", None, None, tight)])
    sheet_of("tabbar.svg", [("north-active-tab-", "#ffffff", BORDER, None, tight), ("south-active-tab-", "#ffffff", BORDER, None, tight)])
    sheet_of("bar_meter_horizontal.svg", [("bar-inactive-", PROGRESS, BORDER, None, None), ("bar-active-", PROGRESS_FILL, None, None, None)],
             lambda s: s.hint("hint-bar-size", 20, 10))
    sheet_of("tasks.svg", [("normal-", tool, "#00000059", "#ffffff99", tight),
                           ("minimized-", [(0, "#ffffff59"), (45, "#ffffff33"), (45, "#ffffff1a"), (100, "#ffffff40")], "#00000040", "#ffffff66", tight),
                           ("hover-", [(0, "#ffffffd9"), (45, "#e4f6ffb3"), (45, "#9fdcf799"), (100, "#5dc4f0cc")], "#0000006b", "#ffffffb3", tight),
                           ("focus-", [(0, "#fffffff2"), (45, "#ffffffbf"), (45, "#ffffff8c"), (100, "#ffffffcc")], "#00000080", "#ffffffcc", tight),
                           ("stack-", tool, "#00000059", "#ffffff99", tight),
                           ("attention-", [(0, "#ffe9b8"), (45, "#ffcf70"), (45, "#ffb52e"), (100, "#ffd98a")], "#8c6a1f", "#ffffff99", tight)])

    def scroll(sheet):
        for name in ("background-vertical-", "background-horizontal-"):
            sheet.frame(name, SURFACE, None, None, (0,) * 4)
        sheet.frame("slider-", BUTTON, BORDER, "#ffffffcc")
        sheet.frame("mouseover-slider-", BUTTON_HOT, BORDER_HOT, "#ffffffcc")
        sheet.hint("hint-scrollbar-size", 17, 17)

    sheet_of("scrollbar.svg", [], scroll)

    def line(sheet):
        sheet.add('<rect id="horizontal-line" x="10" y="0" width="20" height="1" fill="#000000" fill-opacity="0.149"/>')
        sheet.add('<rect id="vertical-line" x="40" y="0" width="1" height="20" fill="#000000" fill-opacity="0.149"/>')
        sheet.y = 24

    sheet_of("line.svg", [], line)

    def radio(sheet):
        for x, name, fill, stroke in ((20, "normal", "#f6f6f6", BORDER), (50, "hover", "#e9f7fe", BORDER_HOT),
                                      (80, "checked", "#f6f6f6", BORDER)):
            sheet.add(f'<g id="{name}"><circle cx="{x}" cy="10" r="10" {paint(fill)}/>'
                      f'<circle cx="{x}" cy="10" r="9.5" fill="none" stroke="{stroke}"/></g>')
        sheet.add('<g id="symbol"><circle cx="110" cy="10" r="4" fill="#1985c0"/>'
                  '<circle cx="110" cy="10" r="3.5" fill="none" stroke="#27506d"/></g>')
        sheet.add('<g id="shadow"><circle cx="140" cy="10" r="10" fill="none"/></g>')
        sheet.y = 24
        sheet.hint("hint-size", 20, 20)

    sheet_of("radiobutton.svg", [], radio)

    def switch(sheet):
        off, on, knob = sheet.gradient(PROGRESS, 0, 22), sheet.gradient([(0, "#9bd8f7"), (45, "#5dbdec"), (45, FOCUS), (100, "#5dc4f0")], 0, 22), sheet.gradient(BUTTON, 2, 20)
        for x, name, fill, stroke in ((10, "inactive", off, BORDER), (70, "active", on, BORDER_HOT)):
            sheet.add(f'<g id="{name}"><rect x="{x}" y="0" width="44" height="22" rx="4" {fill}/>'
                      f'<rect x="{x}.5" y="0.5" width="43" height="21" rx="3.5" fill="none" stroke="{stroke}"/></g>')
        sheet.add(f'<g id="handle"><rect x="133" y="2" width="18" height="18" rx="3" {knob}/>'
                  f'<rect x="133.5" y="2.5" width="17" height="17" rx="2.5" fill="none" stroke="{BORDER}"/></g>')
        sheet.add('<g id="handle-shadow"><rect x="170" y="2" width="20" height="20" rx="4" fill="#000000" fill-opacity="0.1"/></g>')
        sheet.y = 32
        sheet.hint("hint-bar-size", 44, 22)

    sheet_of("switch.svg", [], switch)

    def slider(sheet):
        sheet.frame("groove-", "#e7eaea", "#999999", None, (1,) * 4, (2,) * 4, middle=4)
        sheet.frame("groove-highlight-", FOCUS, BORDER_HOT, None, (1,) * 4, (2,) * 4, middle=4)
        for name, stops, stroke in (("handle", BUTTON, BORDER), ("hover", BUTTON_HOT, BORDER_HOT)):
            fill = sheet.gradient(stops, sheet.y, sheet.y + 18)
            sheet.add(f'<g id="horizontal-slider-{name}"><rect x="10" y="{num(sheet.y)}" width="11" height="18" rx="2" {fill}/>'
                      f'<rect x="10.5" y="{num(sheet.y + 0.5)}" width="10" height="17" rx="1.5" fill="none" stroke="{stroke}"/></g>')
            sheet.y += 24
        sheet.add(f'<g id="horizontal-slider-shadow"><rect x="10" y="{num(sheet.y)}" width="11" height="19" rx="2" fill="#000000" fill-opacity="0.1"/></g>')
        sheet.y += 24
        sheet.hint("hint-handle-size", 11, 18)

    sheet_of("slider.svg", [], slider)
    write(base + "metadata.json", metadata(STYLE, "Frutiger Aero", "Glass style drawn with the values of 7.css",
                                           **{"X-Plasma-API-Minimum-Version": "6.0"}))
    write(base + "plasmarc", """[AdaptiveTransparency]
enabled=true

[BlurBehindEffect]
enabled=true

[ContrastEffect]
enabled=false

[LiberNT:Shadow]
active=2px 2px 14px #00000080, 0 0 4px #00000059
inactive=1px 1px 8px #0000004d, 0 0 3px #00000033
""")


def kvantum():
    sheet = Sheet()
    for state, stops, border, light in (("normal", BUTTON, BORDER, "#ffffffcc"), ("focused", BUTTON_HOT, BORDER_HOT, "#ffffffcc"),
                                        ("pressed", BUTTON_PRESSED, BORDER_PRESSED, "#0000001a"),
                                        ("disabled", "#f4f4f4", BORDER_DISABLED, "#ffffffcc"),
                                        ("default", BUTTON, BORDER_HOT, "#5dc4f0")):
        sheet.frame(f"button-{state}-", stops, border, light, center="@")
    for state, stops, border in (("normal", HEADER, "#d7d7d7"), ("focused", HEADER_HOT, "#a7d8f5"),
                                 ("pressed", BUTTON_PRESSED, BORDER_PRESSED), ("toggled", HEADER_HOT, "#a7d8f5")):
        sheet.frame(f"header-{state}-", stops, border, None, (0,) * 4, (2,) * 4, "rb" if state == "normal" else "trbl", center="@")
    for state, stops, border in (("normal", BUTTON, BORDER), ("focused", BUTTON_HOT, BORDER_HOT),
                                 ("pressed", [(0, "#c4e5f6"), (45, "#c4e5f6"), (45, "#98d1ef"), (100, "#98d1ef")], BORDER_PRESSED),
                                 ("disabled", "#f4f4f4", BORDER_DISABLED)):
        sheet.frame(f"scrollbarslider-{state}-", stops, border, "#ffffffcc", center="@")
    sheet.frame("scrollbargroove-normal-", [(0, "#e5e5e5"), (20, SURFACE), (100, SURFACE)], None, None, (0,) * 4, (0,) * 4, center="@")
    write(f"Kvantum/{NAME}/{NAME}.svg", sheet.text().replace('-@"', '"'))
    frame = "frame=true\nframe.element={0}\nframe.top={1}\nframe.bottom={1}\nframe.left={1}\nframe.right={1}\ninterior=true\ninterior.element={0}\n"
    write(f"Kvantum/{NAME}/{NAME}.kvconfig", f"""[%General]
author=LiberNT
comment=Frutiger Aero: controls drawn with the values of 7.css
scroll_width=17
scroll_min_extent=36
scroll_arrows=false
menu_separator_height=7

[ScrollbarGroove]
frame=false
interior=true
interior.element=scrollbargroove

[ScrollbarSlider]
{frame.format("scrollbarslider", 4)}
[PanelButtonCommand]
{frame.format("button", 4)}text.normal.color=#222222
text.focus.color=#222222
text.press.color=#222222
text.toggle.color=#222222
text.default.color=#222222

[HeaderSection]
{frame.format("header", 2)}text.normal.color=#222222
text.focus.color=#222222
text.press.color=#222222
text.toggle.color=#222222
""")


def aurorae():
    base = f"aurorae/themes/{STYLE}/"
    sheet = Sheet()

    for prefix, color, alpha, border in (("decoration-", GLASS, 0xBF, "#000000b3"), ("decoration-inactive-", GLASS_INACTIVE, 0xA6, "#00000073")):
        sheet.frame(prefix, f"{color}{alpha:02x}", border, "#ffffffdd", (6, 6, 6, 6), (8, 8, 8, 8))
        sheet.margins(prefix, (8, 8, 8, 8))
        sheet.frame(prefix.replace("decoration-", "decoration-maximized-"), f"{color}{alpha:02x}", None, None, (0,) * 4, (1,) * 4)
    sheet.frame("mask-", "#000000", None, None, (6,) * 4, (8,) * 4)
    write(base + "decoration.svg", sheet.text())

    glyphs = Path("aurorae/themes")
    shapes = {"minimize": ((0, 0, 0, 5), "rbl"), "maximize": ((0,) * 4, "rb"), "restore": ((0,) * 4, "rb"),
              "help": ((0, 0, 0, 5), "rbl"), "close": ((0, 0, 5, 0), "rb")}
    for name, (radius, sides) in shapes.items():
        sheet = Sheet()
        close = name == "close"
        dim = [(0, "#ffffff59"), (50, "#ffffff26"), (100, "#ffffff40")]
        states = (("active", CLOSE if close else CONTROL, "#000000b3", close), ("hover", CLOSE_HOT if close else CONTROL_HOT, "#000000b3", True),
                  ("pressed", CLOSE_PRESSED if close else CONTROL_PRESSED, "#000000b3", True), ("inactive", dim, "#0000004d", False),
                  ("deactivated", dim, "#0000004d", False), ("hover-inactive", CLOSE_HOT if close else CONTROL_HOT, "#0000004d", True),
                  ("pressed-inactive", CLOSE_PRESSED if close else CONTROL_PRESSED, "#0000004d", True))
        for state, stops, border, white in states:
            sheet.frame(state + "-", stops, border, "#ffffffaa", radius, (0, 5, 5, 5), sides, middle=15)
            source = (ROOT / glyphs / ("aero-caption" if white else "aero-caption-light") / f"{name}.svg").read_text(encoding="utf-8")
            x = 60
            found = re.findall(r'<image id="(\d+)-(\d+)-' + state + r'-glyph"[^>]*href="([^"]+)"/>', source)
            if not found:
                raise SystemExit(f"{name}: no {state} glyph")
            for w, h, data in found:
                sheet.add(f'<image id="{w}-{h}-{state}-glyph" x="{x}" y="{num(sheet.y)}" width="{w}" height="{h}" href="{data}"/>')
                x += int(w) + 4
            sheet.y += 34
        write(base + f"{name}.svg", sheet.text())
    write(base + f"{STYLE}rc", """[General]
ActiveTextColor=16,48,78
InactiveTextColor=84,108,128
TitleAlignment=Left
TitleVerticalAlignment=Center
Animation=0

[Layout]
BorderLeft=6
BorderRight=6
BorderBottom=6
BorderTop=0
TitleEdgeTop=0
TitleEdgeBottom=9
TitleEdgeLeft=8
TitleEdgeRight=6
TitleBorderLeft=6
TitleBorderRight=6
TitleHeight=21
ButtonWidth=34
ButtonWidthMenu=16
ButtonHeight=21
ButtonSpacing=0
ButtonMarginTop=0
PaddingLeft=0
PaddingTop=0
PaddingRight=0
PaddingBottom=0

[LiberNT:Glass]
blur=12
saturation=1.2
""")
    write(base + "metadata.json", metadata(STYLE, "Frutiger Aero", "Glass window frame drawn with the values of 7.css",
                                           KPackageStructure="KWin/Decoration",
                                           **{"X-LiberNT-Glyphs": "Fluent UI System Icons (MIT), media/themes/KDE/sources/caption-glyphs"}))


def look_and_feel():
    base = "plasma/look-and-feel/org.libernt.frutigeraero/"
    write(base + "metadata.json", metadata("org.libernt.frutigeraero", "Frutiger Aero", "Blue glass in the style of Windows 7",
                                           KPackageStructure="Plasma/LookAndFeel", **{"X-Plasma-APIVersion": "2"}))
    write(base + "contents/defaults", f"""[kdeglobals][General]
AccentColor=38,150,220
ColorScheme={NAME}

[kdeglobals][KDE]
widgetStyle=kvantum

[Kvantum/kvantum.kvconfig][General]
theme={NAME}

[plasmarc][Theme]
name={STYLE}

[kwinrc][org.kde.kdecoration2]
library=org.kde.kwin.aurorae
theme=__aurorae__svg__{STYLE}
""")


if __name__ == "__main__":
    plasma()
    kvantum()
    aurorae()
    look_and_feel()
