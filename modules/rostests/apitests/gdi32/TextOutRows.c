/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that text stays between the ascent and the descent of its font
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define PICTURE 512
#define CENTER  (PICTURE / 2)

static DWORD *Pixels;
static HDC Dc;

/* Counts the rows from the baseline, positive towards the ascent, with the writing direction turned to the right */
static BOOL
FindRows(LONG Escapement, LONG *First, LONG *Last)
{
    LONG X, Y, Row;

    GdiFlush();
    *First = -PICTURE;
    *Last = PICTURE;
    for (Y = 0; Y < PICTURE; ++Y)
    {
        for (X = 0; X < PICTURE; ++X)
        {
            if (!(Pixels[Y * PICTURE + X] & 0xffffff))
                continue;
            switch (Escapement)
            {
                case 900: Row = CENTER - X; break;
                case 1800: Row = Y - CENTER + 1; break;
                case 2700: Row = X - CENTER + 1; break;
                default: Row = CENTER - Y; break;
            }
            *First = max(*First, Row);
            *Last = min(*Last, Row);
        }
    }
    return *First != -PICTURE;
}

/* A scaled font has its own rounded ascent and descent */
static VOID
TestText(LONG Height, BYTE Quality, LONG Escapement, LONG Scale)
{
    static const struct { WCHAR Letter; BOOL Above, Below; } Letters[] =
    {
        { L'A', FALSE, FALSE }, { L'|', FALSE, TRUE }, { 0x6b8, FALSE, FALSE }, { 0x6a5, FALSE, FALSE },
        { 0x6b4, TRUE, FALSE },
    };
    XFORM Transform = { (FLOAT)Scale, 0.0f, 0.0f, (FLOAT)Scale, 0.0f, 0.0f };
    LONG Ascent, Descent, First, Last, Slack = Scale - 1;
    TEXTMETRICW Metrics;
    HGDIOBJ OldFont;
    ULONG Index;
    HFONT Font;
    BOOL Ready;

    Font = CreateFontW(Height, 0, Escapement, Escapement, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, Quality, DEFAULT_PITCH, L"ReactOSTestTahoma");
    OldFont = Font ? SelectObject(Dc, Font) : NULL;
    Ready = OldFont && GetTextMetricsW(Dc, &Metrics);
    ok(Ready, "height %ld, quality %u, angle %ld: the font cannot be used\n", Height, Quality, Escapement);
    Ascent = Ready ? Metrics.tmAscent * Scale : 0;
    Descent = Ready ? Metrics.tmDescent * Scale : 0;
    for (Index = 0; Ready && Index < ARRAYSIZE(Letters); ++Index)
    {
        ZeroMemory(Pixels, PICTURE * PICTURE * sizeof(*Pixels));
        SetGraphicsMode(Dc, GM_ADVANCED);
        SetWorldTransform(Dc, &Transform);
        ok(TextOutW(Dc, CENTER / Scale, CENTER / Scale, &Letters[Index].Letter, 1), "TextOutW failed\n");
        ModifyWorldTransform(Dc, NULL, MWT_IDENTITY);
        SetGraphicsMode(Dc, GM_COMPATIBLE);
        ok(FindRows(Escapement, &First, &Last), "U+%04x: nothing was drawn\n", Letters[Index].Letter);
        ok(First <= Ascent + Slack && Last > -Descent - Slack,
           "height %ld, quality %u, angle %ld, scale %ld, U+%04x: rows %ld to %ld, ascent %ld, descent %ld\n", Height, Quality,
           Escapement, Scale, Letters[Index].Letter, First, Last, Ascent, Descent);
        if (Height <= -40 && Letters[Index].Below)
            ok(Last <= 1 - Descent && Last >= 1 - Descent - Slack,
               "height %ld, quality %u, angle %ld, scale %ld, U+%04x: last row %ld, descent %ld\n", Height, Quality, Escapement,
               Scale, Letters[Index].Letter, Last, Descent);
        if (Height <= -40 && Letters[Index].Above)
            ok(First >= Ascent && First <= Ascent + Slack,
               "height %ld, quality %u, angle %ld, scale %ld, U+%04x: first row %ld, ascent %ld\n", Height, Quality, Escapement,
               Scale, Letters[Index].Letter, First, Ascent);
    }
    if (OldFont)
        SelectObject(Dc, OldFont);
    if (Font)
        DeleteObject(Font);
}

/* The rectangle of ExtTextOutW cuts further, and a rectangle beyond the descent brings nothing back */
static VOID
TestRectangle(VOID)
{
    static const struct { LONG Top, Bottom, First, Last; } Cases[] =
    {
        { -10, 5, 10, -4 }, { 3, 100, -3, -11 }, { -100, 100, 46, -11 }, { -100, -46, 0, 0 }, { 12, 100, 0, 0 },
    };
    HFONT Font = CreateFontW(-60, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, DEFAULT_PITCH, L"ReactOSTestTahoma");
    HGDIOBJ OldFont = Font ? SelectObject(Dc, Font) : NULL;
    LONG First, Last;
    ULONG Index;
    BOOL Found;
    RECT Rect;

    ok(OldFont != NULL, "the font cannot be used\n");
    for (Index = 0; OldFont && Index < ARRAYSIZE(Cases); ++Index)
    {
        ZeroMemory(Pixels, PICTURE * PICTURE * sizeof(*Pixels));
        SetRect(&Rect, 0, CENTER + Cases[Index].Top, PICTURE, CENTER + Cases[Index].Bottom);
        ok(ExtTextOutW(Dc, CENTER, CENTER, ETO_CLIPPED, &Rect, L"|", 1, NULL), "ExtTextOutW failed\n");
        Found = FindRows(0, &First, &Last);
        ok(Found == (Cases[Index].First != Cases[Index].Last), "rectangle %lu: found %d\n", Index, Found);
        if (Found)
            ok(First == Cases[Index].First && Last == Cases[Index].Last, "rectangle %lu: rows %ld to %ld, expected %ld to %ld\n",
               Index, First, Last, Cases[Index].First, Cases[Index].Last);
    }
    if (OldFont)
        SelectObject(Dc, OldFont);
    if (Font)
        DeleteObject(Font);
}

START_TEST(TextOutRows)
{
    static const BYTE Qualities[] = { NONANTIALIASED_QUALITY, ANTIALIASED_QUALITY, CLEARTYPE_QUALITY };
    static const LONG Heights[] = { -11, -16, -20, -24, -40, -60, 24 };
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), PICTURE, -PICTURE, 1, 32, BI_RGB } };
    HRSRC Resource = FindResourceW(NULL, L"ReactOSTestTahoma.ttf", MAKEINTRESOURCEW(10));
    DWORD Count = 0;
    HANDLE Memory;
    HGDIOBJ OldBitmap = NULL;
    ULONG Index, Quality;
    LONG Escapement;
    HBITMAP Bitmap = NULL;

    ok(Resource != NULL, "the font is missing\n");
    if (!Resource)
        return;
    Memory = AddFontMemResourceEx(LockResource(LoadResource(NULL, Resource)), SizeofResource(NULL, Resource), NULL, &Count);
    ok(Memory != NULL && Count == 1, "AddFontMemResourceEx returned %p, %lu fonts\n", Memory, Count);
    if (!Memory)
        return;
    Dc = CreateCompatibleDC(NULL);
    if (Dc)
        Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Pixels, NULL, 0);
    if (Bitmap)
        OldBitmap = SelectObject(Dc, Bitmap);
    ok(OldBitmap != NULL, "there is no picture to draw into, device context %p, bitmap %p\n", Dc, Bitmap);
    if (OldBitmap)
    {
        SetTextColor(Dc, RGB(255, 255, 255));
        SetBkMode(Dc, TRANSPARENT);
        SetTextAlign(Dc, TA_BASELINE);
        for (Quality = 0; Quality < ARRAYSIZE(Qualities); ++Quality)
        {
            for (Index = 0; Index < ARRAYSIZE(Heights); ++Index)
                TestText(Heights[Index], Qualities[Quality], 0, 1);
            for (Escapement = 900; Escapement <= 2700; Escapement += 900)
            {
                /* Upright ClearType text has other metrics than these */
                if (Qualities[Quality] != CLEARTYPE_QUALITY || Escapement == 1800)
                    TestText(-60, Qualities[Quality], Escapement, 1);
            }
            TestText(-60, Qualities[Quality], 0, 2);
        }
        TestRectangle();
        SelectObject(Dc, OldBitmap);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);
    RemoveFontMemResourceEx(Memory);
}
