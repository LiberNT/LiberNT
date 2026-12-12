/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test for ExtTextOutW clipping
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define TEST_SIZE 96

static
ULONG
CountInk(
    _In_ const DWORD *Bits,
    _In_ const RECT *Inside,
    _In_ BOOL InsideRect)
{
    ULONG Count = 0;
    LONG X, Y;

    for (Y = 0; Y < TEST_SIZE; Y++)
    {
        for (X = 0; X < TEST_SIZE; X++)
        {
            BOOL In = (X >= Inside->left) && (X < Inside->right) && (Y >= Inside->top) && (Y < Inside->bottom);

            if ((In == InsideRect) && ((Bits[Y * TEST_SIZE + X] & 0x00FFFFFF) != 0x00FFFFFF))
                Count++;
        }
    }
    return Count;
}

static
VOID
DrawSample(
    _In_ HDC Dc,
    _Inout_ DWORD *Bits,
    _In_ UINT Options,
    _In_ const RECT *Clip)
{
    RECT Rect = *Clip;

    memset(Bits, 0xFF, TEST_SIZE * TEST_SIZE * sizeof(DWORD));
    GdiFlush();
    ok(ExtTextOutW(Dc, 2, 2, Options, &Rect, L"WMW", 3, NULL), "ExtTextOutW failed, error %lu\n", GetLastError());
    GdiFlush();
}

START_TEST(ExtTextOut)
{
    static const RECT Clip = { 20, 24, 70, 80 };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), TEST_SIZE, -TEST_SIZE, 1, 32, BI_RGB } };
    RECT Above = { 0, 0, TEST_SIZE, Clip.top };
    RECT Left = { 0, 0, Clip.left, TEST_SIZE };
    DWORD *Bits = NULL;
    HBITMAP Bitmap, OldBitmap;
    HFONT Font, OldFont;
    HDC Dc;

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (Dc == NULL || Bitmap == NULL || Bits == NULL)
        return;
    Font = CreateFontW(-48, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, L"Courier New");
    ok(Font != NULL, "CreateFontW failed\n");
    OldBitmap = SelectObject(Dc, Bitmap);
    OldFont = SelectObject(Dc, Font);
    SetBkMode(Dc, TRANSPARENT);
    SetTextColor(Dc, RGB(0, 0, 0));

    DrawSample(Dc, Bits, 0, &Clip);
    ok(CountInk(Bits, &Above, TRUE) != 0, "unclipped text does not reach above the clip rectangle\n");
    ok(CountInk(Bits, &Left, TRUE) != 0, "unclipped text does not reach left of the clip rectangle\n");

    DrawSample(Dc, Bits, ETO_CLIPPED, &Clip);
    ok_long(CountInk(Bits, &Clip, FALSE), 0);
    ok(CountInk(Bits, &Clip, TRUE) != 0, "clipped text drew nothing inside the clip rectangle\n");

    SelectObject(Dc, OldFont);
    SelectObject(Dc, OldBitmap);
    DeleteObject(Font);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

START_TEST(TextCoverage)
{
    static const WCHAR Sample[] = L"File   Edit   View    Tools    Help    Documents    Desktop    Recycle Bin    "
                                  L"Windows Explorer   ABCDfgilrSetWM 0123456789";
    static const struct
    {
        INT Height, Width, Ascent, Weight;
        UINT Covered, Solid, BlackBox, Quality;
    } Cases[] = {
        { 11, 591, 12, FW_NORMAL, 6164, 363, 6, CLEARTYPE_QUALITY },
        { 12, 625, 13, FW_NORMAL, 7020, 802, 7, CLEARTYPE_QUALITY },
        { 13, 713, 14, FW_NORMAL, 7910, 1538, 7, CLEARTYPE_QUALITY },
        { 14, 749, 15, FW_NORMAL, 8973, 1752, 8, CLEARTYPE_QUALITY },
        { 12, 659, 13, FW_BOLD, 9559, 3393, 8, CLEARTYPE_QUALITY },
        { 12, 625, 13, FW_NORMAL, 6591, 915, 7, ANTIALIASED_QUALITY },
        { 12, 625, 13, FW_NORMAL, 4161, 4161, 6, NONANTIALIASED_QUALITY }
    };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 784, -22, 1, 32, BI_RGB } };
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP DIB;
    HGDIOBJ Previous;
    RECT Rect = { 0, 0, 784, 22 };
    BYTE *Pixels;
    UINT i, j;
    WCHAR Face[LF_FACESIZE];

    ok(!!Dc, "Could not create memory DC\n");
    if (!Dc)
        return;
    DIB = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    ok(!!DIB, "Could not create text surface\n");
    if (!DIB)
    {
        DeleteDC(Dc);
        return;
    }
    Previous = SelectObject(Dc, DIB);
    SetBkColor(Dc, RGB(255, 255, 255));
    SetTextColor(Dc, RGB(0, 0, 0));
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        INT Height = Cases[i].Height;
        HFONT Font = CreateFontW(-Height, 0, 0, 0, Cases[i].Weight, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, Cases[i].Quality,
                                 DEFAULT_PITCH | FF_DONTCARE, L"Selawik");
        HGDIOBJ Old;
        TEXTMETRICW Metrics = { 0 };
        SIZE Size = { 0 }, Warm = { 0 };
        ABC Spacing = { 0 };
        GLYPHMETRICS Glyph = { 0 };
        MAT2 Identity = { {0, 1}, {0, 0}, {0, 0}, {0, 1} };
        UINT Covered = 0, Solid = 0, Colored = 0;

        ok(!!Font, "Could not create font at %d pixels\n", Height);
        if (!Font)
            continue;
        Old = SelectObject(Dc, Font);
        if (!GetTextFaceW(Dc, ARRAYSIZE(Face), Face) || lstrcmpiW(Face, L"Selawik") != 0)
        {
            skip("Selawik not installed\n");
            SelectObject(Dc, Old);
            DeleteObject(Font);
            break;
        }
        ok(GetTextExtentPoint32W(Dc, Sample, ARRAYSIZE(Sample) - 1, &Size), "No text extent\n");
        ok(GetTextMetricsW(Dc, &Metrics), "No metrics\n");
        ok_eq_int(Size.cx, Cases[i].Width);
        ok_eq_int(Metrics.tmAscent, Cases[i].Ascent);
        ok(ExtTextOutW(Dc, 5, 1, ETO_OPAQUE | ETO_CLIPPED, &Rect, Sample, ARRAYSIZE(Sample) - 1, NULL),
           "Text output failed\n");
        GdiFlush();
        ok(GetTextExtentPoint32W(Dc, Sample, ARRAYSIZE(Sample) - 1, &Warm), "No text extent after drawing\n");
        ok_eq_int(Warm.cx, Size.cx);
        ok(GetCharABCWidthsW(Dc, 'H', 'H', &Spacing), "No ABC widths\n");
        ok_eq_int(Spacing.abcA, 1);
        ok_eq_int(Spacing.abcB, Cases[i].BlackBox);
        ok_eq_int(Spacing.abcC, Cases[i].Weight == FW_BOLD ? 0 :
                                  Cases[i].Quality == NONANTIALIASED_QUALITY ? 2 : 1);
        ok(GetGlyphOutlineW(Dc, 'H', GGO_METRICS, &Glyph, 0, NULL, &Identity) != GDI_ERROR,
           "Cannot read glyph metrics\n");
        ok_eq_int(Glyph.gmptGlyphOrigin.x, 1);
        ok_eq_int(Glyph.gmBlackBoxX, Cases[i].BlackBox);
        ok_eq_int(Glyph.gmptGlyphOrigin.y,
                  Cases[i].Quality == NONANTIALIASED_QUALITY ? 8 : min(Height - 3, 10));
        ok_eq_int(Glyph.gmBlackBoxY, Glyph.gmptGlyphOrigin.y);
        if (Height == 12 && Cases[i].Weight == FW_NORMAL)
        {
            GLYPHMETRICS J = { 0 };
            ok(GetGlyphOutlineW(Dc, 'j', GGO_METRICS, &J, 0, NULL, &Identity) != GDI_ERROR,
               "Cannot read descender\n");
            ok_eq_int(J.gmptGlyphOrigin.x, -1);
            ok_eq_int(J.gmBlackBoxX, Cases[i].Quality == NONANTIALIASED_QUALITY ? 3 : 4);
            ok_eq_int(J.gmptGlyphOrigin.y, 9);
            ok_eq_int(J.gmBlackBoxY, 12);
            ok(GetGlyphOutlineW(Dc, 'H', GGO_BITMAP, &J, 0, NULL, &Identity) != GDI_ERROR,
               "Cannot read bitmap metrics\n");
            ok_eq_int(J.gmBlackBoxX, 6);
            ok_eq_int(J.gmBlackBoxY, 8);
        }
        ok_eq_int(Glyph.gmCellIncX, Spacing.abcA + Spacing.abcB + Spacing.abcC);
        ok(GetCharABCWidthsW(Dc, ' ', ' ', &Spacing), "No ABC widths for space\n");
        ok_eq_int(Spacing.abcA, 0);
        ok_eq_int(Spacing.abcB, 1);
        for (j = 0; j < 784 * 22; ++j)
        {
            const BYTE *p = Pixels + j * 4;
            Covered += (p[0] != 255) + (p[1] != 255) + (p[2] != 255);
            Solid += (p[0] == 0) + (p[1] == 0) + (p[2] == 0);
            Colored += (p[0] != p[1]) || (p[1] != p[2]);
        }
        ok(Covered != 0, "Blank text at %d px\n", Height);
        if (Cases[i].Quality != CLEARTYPE_QUALITY)
            ok_eq_int(Colored, 0);
        if (!Colored && Cases[i].Quality == CLEARTYPE_QUALITY)
            skip("ClearType is unavailable\n");
        else
        {
            ok(abs((int)Covered - (int)Cases[i].Covered) <= 100,
               "%d px covers %u subpixels, expected %u\n", Height, Covered, Cases[i].Covered);
            ok(abs((int)Solid - (int)Cases[i].Solid) <= 80,
               "%d px has %u solid subpixels, expected %u\n", Height, Solid, Cases[i].Solid);
        }
        if (Height == 12 && Cases[i].Weight == FW_NORMAL &&
            (Colored || Cases[i].Quality == NONANTIALIASED_QUALITY))
        {
            static const INT Distances[] = { 24, 24, 24 };
            UINT Ink = 0, SolidInk = 0;
            ok(ExtTextOutW(Dc, 5, 1, ETO_OPAQUE | ETO_CLIPPED | ETO_IGNORELANGUAGE, &Rect,
                           Colored ? L"MUY" : L"#%/", 3, Distances), "Cannot draw strokes\n");
            GdiFlush();
            for (j = 0; j < 784 * 22; ++j)
            {
                const BYTE *p = Pixels + j * 4;
                Ink += (p[0] != 255) + (p[1] != 255) + (p[2] != 255);
                SolidInk += (p[0] == 0) + (p[1] == 0) + (p[2] == 0);
            }
            ok_eq_int(Ink, Colored ? 337 : 192);
            ok_eq_int(SolidInk, Colored ? 38 : 192);
        }
        if (Cases[i].Quality == ANTIALIASED_QUALITY)
        {
            UINT Frequency[256] = { 0 };
            UINT Shades = 0, Ink = 0, Peak = 0;
            ExtTextOutW(Dc, 5, 1, ETO_OPAQUE | ETO_CLIPPED, &Rect, L"Q", 1, NULL);
            GdiFlush();
            ok(ExtTextOutW(Dc, 5, 1, ETO_OPAQUE | ETO_CLIPPED, &Rect, L"Q", 1, NULL),
               "Grayscale retry failed\n");
            GdiFlush();
            for (j = 0; j < 784 * 22; ++j)
            {
                BYTE Level = Pixels[j * 4];
                Ink += Level != 255;
                Shades += !Frequency[Level];
                ++Frequency[Level];
                if (Level != 255)
                    Peak = max(Peak, Frequency[Level]);
            }
            ok_eq_int(Ink, 46);
            ok_eq_int(Shades, 13);
            ok_eq_int(Peak, 7);
            ok_eq_int(Pixels[(784 * 6 + 7) * 4], Pixels[(784 * 7 + 6) * 4]);
            ok_eq_int(Pixels[(784 * 7 + 12) * 4], Pixels[(784 * 13 + 8) * 4]);
        }
        SelectObject(Dc, Old);
        DeleteObject(Font);
    }
    SelectObject(Dc, Previous);
    DeleteObject(DIB);
    DeleteDC(Dc);
}

START_TEST(TextPosition)
{
    static const WCHAR * const Samples[] = { L"Help", L"File ", L"f", L"j", L"A B C  ", L"TextMetrics", L"M" };
    static const INT Distances[] = { 10, 3, 12, -4, 8, -2 };
    static const INT Offsets[] = { 10, 0, 10, 0, 10, 0 };
    static const XFORM Transform[] = { { 0, 1, -1, 0, 100, 0 }, { 1, 1, 0, 1, 0, 0 } };
    static const struct { UINT Align; INT X; } Alignments[] = {
        { TA_LEFT, 30 }, { TA_CENTER, 0 }, { TA_RIGHT, -30 }
    };
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP DIB = CreateBitmap(400, 60, 1, 32, NULL);
    HFONT Font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Selawik");
    RECT Rect = { 0, 0, 50, 40 };
    HGDIOBJ Previous, Old;
    POINT Position = { 0 };
    SIZE Size = { 0 };
    UINT i;

    ok(Dc && DIB && Font, "Failed to make text surface\n");
    if (Dc && DIB && Font)
    {
        Previous = SelectObject(Dc, DIB);
        Old = SelectObject(Dc, Font);
        SetTextAlign(Dc, TA_UPDATECP | TA_TOP | TA_LEFT);
        for (i = 0; i < ARRAYSIZE(Samples); ++i)
        {
            INT Length = lstrlenW(Samples[i]);
            ok(GetTextExtentPoint32W(Dc, Samples[i], Length, &Size), "Text extent failed\n");
            MoveToEx(Dc, 7, 5, NULL);
            ok(ExtTextOutW(Dc, 0, 0, ETO_CLIPPED, &Rect, Samples[i], Length, NULL), "Clipped drawing failed\n");
            ok(GetCurrentPositionEx(Dc, &Position), "No pen position\n");
            ok_eq_int(Position.x, 7 + Size.cx);
            ok_eq_int(Position.y, 5);
            ok(TextOutW(Dc, 0, 0, Samples[i], Length), "Second run failed\n");
            ok(GetCurrentPositionEx(Dc, &Position), "No pen position\n");
            ok_eq_int(Position.x, 7 + 2 * Size.cx);
            ok_eq_int(Position.y, 5);
        }
        for (i = 0; i < ARRAYSIZE(Alignments); ++i)
        {
            SetTextAlign(Dc, TA_UPDATECP | TA_TOP | Alignments[i].Align);
            MoveToEx(Dc, 25, 25, NULL);
            ok(ExtTextOutW(Dc, 0, 0, ETO_CLIPPED | ETO_PDY, &Rect, L"abc", 3, Distances), "Explicit offsets failed\n");
            ok(GetCurrentPositionEx(Dc, &Position), "No pen position\n");
            ok_eq_int(Position.x, 25 + Alignments[i].X);
            ok_eq_int(Position.y, 28);
        }

        SetTextAlign(Dc, TA_UPDATECP | TA_LEFT);
        for (i = 0; i <= 2; ++i)
        {
            SetTextCharacterExtra(Dc, i);
            GetTextExtentPoint32W(Dc, L"abc", 3, &Size);
            MoveToEx(Dc, 7, 5, NULL);
            ok(TextOutW(Dc, 0, 0, L"abc", 3), "Extra spacing failed\n");
            GetCurrentPositionEx(Dc, &Position);
            ok_eq_int(Position.x, 7 + Size.cx);
            ok_eq_int(Position.y, 5);
        }
        SetMapMode(Dc, MM_ANISOTROPIC);
        SetWindowExtEx(Dc, 2, 2, NULL);
        for (i = 1; i <= 3; ++i)
        {
            static const INT Advance[] = { 9, 9, 9, 9 };
            INT Extra;
            SetViewportExtEx(Dc, i, i, NULL);
            for (Extra = -1; Extra <= 1; ++Extra)
            {
                SetTextCharacterExtra(Dc, Extra);
                GetTextExtentPoint32W(Dc, L"AAAA", 4, &Size);
                MoveToEx(Dc, 0, 0, NULL);
                ok(TextOutW(Dc, 0, 0, L"AAAA", 4), "Scaled advance failed\n");
                GetCurrentPositionEx(Dc, &Position);
                ok_eq_int(Position.x, Size.cx);
                MoveToEx(Dc, 0, 0, NULL);
                ok(ExtTextOutW(Dc, 0, 0, 0, NULL, L"AAAA", 4, Advance), "Scaled explicit advance failed\n");
                GetCurrentPositionEx(Dc, &Position);
                ok_eq_int(Position.x, 36 + 4 * Extra);
            }
        }
        SetMapMode(Dc, MM_TEXT);
        SetTextCharacterExtra(Dc, 0);
        ok(SetGraphicsMode(Dc, GM_ADVANCED), "Cannot select advanced mode\n");
        for (i = 0; i < ARRAYSIZE(Transform); ++i)
        {
            UINT j;
            ok(SetWorldTransform(Dc, &Transform[i]), "No world transform\n");
            for (j = 0; j < ARRAYSIZE(Alignments); ++j)
            {
                SetTextAlign(Dc, TA_UPDATECP | Alignments[j].Align);
                MoveToEx(Dc, 7, 5, NULL);
                ok(ExtTextOutW(Dc, 0, 0, ETO_PDY, NULL, L"abc", 3, Offsets), "Rotated offsets failed\n");
                GetCurrentPositionEx(Dc, &Position);
                ok_eq_int(Position.x, 7 + Alignments[j].X);
                ok_eq_int(Position.y, 5);
                MoveToEx(Dc, 7, 5, NULL);
                ok(ExtTextOutW(Dc, 0, 0, ETO_PDY, NULL, L"abc", 3, Distances), "Rotated pairs failed\n");
                GetCurrentPositionEx(Dc, &Position);
                ok_eq_int(Position.x, 7 + Alignments[j].X);
                ok_eq_int(Position.y, 5 + Alignments[j].X / 10);
            }
        }
        SelectObject(Dc, Old);
        SelectObject(Dc, Previous);
    }
    if (Font)
        DeleteObject(Font);
    if (DIB)
        DeleteObject(DIB);
    if (Dc)
        DeleteDC(Dc);
}

START_TEST(TextClip)
{
    static const WCHAR Sample[] = L"Wj Windows Explorer";
    static const RECT Clips[] = { { 10, 4, 37, 20 }, { 0, 0, 3, 5 }, { 0, 0, 10, 32 } };
    static const XFORM Transforms[] = { {1, 0, 0, 1, 0, 0}, {0, 1, -1, 0, 32, 0}, {1, 0, -1, 1, 60, 0} };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 180, -32, 1, 32, BI_RGB } };
    HDC Dc = CreateCompatibleDC(NULL);
    DWORD *Pixels;
    HBITMAP DIB = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    HFONT Font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, TRUE, TRUE, DEFAULT_CHARSET,
                             0, 0, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Selawik");
    DWORD Reference[180 * 32];
    HGDIOBJ Previous, Old;
    UINT i, j;
    INT Mode;

    ok(Dc && DIB && Font, "Failed to make text surface\n");
    if (Dc && DIB && Font)
    {
        Previous = SelectObject(Dc, DIB);
        Old = SelectObject(Dc, Font);
        SetGraphicsMode(Dc, GM_ADVANCED);
        SetTextAlign(Dc, TA_UPDATECP | TA_TOP | TA_LEFT);
        SetBkColor(Dc, RGB(228, 166, 17));
        SetTextColor(Dc, RGB(30, 52, 80));
        for (Mode = TRANSPARENT; Mode <= OPAQUE; ++Mode)
        {
            SetBkMode(Dc, Mode);
            for (i = 0; i < ARRAYSIZE(Transforms); ++i)
            {
                SetWorldTransform(Dc, &Transforms[i]);
                memset(Pixels, 255, sizeof(Reference));
                MoveToEx(Dc, 5, 3, NULL);
                ok(TextOutW(Dc, 0, 0, Sample, ARRAYSIZE(Sample) - 1), "Reference drawing failed\n");
                GdiFlush();
                memcpy(Reference, Pixels, sizeof(Reference));

                for (j = 0; j < ARRAYSIZE(Clips); ++j)
                {
                    UINT n, Inside = 0, Outside = 0;
                    UINT Painted = 0;
                    memset(Pixels, 255, sizeof(Reference));
                    MoveToEx(Dc, 5, 3, NULL);
                    ok(ExtTextOutW(Dc, 0, 0, ETO_CLIPPED, &Clips[j], Sample, ARRAYSIZE(Sample) - 1, NULL),
                       "Clipped drawing failed\n");
                    GdiFlush();
                    for (n = 0; n < ARRAYSIZE(Reference); ++n)
                    {
                        POINT p = { n % 180, n / 180 };
                        if (i == 1)
                        {
                            LONG x = p.x;
                            p.x = p.y;
                            p.y = 31 - x;
                        }
                        else if (i == 2)
                            p.x += p.y - 60;
                        if (PtInRect(&Clips[j], p))
                        {
                            Painted += (Reference[n] & 0xFFFFFF) != 0xFFFFFF;
                            Inside += ((Reference[n] ^ Pixels[n]) & 0xFFFFFF) != 0;
                        }
                        else
                            Outside += (Pixels[n] & 0xFFFFFF) != 0xFFFFFF;
                    }
                    if (j == 0)
                        ok(Painted, "No ink in the reference region\n");
                    ok(!Outside, "Mode %d, transform %u, clip %u changed %u pixels outside\n", Mode, i, j, Outside);
                    ok(!Inside, "Mode %d, transform %u, clip %u differs at %u pixels inside\n", Mode, i, j, Inside);
                }
            }
        }
        {
            RECT Clip = { 0, 0, 40, 40 };
            UINT n, Errors = 0;
            memset(Pixels, 255, sizeof(Reference));
            ok(ExtTextOutW(Dc, 0, 0, ETO_OPAQUE, &Clip, NULL, 0, NULL), "Opaque rectangle failed\n");
            GdiFlush();
            for (n = 0; n < ARRAYSIZE(Reference); ++n)
            {
                INT x = (n % 180) + (n / 180) - 60;
                BOOL Changed = (Pixels[n] & 0xFFFFFF) != 0xFFFFFF;
                Errors += Changed != (x >= 0 && x < 40);
            }
            ok_eq_int(Errors, 0);
        }
        {
            static const RECT Tall[] = { {0, -8192, 40, 8192}, {24000, -8192, 24100, 8192} };
            HRGN Visible = CreateRectRgn(14, 2, 100, 31);
            HRGN Hole = CreateRectRgn(51, 10, 78, 20);
            ok(CombineRgn(Visible, Visible, Hole, RGN_DIFF) == COMPLEXREGION, "Cannot create clip\n");
            ok(SelectClipRgn(Dc, Visible) == COMPLEXREGION, "Cannot select clip\n");
            for (i = 0; i < ARRAYSIZE(Tall); ++i)
            {
                UINT n, Errors = 0;
                memset(Pixels, 255, sizeof(Reference));
                MoveToEx(Dc, 6, 3, NULL);
                ok(ExtTextOutW(Dc, 0, 0, ETO_OPAQUE | ETO_CLIPPED, &Tall[i], NULL, 0, NULL),
                   "Tall text area failed\n");
                GdiFlush();
                for (n = 0; n < ARRAYSIZE(Reference); ++n)
                {
                    INT x = n % 180, y = n / 180;
                    BOOL Changed = (Pixels[n] & 0xFFFFFF) != 0xFFFFFF;
                    Errors += Changed != (i == 0 && x + y >= 60 && x + y < 100 && PtInRegion(Visible, x, y));
                }
                ok_eq_int(Errors, 0);
            }
            SelectClipRgn(Dc, NULL);
            DeleteObject(Hole);
            DeleteObject(Visible);
        }
        SelectObject(Dc, Old);
        SelectObject(Dc, Previous);
    }
    if (Font)
        DeleteObject(Font);
    if (DIB)
        DeleteObject(DIB);
    if (Dc)
        DeleteDC(Dc);
}

START_TEST(GlyphConsistency)
{
    static const UINT Formats[] = { GGO_METRICS, GGO_NATIVE, GGO_BEZIER, GGO_GRAY8_BITMAP, GGO_BITMAP };
    static const MAT2 Identity = { {0, 1}, {0, 0}, {0, 0}, {0, 1} };
    static const WCHAR Mixed[] = { 0x4e00, 0x0378, L'A' };
    static const INT Distances[] = { 28, 28, 28 };
    HDC Dc = CreateCompatibleDC(NULL);
    HFONT Font = CreateFontW(-19, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             0, 0, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Tahoma");
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 96, -32, 1, 32, BI_RGB } };
    DWORD *Pixels;
    HBITMAP DIB = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    HGDIOBJ Previous, Old;
    WORD Glyph;
    UINT i;

    ok(Dc && DIB && Font, "Failed to make text surface\n");
    if (Dc && DIB && Font)
    {
        Previous = SelectObject(Dc, DIB);
        Old = SelectObject(Dc, Font);
        ok(GetGlyphIndicesW(Dc, L"H", 1, &Glyph, GGI_MARK_NONEXISTING_GLYPHS) == 1 && Glyph != 0xffff,
           "Cannot map character\n");
        for (i = 0; i < ARRAYSIZE(Formats); ++i)
        {
            GLYPHMETRICS Ref = {0}, Actual = {0};
            BYTE Buffer[4096] = {0}, Data[4096] = {0};
            DWORD Expected = GetGlyphOutlineW(Dc, Glyph, Formats[i] | GGO_GLYPH_INDEX, &Ref, sizeof(Buffer),
                                              Buffer, &Identity);
            DWORD Size = GetGlyphOutlineW(Dc, L'H', Formats[i], &Actual, sizeof(Data), Data, &Identity);
            ok(Expected != GDI_ERROR && Expected <= sizeof(Buffer), "Failed to get outline %u\n", Formats[i]);
            ok_eq_int(Size, Expected);
            ok(!memcmp(&Actual, &Ref, sizeof(Ref)), "Glyph metrics changed for format %u\n", Formats[i]);
            if (Expected <= sizeof(Buffer) && Formats[i] != GGO_METRICS)
                ok(!memcmp(Buffer, Data, Expected), "Different outline for format %u\n", Formats[i]);
        }

        SetBkMode(Dc, TRANSPARENT);
        memset(Pixels, 255, 96 * 32 * sizeof(DWORD));
        ok(ExtTextOutW(Dc, 0, 0, ETO_IGNORELANGUAGE, NULL, Mixed, ARRAYSIZE(Mixed), Distances),
           "Cannot draw mixed run\n");
        GdiFlush();
        {
            DWORD Reference[96 * 32];
            UINT Ink = 0, Errors = 0;
            memcpy(Reference, Pixels, sizeof(Reference));
            memset(Pixels, 255, sizeof(Reference));
            ok(ExtTextOutW(Dc, 56, 0, ETO_IGNORELANGUAGE, NULL, L"A", 1, Distances), "Cannot draw single glyph\n");
            GdiFlush();
            for (i = 0; i < ARRAYSIZE(Reference); ++i)
            {
                if (i % 96 < 56)
                    continue;
                Ink += (Pixels[i] & 0xFFFFFF) != 0xFFFFFF;
                Errors += ((Reference[i] ^ Pixels[i]) & 0xFFFFFF) != 0;
            }
            ok(Ink > 0, "Empty reference\n");
            ok_eq_int(Errors, 0);
        }
        SelectObject(Dc, Old);
        SelectObject(Dc, Previous);
    }
    if (Font)
        DeleteObject(Font);
    if (DIB)
        DeleteObject(DIB);
    if (Dc)
        DeleteDC(Dc);
}
