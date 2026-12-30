/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a display escape answers the same on every kind of display DC
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "precomp.h"

#define TEST_OPENGL_GETINFO 0x1101

static const int Queried[] = { QUERYESCSUPPORT, TEST_OPENGL_GETINFO, GETTECHNOLOGY };

static void
CheckEscapes(HDC Dc, const int *Wanted, const char *Name)
{
    ULONG i;
    int Result;

    for (i = 0; i < _countof(Queried); i++)
    {
        Result = ExtEscape(Dc, QUERYESCSUPPORT, sizeof(Queried[i]), (LPCSTR)&Queried[i], 0, NULL);
        ok(Result == Wanted[i], "%s: support of escape %d is %d, %d on the screen\n", Name, Queried[i], Result, Wanted[i]);
    }
}

START_TEST(ExtEscape)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 64, 64, 1, 32, BI_RGB } };
    int Wanted[_countof(Queried)];
    HGDIOBJ Old;
    HBITMAP Bitmap;
    HDC Screen, Memory, Dc;
    HWND Window;
    void *Bits;
    ULONG i;

    Screen = GetDC(NULL);
    ok(Screen != NULL, "No screen DC\n");
    for (i = 0; i < _countof(Queried); i++)
    {
        Wanted[i] = ExtEscape(Screen, QUERYESCSUPPORT, sizeof(Queried[i]), (LPCSTR)&Queried[i], 0, NULL);
        trace("Escape %d on the screen: %d, %d displays\n", Queried[i], Wanted[i], GetSystemMetrics(SM_CMONITORS));
    }

    Memory = CreateCompatibleDC(Screen);
    ok(Memory != NULL, "No memory DC\n");
    CheckEscapes(Memory, Wanted, "memory DC with its first bitmap");

    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    ok(Bitmap != NULL, "No DIB section\n");
    Old = SelectObject(Memory, Bitmap);
    CheckEscapes(Memory, Wanted, "memory DC with a DIB section");
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);

    Bitmap = CreateCompatibleBitmap(Screen, 64, 64);
    ok(Bitmap != NULL, "No compatible bitmap\n");
    Old = SelectObject(Memory, Bitmap);
    CheckEscapes(Memory, Wanted, "memory DC with a compatible bitmap");
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);

    Window = CreateWindowExW(0, L"STATIC", L"ExtEscape", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 10, 10, 200, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "No window\n");
    Dc = GetDC(Window);
    ok(Dc != NULL, "No window DC\n");
    CheckEscapes(Dc, Wanted, "window DC");
    ReleaseDC(Window, Dc);
    DestroyWindow(Window);
    ReleaseDC(NULL, Screen);
}
