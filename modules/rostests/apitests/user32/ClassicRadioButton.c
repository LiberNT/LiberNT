/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests where DrawFrameControl draws the circle of a radio button
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PICTURE 40
#define MARGIN 2
#define EMPTY RGB(255, 0, 255)

static ULONG *s_Bits;

static COLORREF
PixelAt(INT x, INT y)
{
    ULONG Value = s_Bits[y * PICTURE + x];

    return RGB((Value >> 16) & 0xFF, (Value >> 8) & 0xFF, Value & 0xFF);
}

static BOOL
DrawButton(HDC Dc, INT Size, UINT State)
{
    RECT Rect = { 0, 0, PICTURE, PICTURE };
    HBRUSH Brush = CreateSolidBrush(EMPTY);
    BOOL Result;

    FillRect(Dc, &Rect, Brush);
    DeleteObject(Brush);
    SetRect(&Rect, MARGIN, MARGIN, MARGIN + Size, MARGIN + Size);
    Result = DrawFrameControl(Dc, &Rect, DFC_BUTTON, State);
    GdiFlush();
    return Result;
}

static void
TestPlace(HDC Dc, INT Size, INT Left, INT Top, INT Diameter)
{
    static const UINT States[] = { DFCS_BUTTONRADIO, DFCS_BUTTONRADIO | DFCS_CHECKED, DFCS_BUTTONRADIO | DFCS_FLAT,
                                   DFCS_BUTTONRADIO | DFCS_INACTIVE };
    RECT Found;
    UINT i;
    INT x, y;

    for (i = 0; i < ARRAYSIZE(States); i++)
    {
        ok(DrawButton(Dc, Size, States[i]), "DrawFrameControl failed\n");
        SetRect(&Found, PICTURE, PICTURE, -1, -1);
        for (y = 0; y < PICTURE; y++)
        {
            for (x = 0; x < PICTURE; x++)
            {
                if (PixelAt(x, y) == EMPTY)
                    continue;
                Found.left = min(Found.left, x);
                Found.top = min(Found.top, y);
                Found.right = max(Found.right, x + 1);
                Found.bottom = max(Found.bottom, y + 1);
            }
        }
        OffsetRect(&Found, -MARGIN, -MARGIN);
        ok(Found.left == Left && Found.top == Top && Found.right == Left + Diameter && Found.bottom == Top + Diameter,
           "state 0x%x size %d: the circle is at %s instead of (%d,%d)-(%d,%d)\n", States[i], Size,
           wine_dbgstr_rect(&Found), Left, Top, Left + Diameter, Top + Diameter);
    }
}

static void
TestPicture(HDC Dc, UINT State, const CHAR *const *Rows)
{
    static const CHAR Letters[] = "SHDLWKFB";
    static const INT Colors[] = { COLOR_BTNSHADOW, COLOR_BTNHIGHLIGHT, COLOR_3DDKSHADOW, COLOR_3DLIGHT,
                                  COLOR_WINDOW, COLOR_WINDOWTEXT, COLOR_BTNFACE, COLOR_WINDOWFRAME };
    COLORREF Expected;
    INT x, y, Wrong = 0;

    ok(DrawButton(Dc, 13, State), "DrawFrameControl failed\n");
    for (y = 0; y < 13; y++)
    {
        for (x = 0; x < 13; x++)
        {
            Expected = Rows[y][x] == '.' ? EMPTY : GetSysColor(Colors[strchr(Letters, Rows[y][x]) - Letters]);
            if (PixelAt(x + MARGIN, y + MARGIN) != Expected)
                Wrong++;
        }
    }
    ok(Wrong == 0, "state 0x%x: %d pixels differ\n", State, Wrong);
}

START_TEST(ClassicRadioButton)
{
    static const struct
    {
        INT Size, Left, Top, Diameter;
    } Places[] =
    {
        { 10, 0, 0, 10 }, { 11, 1, 0, 10 }, { 12, 0, 0, 12 }, { 13, 1, 0, 12 }, { 14, 1, 1, 12 }, { 15, 1, 0, 14 },
        { 16, 1, 1, 14 }, { 20, 1, 1, 18 }, { 25, 2, 1, 22 }, { 26, 1, 1, 24 }, { 32, 2, 2, 28 },
    };
    static const CHAR *const Checked[] =
    {
        ".....SSSS....", "...SSDDDDSS..", "..SDDWWWWDDH.", "..SDWWWWWWLH.", ".SDWWWKKWWWLH", ".SDWWKKKKWWLH",
        ".SDWWKKKKWWLH", ".SDWWWKKWWWLH", "..SDWWWWWWLH.", "..SLLWWWWLLH.", "...HHLLLLHH..", ".....HHHH....",
        "............."
    };
    static const CHAR *const Inactive[] =
    {
        ".....SSSS....", "...SSDDDDSS..", "..SDDFFFFDDH.", "..SDFFFFFFLH.", ".SDFFFSSFFFLH", ".SDFFSSSSFFLH",
        ".SDFFSSSSFFLH", ".SDFFFSSFFFLH", "..SDFFFFFFLH.", "..SLLFFFFLLH.", "...HHLLLLHH..", ".....HHHH....",
        "............."
    };
    static const CHAR *const Mono[] =
    {
        ".....BBBB....", "...BBBBBBBB..", "..BBBWWWWBBB.", "..BBWWWWWWBB.", ".BBWWWKKWWWBB", ".BBWWKKKKWWBB",
        ".BBWWKKKKWWBB", ".BBWWWKKWWWBB", "..BBWWWWWWBB.", "..BBBWWWWBBB.", "...BBBBBBBB..", ".....BBBB....",
        "............."
    };
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), PICTURE, -PICTURE, 1, 32 } };
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&s_Bits, NULL, 0);
    HGDIOBJ Old;
    UINT i;

    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (!Bitmap)
    {
        DeleteDC(Dc);
        return;
    }
    Old = SelectObject(Dc, Bitmap);
    for (i = 0; i < ARRAYSIZE(Places); i++)
        TestPlace(Dc, Places[i].Size, Places[i].Left, Places[i].Top, Places[i].Diameter);
    TestPicture(Dc, DFCS_BUTTONRADIO | DFCS_CHECKED, Checked);
    TestPicture(Dc, DFCS_BUTTONRADIO | DFCS_CHECKED | DFCS_INACTIVE, Inactive);
    TestPicture(Dc, DFCS_BUTTONRADIO | DFCS_CHECKED | DFCS_MONO, Mono);
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}
