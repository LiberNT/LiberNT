#!/usr/bin/env python3
# PROJECT:     LiberNT themes
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Writes the Liber and Liber Dark themes from the Earzu ones with the strong surface tint of the spec
# COPYRIGHT:   Copyright 2026 Eitan Hadar
"""Run from media/themes/KDE: python3 sources/liber/genliber.py"""
import json
import math
import re
import shutil
from pathlib import Path

# Surface chroma in the spec is c0 + c1 * strength, strength 1 for soft (Earzu) and 2.5 for strong (Liber).
RATIO = {False: (0.004 + 0.008 * 2.5) / (0.004 + 0.008), True: (0.006 + 0.011 * 2.5) / (0.006 + 0.011)}
GLASS_CHROMA = {False: 0.006 + 0.008 * 2.5, True: 0.008 + 0.011 * 2.5}
NAMES = {
    False: {"earzu": "liber", "Earzu": "Liber", "title": "Liber"},
    True: {"earzu": "liber-dark", "Earzu": "LiberDark", "title": "Liber Dark"},
}
SOURCES = {False: ("earzu", "Earzu"), True: ("earzu-dark", "EarzuDark")}


def to_oklab(rgb):
    r, g, b = ((v / 255 / 12.92) if v / 255 <= 0.04045 else ((v / 255 + 0.055) / 1.055) ** 2.4 for v in rgb)
    l = (0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b) ** (1 / 3)
    m = (0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b) ** (1 / 3)
    s = (0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b) ** (1 / 3)
    return (0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
            1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s)


def to_rgb(lab):
    l = (lab[0] + 0.3963377774 * lab[1] + 0.2158037573 * lab[2]) ** 3
    m = (lab[0] - 0.1055613458 * lab[1] - 0.0638541728 * lab[2]) ** 3
    s = (lab[0] - 0.0894841775 * lab[1] - 1.2914855480 * lab[2]) ** 3
    linear = (4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
              -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
              -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s)
    out = []
    for v in linear:
        v = min(1.0, max(0.0, v))
        v = v * 12.92 if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055
        out.append(round(v * 255))
    return tuple(out)


def tint(rgb, dark):
    lab = to_oklab(rgb)
    if not 0.003 < math.hypot(lab[1], lab[2]) < 0.035:
        return rgb
    return to_rgb((lab[0], lab[1] * RATIO[dark], lab[2] * RATIO[dark]))


def tint_hex(text, dark):
    return re.sub(r"#([0-9a-fA-F]{6})\b",
                  lambda m: "#%02x%02x%02x" % tint(tuple(bytes.fromhex(m.group(1))), dark), text)


def tint_scheme(text, dark):
    surfaces = {"Window", "SubtleHover", "SubtlePressed", "Selected", "Card", "CardHover", "CardBorder", "Divider",
                "ControlFill", "ControlFillFocus", "ControlStroke", "TabStrip", "TabSelected", "ToolbarBand", "Content",
                "BackgroundNormal", "BackgroundAlternate", "activeBackground", "activeBlend", "inactiveBackground",
                "inactiveBlend", "tint"}
    lines, section = [], ""
    for line in text.splitlines():
        if line.startswith("["):
            section = line
        match = re.fullmatch(r"(\w+)=(\d+),(\d+),(\d+)", line)
        if match and match.group(1) in surfaces and section != "[Colors:Selection]":
            shade = dark or section == "[Colors:Complementary]"
            line = "%s=%d,%d,%d" % ((match.group(1),) + tint(tuple(map(int, match.groups()[1:])), shade))
        lines.append(line)
    return "\n".join(lines) + "\n"


def rename(text, dark):
    low, high = SOURCES[dark]
    text = re.sub(r"org\.libernt\.%s(?!\.start)" % low.replace("-", ""),
                  "org.libernt." + NAMES[dark]["earzu"].replace("-", ""), text)
    text = text.replace("comment=Earzu Dark:", "comment=Liber Dark:")
    text = re.sub(r"(?<![\w.])%s(?![\w-])" % high, NAMES[dark]["Earzu"], text)
    return re.sub(r"(?<![\w.])(__aurorae__svg__)?%s(?![\w.-])" % low,
                  lambda m: (m.group(1) or "") + NAMES[dark]["earzu"], text)


def metadata(path, dark, ident):
    data = json.loads(path.read_text(encoding="utf-8"))
    data["KPlugin"].update({"Id": ident, "Name": NAMES[dark]["title"],
                            "Description": "Liber desktop look, derived from the Earzu theme"})
    data["KPlugin"]["Authors"].append({"Name": "Eitan Hadar"})
    path.write_text(json.dumps(data, indent=4) + "\n", encoding="utf-8", newline="\n")


def package(source, target, dark, ident):
    if target.exists():
        shutil.rmtree(target)
    for item in sorted(p for p in source.rglob("*") if p.is_file()):
        name = item.relative_to(source).as_posix().replace(SOURCES[dark][0] + "rc", NAMES[dark]["earzu"] + "rc")
        out = target / name.replace(SOURCES[dark][1], NAMES[dark]["Earzu"])
        out.parent.mkdir(parents=True, exist_ok=True)
        text = item.read_text(encoding="utf-8")
        if item.suffix == ".svg":
            text = tint_hex(text, dark)
        elif item.suffix != ".json":
            text = tint_scheme(rename(text, dark), dark)
        if item.name == "plasmarc":
            text = re.sub(r"tint-chroma=.*", "tint-chroma=%g" % round(GLASS_CHROMA[dark], 4), text)
            text = re.sub(r"window-close-scale=.*", "window-close-scale=0.94", text)
            text = re.sub(r"window-close-duration=.*", "window-close-duration=200", text)
        if item.name == "defaults":
            text += "\n[LiberNT:Mode]\nLight=org.libernt.liber\nDark=org.libernt.liberdark\n"
        if item.suffix == ".js":
            text = text.replace('dock.alignment = "center"', 'dock.alignment = "left"')
            assert 'dock.alignment = "left"' in text
        out.write_text(text, encoding="utf-8", newline="\n")
    if (target / "metadata.json").exists():
        metadata(target / "metadata.json", dark, ident)


for mode in (False, True):
    old, new = SOURCES[mode], NAMES[mode]
    look = "plasma/look-and-feel/org.libernt."
    package(Path("plasma/desktoptheme") / old[0], Path("plasma/desktoptheme") / new["earzu"], mode, new["earzu"])
    package(Path("aurorae/themes") / old[0], Path("aurorae/themes") / new["earzu"], mode, new["earzu"])
    package(Path("Kvantum") / old[1], Path("Kvantum") / new["Earzu"], mode, new["Earzu"])
    package(Path(look + old[0].replace("-", "")), Path(look + new["earzu"].replace("-", "")), mode,
            "org.libernt." + new["earzu"].replace("-", ""))
    scheme = rename(Path("color-schemes/%s.colors" % old[1]).read_text(encoding="utf-8"), mode)
    Path("color-schemes/%s.colors" % new["Earzu"]).write_text(tint_scheme(scheme, mode), encoding="utf-8", newline="\n")
