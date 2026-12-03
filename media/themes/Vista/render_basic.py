# SPDX-License-Identifier: GPL-2.0-or-later
"""Render legacy WINDOW parts at 96 DPI with the public Windows theme API."""
import argparse
import ctypes
import struct
from ctypes import wintypes
from pathlib import Path

from PIL import Image, ImageChops


def api(library, name, result, *arguments):
    function = getattr(library, name)
    function.restype = result
    function.argtypes = arguments
    return function


def render_parts(output, reference):
    gdi = ctypes.WinDLL("gdi32", use_last_error=True)
    ux = ctypes.WinDLL("uxtheme", use_last_error=True)
    ptr = ctypes.c_void_p
    handle = wintypes.HANDLE
    open_theme = api(ux, "OpenThemeData", handle, handle, wintypes.LPCWSTR)
    close_theme = api(ux, "CloseThemeData", wintypes.LONG, handle)
    draw = api(ux, "DrawThemeBackground", wintypes.LONG, handle, handle, ctypes.c_int,
               ctypes.c_int, ctypes.POINTER(wintypes.RECT), ctypes.POINTER(wintypes.RECT))
    create_dc = api(gdi, "CreateCompatibleDC", handle, handle)
    delete_dc = api(gdi, "DeleteDC", wintypes.BOOL, handle)
    create_dib = api(gdi, "CreateDIBSection", handle, handle, ptr, wintypes.UINT,
                     ctypes.POINTER(ptr), handle, wintypes.DWORD)
    select = api(gdi, "SelectObject", handle, handle, handle)
    delete = api(gdi, "DeleteObject", wintypes.BOOL, handle)
    flush = api(gdi, "GdiFlush", wintypes.BOOL)

    if hasattr(ux, "OpenThemeDataForDpi"):
        open_at_dpi = api(ux, "OpenThemeDataForDpi", handle, handle, wintypes.LPCWSTR, wintypes.UINT)
        theme = open_at_dpi(None, "Window", 96)
    else:
        theme = open_theme(None, "Window")
    if not theme:
        raise RuntimeError("The Windows desktop must have an active visual style")

    def render(part, state, width, height, background):
        dc = create_dc(None)
        if not dc:
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            bits = ptr()
            header = struct.pack("<IiiHHIIiiII", 40, width, -height, 1, 32, 0, 0, 0, 0, 0, 0)
            bmp = create_dib(dc, header, 0, ctypes.byref(bits), None, 0)
            if not bmp:
                raise ctypes.WinError(ctypes.get_last_error())
            previous = select(dc, bmp)
            try:
                ctypes.memset(bits, background, width * height * 4)
                rect = wintypes.RECT(0, 0, width, height)
                status = draw(theme, dc, part, state, ctypes.byref(rect), None)
                if status < 0:
                    raise RuntimeError(f"DrawThemeBackground({part}, {state}) failed: {status:#x}")
                flush()
                pixels = ctypes.string_at(bits, width * height * 4)
                return Image.frombytes("RGB", (width, height), pixels, "raw", "BGRX")
            finally:
                select(dc, previous)
                delete(bmp)
        finally:
            delete_dc(dc)

    parts = (("Caption", 1, 66, 28), ("SmallCaption", 2, 5, 19), ("MinCaption", 3, 13, 28),
             ("MaxCaption", 5, 1, 28), ("Left", 7, 8, 92), ("Right", 8, 8, 92),
             ("Bottom", 9, 17, 8), ("Min", 15, 28, 15), ("Max", 17, 28, 15),
             ("Close", 18, 28, 15), ("SmallClose", 19, 13, 13), ("Restore", 21, 28, 15))
    try:
        with Image.open(reference) as picture:
            dialog = picture.convert("RGB")
        active = render(1, 1, 66, 28, 0)
        if (dialog.size != (429, 423) or
                active.crop((32, 0, 33, 28)).tobytes() != dialog.crop((160, 0, 161, 28)).tobytes()):
            raise ValueError("The active WINDOW style must match the Vista SP2 Basic reference")
        output.mkdir(parents=True, exist_ok=True)
        for name, part, width, height in parts:
            count = 8 if part >= 15 else 2
            sheet = Image.new("RGB", (width, height * count))
            for state in range(1, count + 1):
                face = render(part, state, width, height, 0)
                white = render(part, state, width, height, 255)
                outside = ImageChops.subtract(white, face).getchannel("R").point(
                    lambda value: 255 if value == 255 else 0)
                if name == "Close" and state == 1:
                    face = dialog.crop((391, 10, 419, 25))
                face.paste((255, 0, 255), mask=outside)
                sheet.paste(face, (0, (state - 1) * height))
            sheet.save(output / ("Basic" + name + ".png"))
    finally:
        close_theme(theme)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path, help="published Vista SP2 About Windows PNG")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    render_parts(args.output, args.reference)
