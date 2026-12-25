/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check how the system font smoothing type affects GDI text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define WIDTH 224
#define HEIGHT 48

typedef enum
{
    NoText,
    MonochromeText,
    GrayscaleText,
    SubpixelText,
} TEXT_MODE;

static TEXT_MODE
MeasureText(void)
{
    static const WCHAR Text[] = L"Smoothing Wave 123";
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    DWORD *Bits = NULL;
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap;
    HFONT Font;
    TEXT_MODE Mode = NoText;

    ok(Dc != NULL, "Could not create a memory DC\n");
    if (!Dc)
        return NoText;

    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    Font = CreateFontW(-22, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    ok(Bitmap && Bits && Font, "Could not create a DIB and font\n");
    if (Bitmap && Bits && Font)
    {
        HGDIOBJ OldBitmap = SelectObject(Dc, Bitmap);
        HGDIOBJ OldFont = SelectObject(Dc, Font);
        UINT Index;
        BOOL Drawn;

        memset(Bits, 0xff, sizeof(*Bits) * WIDTH * HEIGHT);
        SetBkMode(Dc, TRANSPARENT);
        SetTextColor(Dc, RGB(0, 0, 0));
        Drawn = TextOutW(Dc, 8, 8, Text, ARRAYSIZE(Text) - 1);
        ok(Drawn, "Could not draw the text\n");
        GdiFlush();

        if (Drawn)
        {
            for (Index = 0; Index < WIDTH * HEIGHT; ++Index)
            {
                DWORD Pixel = Bits[Index] & 0xffffff;
                BYTE Red = Pixel >> 16, Green = (Pixel >> 8) & 0xff, Blue = Pixel & 0xff;

                if (Red != Green || Red != Blue)
                {
                    Mode = SubpixelText;
                    break;
                }
                if (Pixel != 0xffffff)
                    Mode = max(Mode, Pixel == 0 ? MonochromeText : GrayscaleText);
            }
        }
        SelectObject(Dc, OldFont);
        SelectObject(Dc, OldBitmap);
    }
    DeleteObject(Font);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Mode;
}

START_TEST(FontSmoothingType)
{
    static const struct
    {
        UINT Value;
        TEXT_MODE WhenEnabled;
    } Cases[] =
    {
        { 0, GrayscaleText },
        { FE_FONTSMOOTHINGSTANDARD, GrayscaleText },
        { FE_FONTSMOOTHINGCLEARTYPE, SubpixelText },
        { FE_FONTSMOOTHINGSTANDARD | FE_FONTSMOOTHINGCLEARTYPE, SubpixelText },
    };
    BOOL OriginalEnabled, Enabled, Result;
    UINT OriginalType, Index;

    Result = SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &OriginalEnabled, 0) &&
             SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE, 0, &OriginalType, 0);
    ok(Result, "Could not read the font smoothing settings\n");
    if (!Result)
        return;

    for (Enabled = FALSE; Enabled <= TRUE; ++Enabled)
    {
        Result = SystemParametersInfoW(SPI_SETFONTSMOOTHING, Enabled, NULL, 0);
        ok(Result, "Could not set smoothing to %d\n", Enabled);
        if (!Result)
            continue;

        for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
        {
            TEXT_MODE Expected = Enabled ? Cases[Index].WhenEnabled : MonochromeText;
            TEXT_MODE Actual;

            Result = SystemParametersInfoW(SPI_SETFONTSMOOTHINGTYPE, 0, UlongToPtr(Cases[Index].Value), 0);
            ok(Result, "Could not set type %#x\n", Cases[Index].Value);
            if (!Result)
                continue;

            Actual = MeasureText();
            ok(Actual == Expected, "Smoothing %d and type %#x rendered mode %d, expected %d\n",
               Enabled, Cases[Index].Value, Actual, Expected);
        }
    }

    Result = SystemParametersInfoW(SPI_SETFONTSMOOTHINGTYPE, 0, UlongToPtr(OriginalType), 0);
    ok(Result, "Could not restore font smoothing type %#x\n", OriginalType);
    Result = SystemParametersInfoW(SPI_SETFONTSMOOTHING, OriginalEnabled, NULL, 0);
    ok(Result, "Could not restore font smoothing to %d\n", OriginalEnabled);
}
