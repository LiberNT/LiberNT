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
        self.assertEqual(names, ["Normal Color"])

    def test_desktop(self):
        names = {"vista": "Vista Aero", "vistabasic": "Vista Basic", "win7": "Windows 7"}
        key = style_key
        glass = key in ("vista", "win7")
        buffer = ctypes.create_unicode_buffer(80)
        load = ctypes.WinDLL("user32").LoadStringW
        load.argtypes = [wintypes.HMODULE, wintypes.UINT, wintypes.LPWSTR, ctypes.c_int]
        self.assertGreater(load(self.module, 5000, buffer, len(buffer)), 0)
        self.assertEqual(buffer.value, names[key])
        self.assertGreater(load(self.module, 5008, buffer, len(buffer)), 0)
        self.assertEqual(buffer.value, "Daybreak.png" if key == "win7" else "Aurora.png")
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
                    self.assertEqual(material.getint("RoundCornerWidth"), 12)
                for prefix in ("", "ContentLight::"):
                    cap = style[prefix + "Window.Caption"]
                    self.assertEqual(cap.getboolean("Composited"), glass)
                    self.assertEqual(cap["ContentAlignment"], "Left")
                    self.assertEqual(style[prefix + "Window.MaxCaption"].getboolean("Composited"),
                                     key == "win7")
                    if key == "vistabasic":
                        self.assertEqual(cap["ImageFile"], "Vista\\BasicCaption.bmp")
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
    if style_key != "vista":
        del VistaStyle
    unittest.main()
