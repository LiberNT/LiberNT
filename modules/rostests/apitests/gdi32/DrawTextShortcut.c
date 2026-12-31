/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The line that DrawText puts under a shortcut letter is under that letter in either reading direction
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define CX 200
#define CY 60

static HDC MemoryDc;
static DWORD *Bits;

static INT
Width(PCWSTR Text)
{
    SIZE Size = { 0 };

    GetTextExtentPoint32W(MemoryDc, Text, lstrlenW(Text), &Size);
    return Size.cx;
}

static void
Draw(PCWSTR Text, UINT Flags, DWORD *Pixels)
{
    RECT Rect = { 0, 0, CX, CY };

    FillRect(MemoryDc, &Rect, GetStockObject(WHITE_BRUSH));
    DrawTextW(MemoryDc, Text, -1, &Rect, Flags);
    GdiFlush();
    memcpy(Pixels, Bits, CX * CY * sizeof(DWORD));
}

START_TEST(DrawTextShortcut)
{
    /* The text, what stands left of the shortcut letter, and that letter */
    static const struct
    {
        PCWSTR Text, Left, Letter;
        UINT Flags;
    } Cases[] =
    {
        { L"&abc", L"", L"a", DT_SINGLELINE },
        { L"a&bc", L"a", L"b", DT_SINGLELINE },
        { L"&abc", L"", L"a", DT_SINGLELINE | DT_RTLREADING },
        { L"&abc,", L",", L"a", DT_SINGLELINE | DT_RTLREADING },
        { L"&\x5D0\x5D1\x5D2", L"\x5D1\x5D2", L"\x5D0", DT_SINGLELINE },
        { L"\x5D0&\x5D1\x5D2", L"\x5D2", L"\x5D1", DT_SINGLELINE },
        { L"&\x5D0\x5D1\x5D2,", L"\x5D1\x5D2,", L"\x5D0", DT_SINGLELINE | DT_RTLREADING },
        { L"\x5D0\x5D1&\x5D2,", L",", L"\x5D2", DT_SINGLELINE | DT_RTLREADING },
        { L"\x5D0\x5D1 &cd", L"", L"c", DT_SINGLELINE | DT_RTLREADING },
        { L"\x5D0\x5D1\n&\x5D2\x5D0", L"\x5D0", L"\x5D2", DT_RTLREADING },
    };
    static DWORD With[CX * CY], Without[CX * CY];
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), CX, -CY, 1, 32, BI_RGB } };
    HBITMAP Bitmap, OldBitmap;
    HFONT OldFont;
    INT i, p, First, Last, Left, Right;

    MemoryDc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(MemoryDc && Bitmap, "Nothing to draw on: %lu\n", GetLastError());
    if (!MemoryDc || !Bitmap)
        return;
    OldBitmap = SelectObject(MemoryDc, Bitmap);
    OldFont = SelectObject(MemoryDc, GetStockObject(DEFAULT_GUI_FONT));
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Draw(Cases[i].Text, Cases[i].Flags, With);
        Draw(Cases[i].Text, Cases[i].Flags | DT_HIDEPREFIX, Without);
        First = CX;
        Last = -1;
        for (p = 0; p < CX * CY; p++)
        {
            if (With[p] != Without[p])
            {
                First = min(First, p % CX);
                Last = max(Last, p % CX);
            }
        }
        Left = Width(Cases[i].Left);
        Right = Left + Width(Cases[i].Letter);
        ok(Last >= First, "%d: no line\n", i);
        ok(abs(First - Left) <= 1 && abs(Last + 1 - Right) <= 2, "%d: the line is from %d to %d, the letter from %d to %d\n", i,
           First, Last + 1, Left, Right);
    }
    SelectObject(MemoryDc, OldFont);
    SelectObject(MemoryDc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(MemoryDc);
}
