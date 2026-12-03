# SPDX-License-Identifier: GPL-2.0-or-later
"""Build a native VistaThemePlasma visual style for each supported font size."""
import configparser
import io
import sys
import zipfile
from pathlib import Path


def update_style(style, size):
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


def main():
    source, output = map(Path, sys.argv[1:])
    glass = output / "glass"
    glass.mkdir(exist_ok=True, parents=True)
    with zipfile.ZipFile(Path(__file__).with_name("bitmaps.zip")) as archive:
        definitions = []
        for image in archive.namelist():
            if Path(image).name != image or not image.endswith(".bmp"):
                raise ValueError(image)
            (glass / image).write_bytes(archive.read(image))
            definitions.append(f'VISTA_{Path(image).stem.upper()}_BMP BITMAP "glass/{image}"')
    (output / "vista-art.rcinc").write_text("\n".join(definitions) + "\n", encoding="ascii")
    textfiles = output / "textfiles"
    textfiles.mkdir(exist_ok=True)
    for name in ("NormalNormal","LargeFontsNormal","ExtraLargeNormal"):
        style = configparser.RawConfigParser(strict=False)
        with (source / (name + ".INI")).open(encoding="utf-8-sig") as file:
            style.read_file(file)
        update_style(style, name)
        text = io.StringIO()
        style.write(text)
        (textfiles / (name + "_utf16.INI")).write_bytes(
            b"\xff\xfe" + text.getvalue().replace("\n","\r\n").encode("utf-16le"))


if __name__ == "__main__":
    main()
