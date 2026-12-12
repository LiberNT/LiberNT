# SPDX-License-Identifier: GPL-2.0-or-later
"""Check a packaged desktop style on Windows without activating it. Pass its path as argv[1]."""

import configparser
import zipfile
import ctypes
import struct
import sys
import unittest
from ctypes import wintypes
from pathlib import Path


class StylePackage(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        cls.load = kernel.LoadLibraryExW
        cls.load.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
        cls.load.restype = wintypes.HMODULE
        cls.find = kernel.FindResourceW
        cls.find.argtypes = [wintypes.HMODULE, wintypes.LPCWSTR, ctypes.c_void_p]
        cls.find.restype = wintypes.HRSRC
        cls.size = kernel.SizeofResource
        cls.size.argtypes = [wintypes.HMODULE, wintypes.HRSRC]
        cls.size.restype = wintypes.DWORD
        cls.read = kernel.LoadResource
        cls.read.argtypes = [wintypes.HMODULE, wintypes.HRSRC]
        cls.read.restype = wintypes.HGLOBAL
        cls.lock = kernel.LockResource
        cls.lock.argtypes = [wintypes.HGLOBAL]
        cls.lock.restype = ctypes.c_void_p
        cls.module = cls.load(str(package), None, 2)
        if not cls.module:
            raise ctypes.WinError(ctypes.get_last_error())
        kernel.FreeLibrary.argtypes = [wintypes.HMODULE]
        cls.addClassCleanup(kernel.FreeLibrary, cls.module)

    def resource(self, name, kind):
        entry = self.find(self.module, name, kind)
        self.assertTrue(entry, str(name))
        address = self.lock(self.read(self.module, entry))
        self.assertTrue(address, name)
        return ctypes.string_at(address, self.size(self.module, entry))

    def resource_list(self, kind):
        name = ctypes.cast(ctypes.c_void_p(1), wintypes.LPCWSTR)
        data = self.resource(name, ctypes.cast(ctypes.c_wchar_p(kind), ctypes.c_void_p))
        text = data.decode("utf-16le")
        self.assertTrue(text.endswith("\0\0"))
        return text.rstrip("\0").split("\0")

    def ini(self, size):
        kind = ctypes.c_wchar_p("TEXTFILE")
        style = configparser.RawConfigParser()
        style.read_string(self.resource(size + "_INI", ctypes.cast(kind, ctypes.c_void_p)).decode("utf-16"))
        return style


class DesktopStyle(StylePackage):
    def test_variations(self):
        names = self.resource_list("COLORNAMES")
        sizes = self.resource_list("SIZENAMES")
        entries = self.resource_list("FILERESNAMES")
        self.assertEqual(sizes, ["Normal Size", "Large Fonts", "Extra Large Fonts"])
        self.assertEqual(len(entries), len(sizes) * len(names))
        if style_key != "win8":
            self.assertEqual(names, ["Normal Color"])
            return
        self.assertEqual(names, ["Normal Color", "Release Preview"])
        for i, size in enumerate(sizes):
            with self.subTest(size=size):
                normal = self.ini(entries[i][:-4])
                preview = self.ini(entries[i + len(sizes)][:-4])
                for role in ("NonClient", "NonClientLight"):
                    self.assertEqual(normal[role + "::Liquid"].getint("Opacity"), 255)
                    self.assertTrue(0 < preview[role + "::Liquid"].getint("Opacity") < 255)
                for prefix in ("", "ContentLight::"):
                    self.assertFalse(normal[prefix + "Window.Caption"].getboolean("Composited"))
                    self.assertTrue(preview[prefix + "Window.Caption"].getboolean("Composited"))
                    self.assertTrue(preview[prefix + "Window.MaxCaption"].getboolean("Composited"))
                    self.assertEqual(preview[prefix + "Window.Caption"]["ContentAlignment"], "Center")
                    for style in normal, preview:
                        self.assertEqual(style[prefix + "Window.Caption(Inactive)"]["TextColor"], "40 40 40")
                    self.assertGreater(preview[prefix + "Window.Caption"].getint("GlowIntensity"), 0)
                    self.assertEqual(normal[prefix + "Window.Caption"].getint("GlowIntensity"), 0)
                self.assertEqual(preview["SysMetrics"], normal["SysMetrics"])
                self.assertEqual(preview["Metro::StartPanel.ProgList"], normal["Metro::StartPanel.ProgList"])
                self.assertLess(preview["Taskbar::Liquid"].getint("Opacity"), normal["Taskbar::Liquid"].getint("Opacity"))

    def test_caption_resources(self):
        names = self.resource_list("FILERESNAMES")
        for index, name in enumerate(names):
            style = self.ini(name[:-4])
            preview = index >= 3
            if index % 3 == 0:
                with self.subTest(name=name, part="metrics"):
                    self.assertEqual(style["SysMetrics"].getint("CaptionBarHeight"), 22)
                    self.assertEqual(style["SysMetrics"]["CaptionFont"], "Segoe UI, 11")
            for prefix in ("Window.", "ContentLight::Window."):
                for part in ("Caption", "MaxCaption", "SmallCaption", "MinCaption",
                             "FrameLeft", "FrameRight", "FrameBottom",
                             "SmallFrameLeft", "SmallFrameRight", "SmallFrameBottom"):
                    with self.subTest(name=name, part=prefix + part):
                        entry = style[prefix + part]
                        self.assertEqual(entry["BgType"], "ImageFile")
                        self.assertEqual(entry.getint("ImageCount"), 2)
                        self.assertEqual(entry.getboolean("Composited"), preview)
                        sheet = self.resource(entry["ImageFile"].upper().replace("\\", "_").replace(".", "_"), 2)
                        offset, w, h = struct.unpack_from("<Iii", sheet)
                        self.assertEqual(struct.unpack_from("<H", sheet, 14)[0], 24)
                        stride = (3 * w + 3) & ~3
                        def pixel(x, y):
                            i = offset + (h - y - 1) * stride + 3 * x
                            return sheet[i:i + 3][::-1].hex()
                        mid = w // 2, h // 4
                        self.assertNotEqual(pixel(*mid), pixel(mid[0], mid[1] + h // 2))
                        if not preview:
                            self.assertEqual(pixel(mid[0], mid[1] + h // 2), "ebebeb")
                        if part == "Caption":
                            self.assertNotEqual(pixel(*mid), pixel(mid[0], 0))
                            self.assertNotEqual(pixel(*mid), pixel(mid[0], h // 2 - 1))
                for part in ("Close", "SmallClose", "Min", "Max", "Restore", "Help"):
                    with self.subTest(name=name, part=prefix + part):
                        entry = style[prefix + part + "Button"]
                        self.assertFalse(entry.getboolean("GlyphOnly", False))
                        self.assertEqual(entry.getint("ImageCount"), 8)
                        self.assertEqual(entry["ImageLayout"], "Vertical")
                        close = part in ("Close", "SmallClose")
                        self.assertEqual(entry["OffsetType"], "TopRight" if close else "LeftOfLastButton")
                        sheet = self.resource(entry["ImageFile"].upper().replace("\\", "_").replace(".", "_"), 2)
                        offset, w, h = struct.unpack_from("<Iii", sheet)
                        self.assertEqual(struct.unpack_from("<H", sheet, 14)[0], 32)
                        def rgba(state, x, y):
                            i = offset + ((h - state * (h // 8) - 1 - y) * w + x) * 4
                            return sheet[i:i + 3][::-1].hex() + sheet[i + 3:i + 4].hex()
                        if preview and part != "Help":
                            self.assertEqual(entry["GlyphType"], "None")
                            self.assertEqual((w, h), (46 if close else 28 if part == "Min" else 26, 168))
                            self.assertEqual(entry["Offset"], "51, 1" if close else "0, 0")
                            self.assertNotEqual(rgba(0, 5, 10), rgba(4, 5, 10))
                            self.assertNotEqual(rgba(0, 5, 10), rgba(0, 5, 19))
                            self.assertLess(int(rgba(4, 5, 10)[6:], 16), 32)
                            # Inactive faces are clear. The outlined symbol must still be legible.
                            self.assertGreater(max(int(rgba(4, x, y)[6:], 16)
                                                   for x in range(w // 2 - 5, w // 2 + 5)
                                                   for y in range(4, 17)), 190)
                            continue
                        width = {"Close": 45, "SmallClose": 28, "Min": 28}.get(part, 26)
                        self.assertEqual((w, h), (width, 160))
                        self.assertEqual(entry["Offset"], f"{width + 7}, 1" if close else "0, 0")
                        self.assertEqual(entry["GlyphType"], "ImageGlyph")
                        self.assertEqual(entry["ImageSelectType"], "Dpi")
                        self.assertEqual(entry["Valign"], "Bottom" if part == "Min" else "Center")
                        for n in range(1, 5):
                            image = entry["ImageFile" + str(n)]
                            glyph = self.resource(image.upper().replace("\\", "_").replace(".", "_"), 2)
                            offset_glyph, size, rows = struct.unpack_from("<Iii", glyph)
                            self.assertEqual(rows, size * 8)
                            self.assertEqual(struct.unpack_from("<H", glyph, 14)[0], 32)
                            self.assertEqual(entry.getint("MinDpi" + str(n)), (96, 120, 144, 192)[n - 1])
                            minimum = 16 if part in ("Restore", "Help") else 12
                            self.assertEqual(size, max(minimum, (12, 16, 20, 24)[n - 1]))
                            # DIB rows run bottom up. Check the visible ink in all eight states.
                            ink = 255 if close else 40
                            for state, shade in enumerate((ink, 255, 255, 146) * 2):
                                start = offset_glyph + (7 - state) * 4 * size * size
                                pixels = glyph[start:start + 4 * size * size]
                                alpha = pixels[3::4]
                                self.assertGreater(max(alpha), 160)
                                self.assertEqual(min(alpha), 0)
                                colors = {pixels[i:i + 3] for i in range(0, len(pixels), 4) if pixels[i + 3]}
                                self.assertEqual(colors, {bytes([shade]) * 3})
                                if n == 1 and state == 0:
                                    x, y = zip(*[(i % size, i // size) for i, a in enumerate(alpha) if a])
                                    bounds = (max(x) - min(x) + 1, max(y) - min(y) + 1)
                                    expected = {"Min": (8, 2), "Max": (10, 8), "Help": (6, 12)}
                                    self.assertEqual(bounds, expected.get(part, (10, 10)))
                        self.assertEqual(rgba(0, 5, 5), "c75050ff" if close else "00000000")
                        self.assertEqual(rgba(4, 5, 5), "bcbcbcff" if close else "00000000")
                        self.assertEqual(rgba(3, 5, 5), rgba(7, 5, 5))
                        for state in (1, 5):
                            self.assertEqual(rgba(state, 5, 5), "e04343ff" if close else "3665b3ff")
                            self.assertEqual(rgba(state + 1, 5, 5), "993d3dff" if close else "3d6099ff")

    def test_desktop(self):
        names = {"vista": "Vista Aero", "vistabasic": "Vista Basic", "win7": "Windows 7",
                 "win8": "Windows 8"}
        key = style_key
        metro = key == "win8"
        glass = key in ("vista", "win7")
        buffer = ctypes.create_unicode_buffer(80)
        load = ctypes.WinDLL("user32").LoadStringW
        load.argtypes = [wintypes.HMODULE, wintypes.UINT, wintypes.LPWSTR, ctypes.c_int]
        self.assertGreater(load(self.module, 5000, buffer, len(buffer)), 0)
        self.assertEqual(buffer.value, names[key])
        self.assertGreater(load(self.module, 5008, buffer, len(buffer)), 0)
        self.assertEqual(buffer.value, "Daisies.png" if metro else "Daybreak.png" if key == "win7" else "Aurora.png")
        for size in ("NORMALNORMAL", "LARGEFONTSNORMAL", "EXTRALARGENORMAL"):
            with self.subTest(size=size):
                style = self.ini(size)
                metrics = style["SysMetrics"]
                self.assertEqual(metrics["WindowFrame"], "100 100 100")
                self.assertEqual(metrics["HotTracking"], "0 102 204")
                self.assertEqual(metrics["MenuHilight"], "51 153 255")
                self.assertEqual(metrics.getint("PaddedBorderWidth"), 4)
                self.assertEqual(metrics.getint("ScrollbarWidth"), 17)
                self.assertEqual(metrics.getint("ScrollbarHeight"), 17)
                if size == "NORMALNORMAL":
                    self.assertEqual(metrics.getint("CaptionBarWidth"), 19)
                    self.assertEqual(metrics.getint("SMCaptionBarHeight"), 17)
                for role in ("Taskbar", "TaskbarLight"):
                    bar = style[role + "::Liquid"]
                    self.assertEqual(bar["MinSize"], "0, 30" if key.startswith("vista") else "0, 40")
                    self.assertEqual(bar.getboolean("GlyphOnly"), not key.startswith("vista"))
                if key == "win7":
                    liquid = style["StartMenu::Liquid"]
                    with self.subTest(surface="places"):
                        self.assertEqual(liquid["FillColor"], liquid["ColorizationColor"])
                    with self.subTest(surface="bar"):
                        bar = style["Taskbar::Liquid"]
                        self.assertLess(bar.getint("Opacity"), 115)
                        tint = tuple(map(int, bar["FillColor"].split()))
                        self.assertEqual(bar["FillColor"], bar["ColorizationColor"])
                        for vertical in (False, True):
                            image = self.resource("VISTA_SEVENBAR" + ("VERTICAL" if vertical else "") + "_BMP", 2)
                            offset, w, h = struct.unpack_from("<Iii", image)
                            self.assertEqual((w, h), (40, 8) if vertical else (8, 40))
                            stride = (3 * w + 3) & ~3
                            for row in range(2, 40):
                                x, y = (row, 3) if vertical else (3, row)
                                start = offset + (h - y - 1) * stride + 3 * x
                                rgb = image[start:start + 3][::-1]
                                self.assertLessEqual(max(abs(c - k) for c, k in zip(rgb, tint)), 12)
                for role in ("NonClient", "NonClientLight"):
                    material = style[role + "::Liquid"]
                    self.assertEqual(material.getint("Opacity") < 255, glass)
                    self.assertEqual(material.getint("RoundCornerWidth"), 0 if metro else 12)
                for prefix in ("", "ContentLight::"):
                    cap = style[prefix + "Window.Caption"]
                    self.assertEqual(cap.getboolean("Composited"), glass)
                    self.assertEqual(cap["ContentAlignment"], "Center" if metro else "Left")
                    self.assertEqual(style[prefix + "Window.MaxCaption"].getboolean("Composited"),
                                     key == "win7")
                    if key == "vistabasic":
                        self.assertEqual(cap["ImageFile"], "Vista\\BasicCaption.bmp")
                    if metro:
                        self.assertEqual(cap["ImageFile"], "Vista\\MetroCaption.bmp")
                        self.assertEqual(cap["FillColorHint"], style["NonClient::Liquid"]["FillColor"])
                        self.assertEqual(style[prefix+"Button.Pushbutton"]["BgType"], "BorderFill")
                        self.assertEqual(style["Metro::StartPanel.ProgList"]["MinSize"], "120, 120")
                    else:
                        self.assertEqual(style[prefix+"Progress.Chunk"]["ImageFile"], "Vista\\Progress.bmp")
                        self.assertEqual(style[prefix+"Tab.TabItem"]["ImageFile"], "Vista\\Tab.bmp")
                for name in style.sections():
                    part = style[name]
                    image = part.get("imagefile", "")
                    if not image.startswith("Vista\\"):
                        continue
                    dib = self.resource(image.upper().replace("\\","_").replace(".","_"), 2)
                    w,h = struct.unpack_from("<ii", dib, 4)
                    frames = part.getint("ImageCount", fallback=1)
                    self.assertGreater(w, 0, name)
                    self.assertGreater(h, 0, name)
                    self.assertEqual(h % frames, 0, name)


class VistaStyle(StylePackage):
    def test_picker_name(self):
        buffer = ctypes.create_unicode_buffer(80)
        load_string = ctypes.WinDLL("user32").LoadStringW
        load_string.argtypes = [wintypes.HMODULE, wintypes.UINT, wintypes.LPWSTR, ctypes.c_int]
        self.assertGreater(load_string(self.module, 5000, buffer, len(buffer)), 0)
        self.assertEqual(buffer.value, "Vista Aero")
        self.assertGreater(load_string(self.module, 5001, buffer, len(buffer)), 0)

    def test_upstream_sprites_survive_packaging(self):
        with zipfile.ZipFile(Path(__file__).with_name("bitmaps.zip")) as images:
            for filename in images.namelist():
                with self.subTest(bitmap=filename):
                    name = "VISTA_" + filename.upper().replace(".", "_")
                    self.assertEqual(self.resource(name, 2), images.read(filename)[14:])

    def test_layer_alpha(self):
        def pixel(name, x, y):
            dib = self.resource("VISTA_" + name + "_BMP", 2)
            width, height, _, depth = struct.unpack_from("<iiHH", dib, 4)
            self.assertEqual(depth, 32)
            start = struct.unpack_from("<I", dib)[0] + 4 * ((height - 1 - y) * width + x)
            return tuple(dib[start:start + 4])

        self.assertEqual(pixel("USER", 0, 0)[3], 0)
        self.assertGreater(pixel("USER", 15, 4)[3], 0)
        self.assertLess(pixel("USER", 15, 4)[3], 255)
        self.assertLess(pixel("PAPER", 0, 0)[3], 8)
        self.assertEqual(pixel("CLOSE", 8, 8)[3], 204)
        self.assertEqual(pixel("CLOSE", 24, 8), (240, 240, 240, 255))

    def samples(self, name, frames, x, y):
        bitmap = self.resource("VISTA_" + name + "_BMP", 2)
        width, height, _, bits = struct.unpack_from("<iiHH", bitmap, 4)
        self.assertEqual(height % frames, 0)
        stride = (width * bits + 31) // 32 * 4
        offset = struct.unpack_from("<I", bitmap)[0]
        colors = []
        for state in range(frames):
            row = height - 1 - (state * (height // frames) + y)
            pixel = offset + row * stride + x * (bits // 8)
            colors.append(tuple(bitmap[pixel:pixel + 3][::-1]))
        return colors

    def test_basic_and_aero_frames(self):
        self.assertEqual(self.samples("BASICCAPTION", 2, 32, 2), [(152, 180, 208), (191, 205, 219)])
        self.assertEqual(self.samples("BASICCAPTION", 2, 32, 27), [(185, 209, 234), (215, 228, 242)])
        self.assertEqual(self.samples("BASICRIGHT", 2, 6, 80), [(63, 206, 242), (233, 236, 243)])
        self.assertEqual(self.samples("BASICBOTTOM", 2, 8, 6), [(40, 207, 228), (233, 236, 243)])
        self.assertEqual(self.samples("BASICCLOSE", 8, 4, 7)[0], (184, 67, 44))
        self.assertEqual(self.samples("MAXCAPTION", 1, 200, 0), [(22, 41, 59)])
        self.assertEqual(self.samples("MAXCAPTION", 1, 600, 7), [(13, 32, 50)])
        self.assertEqual(self.samples("RIGHT", 2, 7, 1), [(44, 211, 254), (208, 209, 210)])
        self.assertEqual(struct.unpack_from("<ii", self.resource("VISTA_BASICCLOSE_BMP", 2), 4), (28, 120))

    def test_vista_control_states(self):
        self.assertEqual(self.samples("PUSHBUTTON", 6, 37, 11),
                         [(221, 221, 221), (190, 230, 253), (196, 229, 246),
                          (238, 238, 238), (210, 228, 238), (210, 228, 238)])
        self.assertEqual(self.samples("HEADERITEM", 12, 2, 9),
                         [(252, 252, 252), (241, 246, 251), (246, 247, 248)] * 4)

    def test_all_font_sizes(self):
        for size in ("NORMALNORMAL", "LARGEFONTSNORMAL", "EXTRALARGENORMAL"):
            with self.subTest(size=size):
                kind = ctypes.c_wchar_p("TEXTFILE")
                text = self.resource(size + "_INI", ctypes.cast(kind, ctypes.c_void_p))
                style = configparser.RawConfigParser()
                style.read_string(text.decode("utf-16"))
                for prefix in ("", "ContentLight::"):
                    maximized = style[prefix + "Window.MaxCaption"]
                    self.assertFalse(maximized.getboolean("Composited"))
                    self.assertEqual(maximized["ImageFile"], "Vista\\MaxCaption.bmp")
                    self.assertEqual(style[prefix + "Window.MaxCaption(Active)"]["TextColor"], "255 255 255")
                    for part, asset, count, margins in (
                            ("Button.Pushbutton", "PushButton", 6, "4, 4, 4, 4"),
                            ("Header.HeaderItem", "HeaderItem", 12, "2, 2, 2, 2")):
                        control = style[prefix + part]
                        self.assertEqual(control["BgType"], "ImageFile")
                        self.assertEqual(control["ImageFile"], "Vista\\" + asset + ".bmp")
                        self.assertEqual(control.getint("ImageCount"), count)
                        self.assertEqual(control["SizingMargins"], margins)
                self.assertEqual(style["SysMetrics"].getint("SizingBorderWidth"), 1)
                if size == "NORMALNORMAL":
                    self.assertEqual(style["SysMetrics"].getint("CaptionBarHeight"), 19)
                for role in ("NonClient", "NonClientLight", "Taskbar", "TaskbarLight", "StartMenu"):
                    material = style[role + "::Liquid"]
                    self.assertTrue(material.getboolean("Composited"))
                    self.assertTrue(0 < material.getint("Opacity") < 255)
                self.assertEqual(style["NonClient::Liquid"].getint("RoundCornerWidth"), 12)
                self.assertEqual(style["StartMenu::StartPanel.PlacesList"].getint("RoundCornerWidth"), 12)
                self.assertFalse(style["Basic::Window.Caption"].getboolean("Composited"))
                self.assertEqual(style["Basic::Window.Caption"].getint("GlowIntensity"), 0)
                self.assertEqual(style["Basic::Window.Caption"]["Offset"], "2, 3")
                self.assertEqual(style["Basic::Window.CloseButton"]["Offset"], "38, 10")
                self.assertNotEqual(style["Basic::StartPanel.PlacesList"]["ImageFile"],
                                    style["StartMenu::StartPanel.PlacesList"]["ImageFile"])
                self.assertFalse(style["Taskbar::Liquid"].getboolean("GlyphOnly"))
                self.assertTrue(style["Start::Button.PushButton"].getboolean("Composited"))
                for part in ("Window.Caption", "Window.CloseButton", "ContentLight::Window.CloseButton",
                             "Basic::Window.Caption", "Basic::Window.CloseButton", "Basic::StartPanel.PlacesList",
                             "QuickLaunch::Toolbar.Button", "Start::Button.PushButton", "TaskBand::Toolbar.Button",
                             "TaskBar.BackgroundLeft", "TaskBar.BackgroundBottom",
                             "StartMenu::StartPanel.PlacesList", "StartMenu::StartPanel.LogoffButtons"):
                    art = style[part]
                    name = art["ImageFile"].upper().replace("\\", "_").replace(".", "_")
                    dib = self.resource(name, 2)
                    width, height = struct.unpack_from("<ii", dib, 4)
                    frames = art.getint("ImageCount")
                    self.assertEqual(height % frames, 0)
                    self.assertGreater(width, 1)
                    self.assertGreater(height // frames, 1)
                    if frames > 1:
                        bpp = struct.unpack_from("<H", dib, 14)[0]
                        stride = ((width * bpp + 31) // 32) * 4
                        frame_size = stride * (height // frames)
                        pixels = dib[struct.unpack_from("<I", dib)[0]:]
                        self.assertEqual(len(pixels), frame_size * frames)
                        self.assertNotEqual(pixels[-frame_size:], pixels[-2 * frame_size:-frame_size])


if __name__ == "__main__":
    package = Path(sys.argv.pop(1)).resolve()
    style_key = package.stem.lower()
    if style_key == "windows8":  # Build output name before installation.
        style_key = "win8"
    if style_key != "vista":
        del VistaStyle
    if style_key != "win8":
        del DesktopStyle.test_caption_resources
    unittest.main()
