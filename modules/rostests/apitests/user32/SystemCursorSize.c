/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The system cursors and icons have the size of the system DPI, and 32 pixels for a DPI unaware thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
BOOL
ImageSize(
    HICON hIcon,
    SIZE *Size)
{
    ICONINFO Info;
    BITMAP Bitmap;
    BOOL Result;

    if (!GetIconInfo(hIcon, &Info))
        return FALSE;
    Result = GetObjectW(Info.hbmMask, sizeof(Bitmap), &Bitmap) != 0;
    Size->cx = Bitmap.bmWidth;
    Size->cy = Info.hbmColor ? Bitmap.bmHeight : Bitmap.bmHeight / 2;
    DeleteObject(Info.hbmMask);
    if (Info.hbmColor)
        DeleteObject(Info.hbmColor);
    return Result;
}

START_TEST(SystemCursorSize)
{
    static const WORD Cursors[] = { 32512, 32513, 32514, 32515, 32516, 32642, 32643, 32644, 32645, 32646, 32648, 32649, 32650 };
    static const WORD Icons[] = { 32512, 32513, 32514, 32515, 32516, 32518 };
    static const struct
    {
        PCSTR Name;
        DPI_AWARENESS_CONTEXT Context;
    } Threads[] =
    {
        { "unaware", DPI_AWARENESS_CONTEXT_UNAWARE },
        { "system aware", DPI_AWARENESS_CONTEXT_SYSTEM_AWARE },
        { "per monitor", DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 },
    };
    DPI_AWARENESS_CONTEXT Previous;
    INT CursorSize, IconSize, Expected;
    CURSORINFO Pointer;
    HICON hIcon;
    SIZE Size;
    UINT i, j;

    Previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    CursorSize = GetSystemMetrics(SM_CXCURSOR);
    IconSize = GetSystemMetrics(SM_CXICON);
    trace("System DPI %u, cursors %d, icons %d\n", GetDpiForSystem(), CursorSize, IconSize);
    ok_int(IconSize, MulDiv(32, GetDpiForSystem(), 96));

    for (i = 0; i < _countof(Threads); i++)
    {
        SetThreadDpiAwarenessContext(Threads[i].Context);
        for (j = 0; j < _countof(Cursors); j++)
        {
            hIcon = (HICON)LoadCursorW(NULL, MAKEINTRESOURCEW(Cursors[j]));
            ok(hIcon != NULL, "%s: no cursor %u\n", Threads[i].Name, Cursors[j]);
            if (!hIcon || !ImageSize(hIcon, &Size))
                continue;
            Expected = i == 0 ? 32 : CursorSize;
            ok(Size.cx == Expected && Size.cy == Expected, "%s: cursor %u is %ldx%ld, expected %d\n",
               Threads[i].Name, Cursors[j], Size.cx, Size.cy, Expected);
        }
        for (j = 0; j < _countof(Icons); j++)
        {
            hIcon = LoadIconW(NULL, MAKEINTRESOURCEW(Icons[j]));
            ok(hIcon != NULL, "%s: no icon %u\n", Threads[i].Name, Icons[j]);
            if (!hIcon || !ImageSize(hIcon, &Size))
                continue;
            Expected = i == 0 ? 32 : IconSize;
            ok(Size.cx == Expected && Size.cy == Expected, "%s: icon %u is %ldx%ld, expected %d\n",
               Threads[i].Name, Icons[j], Size.cx, Size.cy, Expected);
        }
    }

    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    ok(SystemParametersInfoW(SPI_SETCURSORS, 0, NULL, 0), "SPI_SETCURSORS failed: %lu\n", GetLastError());
    hIcon = (HICON)LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    ok(ImageSize(hIcon, &Size), "No size\n");
    ok(Size.cx == CursorSize && Size.cy == CursorSize, "Reloaded arrow is %ldx%ld, expected %d\n", Size.cx, Size.cy, CursorSize);
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    ok(SystemParametersInfoW(SPI_SETCURSORS, 0, NULL, 0), "SPI_SETCURSORS failed: %lu\n", GetLastError());
    ok(ImageSize(hIcon, &Size), "No size\n");
    ok(Size.cx == 32 && Size.cy == 32, "Arrow of an unaware thread is %ldx%ld\n", Size.cx, Size.cy);
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    ok(ImageSize(hIcon, &Size), "No size\n");
    ok(Size.cx == CursorSize && Size.cy == CursorSize, "Arrow reloaded by an unaware thread is %ldx%ld, expected %d\n",
       Size.cx, Size.cy, CursorSize);
    SetThreadDpiAwarenessContext(Previous);
    Pointer.cbSize = sizeof(Pointer);
    if (GetCursorInfo(&Pointer) && Pointer.hCursor && ImageSize((HICON)Pointer.hCursor, &Size))
        trace("The pointer shows %p, %ldx%ld\n", Pointer.hCursor, Size.cx, Size.cy);
}
