# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the Aero, Basic and Metro desktop styles for each supported font size."""
import configparser
import copy
import io
import sys
import zipfile
from pathlib import Path


from controls import surfaces
import metro as metro_art


def update_style(style, size, variant):
    def set_part(part, **properties):
        if not style.has_section(part):
            style.add_section(part)
        style[part].update(properties)

    def picture(part, name, count=1, margins="0, 0, 0, 0", **properties):
        set_part(part, BgType="ImageFile", ImageFile="Vista\\" + name + ".bmp",
                 ImageLayout="Vertical", ImageCount=str(count), SizingType="Stretch",
                 SizingMargins=margins, **properties)

    # Match the source theme's light client controls to its light system colors.
    for section in style.sections():
        if section.startswith("ContentLight::") and section != "ContentLight::Liquid":
            part = section.split("::", 1)[1]
            existing = next((name for name in style.sections() if name.lower() == part.lower()), part)
            set_part(existing, **dict(style[section]))

    set_part("SysMetrics", SizingBorderWidth="1", ActiveCaption="120 122 124", InactiveCaption="145 147 149",
             CaptionText="0 0 0", InactiveCaptionText="65 65 65", Window="255 255 255",
             WindowText="0 0 0", BtnFace="240 240 240", BtnText="0 0 0", Menu="240 240 240",
             MenuText="0 0 0", MenuBar="240 240 240", BtnHighlight="255 255 255",
             BtnShadow="160 160 160", Highlight="51 153 255", HighlightText="255 255 255",
             InfoBk="255 255 225", InfoText="0 0 0", GrayText="109 109 109",
             Light3d="227 227 227", DkShadow3d="105 105 105", Scrollbar="200 200 200")
    if size == "NormalNormal":
        set_part("SysMetrics", CaptionBarHeight="19")
    for prefix in ("", "ContentLight::"):
        picture(prefix + "Button.Pushbutton", "PushButton", 6, "4, 4, 4, 4")
        picture(prefix + "Header.HeaderItem", "HeaderItem", 12, "2, 2, 2, 2",
                Transparent="False")

    for prefix in ("Window.", "ContentLight::Window."):
        for part in ("Caption", "MinCaption", "SmallCaption"):
            picture(prefix + part, "Caption", 2, "9, 9, 6, 2", ContentAlignment="Left",
                    FillColorHint="120 122 124", TextColor="0 0 0", Composited="True", GlowIntensity="96", RoundCornerWidth="12")
            for state, color in (("Active","0 0 0"),("Inactive","65 65 65"),("Disabled","100 100 100")):
                set_part(prefix + part + "(" + state + ")", TextColor=color)
        picture(prefix + "MaxCaption", "MaxCaption", Composited="False", Transparent="False",
                GlowIntensity="0", FillColorHint="13 32 51", TextColor="255 255 255",
                ContentAlignment="Left")
        for state, color in (("Active", "255 255 255"), ("Inactive", "192 192 192"), ("Disabled", "160 160 160")):
            set_part(prefix + "MaxCaption(" + state + ")", TextColor=color)
        for side, margins in (("Left","6, 2, 0, 0"),("Right","2, 6, 0, 0"),("Bottom","9, 9, 2, 6")):
            for part in ("Frame", "SmallFrame"):
                picture(prefix + part + side, side, 2, margins)
        for part in ("Close","SmallClose","Max","Min","Restore"):
            close = part in ("Close","SmallClose")
            picture(prefix + part + "Button", part, 8, Offset="55, 1" if close else "0, 0",
                    OffsetType="TopRight" if close else "LeftOfLastButton", Composited="True",
                    GlyphType="None", ImageSelectType="None", ContentMargins="0, 0, 0, 0")

    for part, margins in (("Caption", "28, 35, 9, 17"), ("SmallCaption", "2, 2, 2, 0"),
                          ("MinCaption", "6, 6, 6, 2"), ("MaxCaption", "0, 0, 6, 0")):
        picture("Basic::Window." + part, "Basic" + part, 2, margins,
                ContentAlignment="Left", TextColor="0 0 0", Composited="False", GlowIntensity="0",
                FillColorHint="185 209 234", Transparent="True", TransparentColor="255 0 255")
        for state in ("Active", "Inactive", "Disabled"):
            set_part("Basic::Window." + part + "(" + state + ")", TextColor="0 0 0")
    set_part("Basic::Window.Caption", Offset="2, 3")
    for side, margins in (("Left", "2, 1, 91, 0"), ("Right", "1, 2, 91, 0"),
                          ("Bottom", "2, 2, 0, 2")):
        for part in ("Frame", "SmallFrame"):
            picture("Basic::Window." + part + side, "Basic" + side, 2, margins)
    for part, offset in (("Close", "38, 10"), ("SmallClose", "16, 3"), ("Max", "2, 0"),
                         ("Min", "2, 0"), ("Restore", "2, 0")):
        picture("Basic::Window." + part + "Button", "Basic" + part, 8, Offset=offset,
                OffsetType="TopRight" if part in ("Close", "SmallClose") else "LeftOfLastButton",
                Composited="False", Transparent="True", TransparentColor="255 0 255",
                GlyphType="None", ImageSelectType="None", ContentMargins="0, 0, 0, 0")

    for name in ("NonClient","NonClientLight"):
        set_part(name + "::Liquid", FillColor="120 122 124", FillColorHint="185 209 234", ColorizationColor="120 122 124",
                 Opacity="56", ColorizationOpacity="56", RoundCornerWidth="12")
    for name in ("Taskbar","TaskbarLight"):
        set_part(name + "::Liquid", FillColor="38 45 54", ColorizationColor="28 30 33",
                 Opacity="195", ColorizationOpacity="195", RoundCornerWidth="0", MinSize="0, 30", GlyphOnly="False")
    set_part("StartMenu::Liquid", FillColor="45 45 46", ColorizationColor="44 42 43",
             Opacity="190", ColorizationOpacity="190", RoundCornerWidth="0")
    for side in ("Bottom","Top","Left","Right"):
        vertical = side in ("Left","Right")
        picture("TaskBar.Background" + side, "BarVertical" if vertical else "Bar",
                margins="1, 1, 0, 0" if vertical else "0, 0, 1, 1")
    for prefix, bar in (("TrayNotifyHoriz","Bar"),("TrayNotifyVert","BarVertical")):
        picture(prefix + "::TrayNotify.Background",bar)
    for prefix in ("TaskBand","TaskBandVert"):
        for part in ("Button","DropdownButton"):
            picture(prefix + "::Toolbar." + part,"Task",6,"5, 5, 4, 4",TextColor="255 255 255")
    picture("QuickLaunch::Toolbar.Button", "Quick", 3, "4, 4, 4, 4")
    for part, asset in (("Start","Orb"),("StartTop","OrbTop"),("StartMiddle","OrbMiddle")):
        picture(part + "::Button.PushButton",asset,3,Composited="True",MinSize="60, 30",
                Transparent="True", TransparentColor="255 0 255")
    panel = "StartMenu::StartPanel."
    picture(panel+"PlacesList","Places",margins="7, 7, 7, 7",Composited="True",
            FillColor="45 45 46",TextColor="255 255 255",BorderColor="44 42 43", RoundCornerWidth="12")
    picture(panel+"ProgList","Paper",margins="7, 7, 7, 7",FillColor="255 255 255",TextColor="0 0 0")
    for part, asset, states in (("UserPicture","User",1),("OpenBox","Search",1),
                                ("MoreProgramsTab","Program",2),("MorePrograms","ProgramHot",1),
                                ("PlacesListSeparator","PlaceHot",1),
                                ("LogoffButtons","Power",3),("Logoff","Lock",3),
                                ("LogoffSplitButtonDropdown","More",3)):
        picture(panel+part,asset,states, "0, 0, 0, 0" if part in ("Logoff","UserPicture","LogoffButtons","LogoffSplitButtonDropdown") else "4, 4, 4, 4")
    set_part(panel+"UserPicture", Composited="True")
    picture(panel+"LogoffButtons(Hot)","Power",3)
    for section in style.sections():
        if section.startswith(panel):
            set_part(section.replace(panel, "Basic::StartPanel."), **dict(style[section]))
    set_part("Basic::StartPanel.PlacesList", ImageFile="Vista\\BasicPlaces.bmp")

    basic = variant == "VistaBasic"
    seven = variant == "Win7"
    metro = variant in ("Win8", "Win8Preview")
    preview = variant == "Win8Preview"
    set_part("Globals", EdgeDkShadowColor="105 105 105", EdgeFillColor="240 240 240",
             EdgeHighLightColor="255 255 255", EdgeLightColor="227 227 227", EdgeShadowColor="160 160 160")
    set_part("SysMetrics", WindowFrame="100 100 100", ActiveBorder="180 180 180", InactiveBorder="244 247 252",
             HotTracking="0 102 204", MenuHilight="51 153 255", GradientActiveCaption="185 209 234",
             GradientInactiveCaption="215 228 242", ScrollbarWidth="17", ScrollbarHeight="17",
             PaddedBorderWidth="4", Background="58 110 165", ActiveCaption="153 180 209",
             InactiveCaption="191 205 219", InactiveCaptionText="0 0 0")
    if size == "NormalNormal":
        set_part("SysMetrics", CaptionBarWidth="19", SMCaptionBarWidth="17", SMCaptionBarHeight="17",
                 SmallCaptionFont="Segoe UI, 8", MenuBarWidth="19", MenuBarHeight="19")
    else:
        font = "Segoe UI, 11" if size == "LargeFontsNormal" else "Segoe UI, 13"
        set_part("SysMetrics", CaptionFont=font, MenuFont=font, StatusFont=font, MsgBoxFont=font,
                 IconTitleFont=font, SmallCaptionFont=font)
    for prefix in ("", "ContentLight::"):
        for edge in ("NoScroll", "HScroll", "VScroll", "HVScroll"):
            part = prefix + "Edit.EditBorder_" + edge
            for state, color in (("", "171 173 179"), ("(Hot)", "126 180 234"),
                                 ("(Focused)", "86 157 229"), ("(Disabled)", "219 223 230")):
                set_part(part + state, BgType="BorderFill", BorderColor=color, BorderSize="1",
                         FillColor="240 240 240" if state == "(Disabled)" else "255 255 255")
        for state, color, edge in (("Hot", "229 243 255", "184 214 251"),
                                   ("Selected", "204 232 255", "125 162 206"),
                                   ("HotSelected", "190 224 254", "105 187 237"),
                                   ("SelectedNotFocus", "235 235 235", "217 217 217")):
            set_part(prefix + "ListView.ListItem(" + state + ")", BgType="BorderFill",
                     BorderSize="1", BorderColor=edge, FillColor=color, TextColor="0 0 0")
        for orientation in ("", "Vert"):
            if not metro:
                margins = "2, 2, 2, 2"
                picture(prefix + "Progress.Bar" + orientation, "Track" + orientation, 1, margins)
                for part in ("Chunk", "Fill"):
                    picture(prefix + "Progress." + part + orientation, "Progress" + orientation, 1, margins)
                suffix = "Vert" if orientation else "Horz"
                picture(prefix + "ScrollBar.ThumbBtn" + suffix, "Thumb" + orientation, 4, margins)
            for state, color in (("Error", "218 42 39"), ("Paused", "255 185 0")):
                set_part(prefix + "Progress.Fill" + orientation + "(" + state + ")",
                         BgType="BorderFill", BorderSize="0", FillColor=color)
        for stem in ("TabItem", "TopTabItem"):
            for edge in ("", "BothEdge", "LeftEdge", "RightEdge"):
                tab = prefix + "Tab." + stem + edge
                set_part(tab, TextShadowType="None", TextColor="0 0 0")
                if not metro:
                    picture(tab, "Tab", 5, "3, 3, 3, 3", Transparent="False")
        if metro:
            for state, fill, border in (("", "225 225 225", "173 173 173"), ("(Normal)", "225 225 225", "173 173 173"),
                                        ("(Hot)", "229 241 251", "0 120 215"), ("(Pressed)", "204 228 247", "0 84 153"),
                                        ("(Defaulted)", "225 225 225", "0 120 215"), ("(Disabled)", "240 240 240", "191 191 191")):
                set_part(prefix + "Button.Pushbutton" + state, BgType="BorderFill", FillColor=fill, BorderColor=border,
                         BorderSize="2" if state == "(Defaulted)" else "1",
                         TextColor="109 109 109" if state == "(Disabled)" else "0 0 0")
            for part in ("Header.HeaderItem", "Progress.Bar", "Progress.BarVert"):
                set_part(prefix + part, BgType="BorderFill", BorderSize="1", BorderColor="200 200 200",
                         FillColor="250 250 250")
            for part in ("Chunk", "Fill", "ChunkVert", "FillVert"):
                set_part(prefix + "Progress." + part, BgType="BorderFill", BorderSize="0", FillColor="6 176 37")

    if basic:
        for section in style.sections():
            if section.startswith("Basic::Window."):
                for prefix in ("", "ContentLight::"):
                    part = prefix + section[len("Basic::"):]
                    style.remove_section(part)
                    set_part(part, **dict(style[section]))
            elif section.startswith("Basic::StartPanel."):
                set_part(section.replace("Basic::", "StartMenu::"), **dict(style[section]))
        for role in ("NonClient", "NonClientLight", "Taskbar", "TaskbarLight", "StartMenu"):
            set_part(role + "::Liquid", Opacity="255", ColorizationOpacity="255")
    if seven:
        for prefix in ("Window.", "ContentLight::Window."):
            for state in ("", "(Active)", "(Inactive)", "(Disabled)"):
                set_part(prefix + "MaxCaption" + state, **dict(style[prefix + "Caption" + state]))
            set_part(prefix + "MaxCaption", SizingMargins="0, 0, 3, 2", Transparent="False")
        for role in ("NonClient", "NonClientLight"):
            set_part(role + "::Liquid", Opacity="92", ColorizationOpacity="92", ColorizationColor="108 155 201")
        for part in ("Start", "StartMiddle", "StartTop"):
            set_part(part + "::Button.PushButton", MinSize="54, 40")
        set_part("StartMenu::Liquid", Opacity="144", ColorizationOpacity="144", FillColor="44 45 46", ColorizationColor="44 45 46")
        set_part(panel + "PlacesList", FillColor="44 45 46", BorderColor="78 100 124")
        for prefix in ("StartMenu", "Basic"):
            for state in ("", "(Hot)"):
                picture(prefix + "::StartPanel.LogoffButtons" + state, "SevenTask", 6,
                        "4, 4, 4, 4", MinSize="96, 24", TextColor="255 255 255")
        for prefix in ("TaskBand", "TaskBandVert"):
            for part in ("Button", "DropdownButton"):
                picture(prefix + "::Toolbar." + part, "SevenTask", 6, "4, 4, 4, 4")
    if metro:
        surface = "Preview" if preview else "Metro"
        tint = " ".join(map(str, bytes.fromhex(metro_art.FRAMES[surface][0][0])))
        opacity = "120" if preview else "255"
        if size == "NormalNormal":
            set_part("SysMetrics", CaptionBarHeight="22", CaptionFont="Segoe UI, 11")
        for role in ("NonClient", "NonClientLight"):
            set_part(role + "::Liquid", FillColor=tint, FillColorHint=tint, ColorizationColor=tint,
                     Opacity=opacity, ColorizationOpacity=opacity, RoundCornerWidth="0")
        for prefix in ("Window.", "ContentLight::Window."):
            for part in ("Caption", "MaxCaption", "SmallCaption", "MinCaption",
                         "FrameLeft", "FrameRight", "FrameBottom",
                         "SmallFrameLeft", "SmallFrameRight", "SmallFrameBottom"):
                section = prefix + part
                edge = "Caption" if part.endswith("Caption") else part.split("Frame")[1]
                margins = {"Caption": "8, 8, 1, 1", "Bottom": "8, 8, 1, 1"}.get(edge, "1, 1, 0, 0")
                for state in ("", "(Active)", "(Inactive)", "(Disabled)"):
                    style.remove_section(section + state)
                picture(section, surface + edge, 2, margins, FillColorHint=tint, ContentAlignment="Center",
                        TextColor="40 40 40", RoundCornerWidth="0", Composited=str(preview),
                        GlowIntensity="144" if preview else "0", Transparent="False")
                if edge == "Caption":
                    for state in ("Active", "Inactive", "Disabled"):
                        set_part(section + "(" + state + ")", TextColor="40 40 40")
            for button in ("Close", "SmallClose", "Min", "Restore", "Max", "Help"):
                section = prefix + button + "Button"
                style.remove_section(section)
                close = button.endswith("Close")
                if preview and button != "Help":
                    name = "Close" if close else button
                    set_part(section, BgType="ImageFile", ImageFile=f"Light\\{name}Button.bmp",
                             ImageLayout="Vertical", ImageCount="8", SizingType="Stretch",
                             SizingMargins="2, 2, 1, 2", Offset="51, 1" if close else "0, 0",
                             GlyphType="None", ImageSelectType="None")
                else:
                    glyph = "Close" if close else button
                    face = "Max" if button in ("Help", "Restore") else button
                    offset = f"{metro_art.FACES[face] + 7}, 1" if close else "0, 0"
                    picture(section, "Metro" + face, 8, Offset=offset, GlyphType="ImageGlyph",
                            ImageSelectType="Dpi", Valign="Bottom" if button == "Min" else "Center",
                            Halign="Center")
                    for index, (dpi, pixels) in enumerate(((96, 12), (120, 16), (144, 20), (192, 24)), 1):
                        pixels = max(pixels, metro_art.GLYPHS[glyph][2])
                        set_part(section, **{f"MinDpi{index}": str(dpi),
                                             f"ImageFile{index}": f"Vista\\Metro{glyph}{pixels}.bmp"})
                set_part(section, Composited="False", ContentMargins="0, 0, 0, 0",
                         OffsetType="TopRight" if close else "LeftOfLastButton")
        for section in style.sections():
            if section.startswith(("Basic::", "StartMenu::StartPanel.", "StartTop::", "StartMiddle::")):
                style.remove_section(section)
        set_part("Start::Button.PushButton", Composited="False")
        set_part("StartMenu::Liquid", Composited="False")
        set_part("Metro::StartPanel.ProgList", MinSize="120, 120", FillColor="24 0 82", TextColor="255 255 255")
        set_part("Metro::StartPanel.PlacesList", FillColor="42 13 102", TextColor="255 255 255")
    if seven or metro:
        bar = "Seven" if seven else "Preview" if preview else "Metro"
        color = "52 64 76" if seven else tint
        alpha = "103" if seven else "168" if preview else "213"
        for role in ("Taskbar", "TaskbarLight"):
            set_part(role + "::Liquid", MinSize="0, 40", GlyphOnly="True", FillColor=color,
                     ColorizationColor=color, Opacity=alpha, ColorizationOpacity=alpha)
        for side in ("Bottom", "Top", "Left", "Right"):
            vertical = side in ("Left", "Right")
            picture("TaskBar.Background" + side, bar + ("BarVertical" if vertical else "Bar"),
                    margins="1, 1, 0, 0" if vertical else "0, 0, 1, 1")
        for role in ("TrayNotifyHoriz", "TrayNotifyVert"):
            picture(role + "::TrayNotify.Background", bar + ("Bar" if role.endswith("Horiz") else "BarVertical"))



def main():
    source, output = map(Path, sys.argv[1:3])
    variants = sys.argv[3:] or ["Vista"]
    glass = output / "glass"
    glass.mkdir(exist_ok=True, parents=True)
    with zipfile.ZipFile(Path(__file__).with_name("bitmaps.zip")) as archive:
        definitions = []
        for image in archive.namelist():
            if Path(image).name != image or not image.endswith(".bmp"):
                raise ValueError(image)
            (glass / image).write_bytes(archive.read(image))
            definitions.append(f'VISTA_{Path(image).stem.upper()}_BMP BITMAP "glass/{image}"')
    for name, data in surfaces():
        (glass / (name + ".bmp")).write_bytes(data)
        definitions.append(f'VISTA_{name.upper()}_BMP BITMAP "glass/{name}.bmp"')
    if "Win8" in variants or "Win8Preview" in variants:
        definitions.append("#ifdef LIBERNT_METRO_STYLE")
        for name, data in metro_art.surfaces():
            (glass / (name + ".bmp")).write_bytes(data)
            definitions.append(f'VISTA_{name.upper()}_BMP BITMAP "glass/{name}.bmp"')
        definitions.append("#endif")
    (output / "vista-art.rcinc").write_text("\n".join(definitions) + "\n", encoding="ascii")
    for name in ("NormalNormal", "LargeFontsNormal", "ExtraLargeNormal"):
        original = configparser.RawConfigParser(strict=False)
        with (source / (name + ".INI")).open(encoding="utf-8-sig") as file:
            original.read_file(file)
        for variant in variants:
            textfiles = output / variant / "textfiles"
            textfiles.mkdir(exist_ok=True, parents=True)
            style = copy.deepcopy(original)
            update_style(style, name, variant)
            text = io.StringIO()
            style.write(text)
            (textfiles / (name + "_utf16.INI")).write_bytes(
                b"\xff\xfe" + text.getvalue().replace("\n", "\r\n").encode("utf-16le"))


if __name__ == "__main__":
    main()
