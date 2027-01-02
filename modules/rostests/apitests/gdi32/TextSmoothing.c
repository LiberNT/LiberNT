/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check how smoothed text is mixed with its background
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SIZE 100
#define COLUMN 20
#define STEPS 80
#define MAX_COLORS 6

typedef struct _MIX_TEST
{
    BYTE Quality;
    COLORREF Text;
    COLORREF Background;
    UINT Contrast;
    UINT Count;
    DWORD Pixels[MAX_COLORS];
} MIX_TEST;

/* The pixels are 0xRRGGBB, the text and background colors 0xBBGGRR */
static const MIX_TEST MixTests[] =
{
    { ANTIALIASED_QUALITY, 0x000000, 0xFFFFFF, 1200, 5, { 0xFFFFFF, 0x000000, 0xBDBDBD, 0x8C8C8C, 0xE1E1E1 } },
    { ANTIALIASED_QUALITY, 0xFFFFFF, 0x000000, 1200, 5, { 0x000000, 0xFFFFFF, 0xBDBDBD, 0xE1E1E1, 0x8C8C8C } },
    { ANTIALIASED_QUALITY, 0x808080, 0xFFFFFF, 1200, 5, { 0xFFFFFF, 0x808080, 0xDEDEDE, 0xC6C6C6, 0xF0F0F0 } },
    { ANTIALIASED_QUALITY, 0xFFFFFF, 0x808080, 1200, 5, { 0x808080, 0xFFFFFF, 0xDEDEDE, 0xF0F0F0, 0xC6C6C6 } },
    { ANTIALIASED_QUALITY, 0x000000, 0x808080, 1200, 5, { 0x808080, 0x000000, 0x5F5F5F, 0x464646, 0x717171 } },
    { ANTIALIASED_QUALITY, 0x808080, 0x000000, 1200, 5, { 0x000000, 0x808080, 0x5F5F5F, 0x717171, 0x464646 } },
    { ANTIALIASED_QUALITY, 0x404040, 0xC0C0C0, 1200, 5, { 0xC0C0C0, 0x404040, 0x9F9F9F, 0x868686, 0xB1B1B1 } },
    { ANTIALIASED_QUALITY, 0xC0C0C0, 0x404040, 1200, 5, { 0x404040, 0xC0C0C0, 0x9F9F9F, 0xB1B1B1, 0x868686 } },
    { ANTIALIASED_QUALITY, 0xFF0000, 0xFFFFFF, 1200, 5, { 0xFFFFFF, 0x0000FF, 0xBDBDFF, 0x8C8CFF, 0xE1E1FF } },
    { ANTIALIASED_QUALITY, 0x00FF00, 0x0000FF, 1200, 5, { 0xFF0000, 0x00FF00, 0xBDBD00, 0x8CE100, 0xE18C00 } },
    { ANTIALIASED_QUALITY, 0x202020, 0x606060, 1200, 5, { 0x606060, 0x202020, 0x4F4F4F, 0x434343, 0x585858 } },
    { ANTIALIASED_QUALITY, 0xE0E0E0, 0xFFFFFF, 1200, 5, { 0xFFFFFF, 0xE0E0E0, 0xF7F7F7, 0xF1F1F1, 0xFBFBFB } },
    { CLEARTYPE_QUALITY, 0x000000, 0xFFFFFF, 1200, 6, { 0xFFFFFF, 0x000000, 0xB6B6B6, 0x3A3A3A, 0xDBDBDB, 0x666666 } },
    { CLEARTYPE_QUALITY, 0xFFFFFF, 0x000000, 1200, 6, { 0x000000, 0xFFFFFF, 0x666666, 0xDBDBDB, 0x3A3A3A, 0xB6B6B6 } },
    { CLEARTYPE_QUALITY, 0x808080, 0xFFFFFF, 1200, 6, { 0xFFFFFF, 0x808080, 0xD6D6D6, 0x979797, 0xEBEBEB, 0xADADAD } },
    { CLEARTYPE_QUALITY, 0xFFFFFF, 0x808080, 1200, 6, { 0x808080, 0xFFFFFF, 0xADADAD, 0xEBEBEB, 0x979797, 0xD6D6D6 } },
    { CLEARTYPE_QUALITY, 0x000000, 0x808080, 1200, 6, { 0x808080, 0x000000, 0x5C5C5C, 0x1D1D1D, 0x6E6E6E, 0x333333 } },
    { CLEARTYPE_QUALITY, 0x808080, 0x000000, 1200, 6, { 0x000000, 0x808080, 0x333333, 0x6E6E6E, 0x1D1D1D, 0x5C5C5C } },
    { CLEARTYPE_QUALITY, 0x404040, 0xC0C0C0, 1200, 6, { 0xC0C0C0, 0x404040, 0x989898, 0x585858, 0xACACAC, 0x6E6E6E } },
    { CLEARTYPE_QUALITY, 0xC0C0C0, 0x404040, 1200, 6, { 0x404040, 0xC0C0C0, 0x6E6E6E, 0xACACAC, 0x585858, 0x989898 } },
    { CLEARTYPE_QUALITY, 0xFF0000, 0xFFFFFF, 1200, 6, { 0xFFFFFF, 0x0000FF, 0xB6B6FF, 0x3A3AFF, 0xDBDBFF, 0x6666FF } },
    { CLEARTYPE_QUALITY, 0x00FF00, 0x0000FF, 1200, 6, { 0xFF0000, 0x00FF00, 0xB66600, 0x3ADB00, 0xDB3A00, 0x66B600 } },
    { CLEARTYPE_QUALITY, 0x202020, 0x606060, 1200, 6, { 0x606060, 0x202020, 0x4C4C4C, 0x2C2C2C, 0x565656, 0x363636 } },
    { CLEARTYPE_QUALITY, 0xE0E0E0, 0xFFFFFF, 1200, 6, { 0xFFFFFF, 0xE0E0E0, 0xF5F5F5, 0xE5E5E5, 0xFAFAFA, 0xEAEAEA } },
    { CLEARTYPE_QUALITY, 0x000000, 0xFFFFFF, 1000, 6, { 0xFFFFFF, 0x000000, 0xAAAAAA, 0x2B2B2B, 0xD4D4D4, 0x555555 } },
    { CLEARTYPE_QUALITY, 0x808080, 0xFFFFFF, 1000, 6, { 0xFFFFFF, 0x808080, 0xD5D5D5, 0x959595, 0xEAEAEA, 0xAAAAAA } },
    { ANTIALIASED_QUALITY, 0x000000, 0xFFFFFF, 1000, 5, { 0xFFFFFF, 0x000000, 0xBDBDBD, 0x8C8C8C, 0xE1E1E1 } },
    { CLEARTYPE_QUALITY, 0x000000, 0xFFFFFF, 1400, 6, { 0xFFFFFF, 0x000000, 0xBFBFBF, 0x484848, 0xDFDFDF, 0x747474 } },
    { CLEARTYPE_QUALITY, 0x808080, 0xFFFFFF, 1400, 6, { 0xFFFFFF, 0x808080, 0xD8D8D8, 0x979797, 0xECECEC, 0xAFAFAF } },
    { ANTIALIASED_QUALITY, 0x000000, 0xFFFFFF, 1400, 5, { 0xFFFFFF, 0x000000, 0xBDBDBD, 0x8C8C8C, 0xE1E1E1 } },
    { CLEARTYPE_QUALITY, 0x000000, 0xFFFFFF, 1800, 6, { 0xFFFFFF, 0x000000, 0xCCCCCC, 0x5F5F5F, 0xE6E6E6, 0x8B8B8B } },
    { CLEARTYPE_QUALITY, 0x808080, 0xFFFFFF, 1800, 6, { 0xFFFFFF, 0x808080, 0xDCDCDC, 0x9B9B9B, 0xEEEEEE, 0xB2B2B2 } },
    { ANTIALIASED_QUALITY, 0x000000, 0xFFFFFF, 1800, 5, { 0xFFFFFF, 0x000000, 0xBDBDBD, 0x8C8C8C, 0xE1E1E1 } },
    { CLEARTYPE_QUALITY, 0x000000, 0xFFFFFF, 2200, 6, { 0xFFFFFF, 0x000000, 0xD4D4D4, 0x727272, 0xEAEAEA, 0x9B9B9B } },
    { CLEARTYPE_QUALITY, 0x808080, 0xFFFFFF, 2200, 6, { 0xFFFFFF, 0x808080, 0xDFDFDF, 0x9E9E9E, 0xEFEFEF, 0xB6B6B6 } },
    { ANTIALIASED_QUALITY, 0x000000, 0xFFFFFF, 2200, 5, { 0xFFFFFF, 0x000000, 0xBDBDBD, 0x8C8C8C, 0xE1E1E1 } },
};

static HANDLE LoadTestFont(LPCWSTR Name)
{
    HMODULE Module = GetModuleHandleW(NULL);
    HRSRC Resource = FindResourceW(Module, Name, (LPCWSTR)RT_RCDATA);
    DWORD Fonts = 0;

    if (Resource == NULL)
        return NULL;
    return AddFontMemResourceEx(LockResource(LoadResource(Module, Resource)), SizeofResource(Module, Resource), NULL,
                                &Fonts);
}

/* The glyph is a rectangle: scaled down the page, its lower edge covers a different part of a pixel at each step */
static void DrawStep(HDC Dc, const MIX_TEST *Test, INT Step)
{
    XFORM Scale = { 1.0f, 0.0f, 0.0f, 1.0f + Step * 0.0131f, 0.0f, 0.0f };
    RECT Rect = { 0, 0, SIZE, SIZE };
    HBRUSH Brush = CreateSolidBrush(Test->Background);
    HGDIOBJ OldFont;
    HFONT Font;

    Font = CreateFontW(-50, 0, 0, 0, 0, 0, 0, 0, DEFAULT_CHARSET, 0, 0, Test->Quality, 0, L"ReactOSTestMarlett");
    OldFont = SelectObject(Dc, Font);
    FillRect(Dc, &Rect, Brush);
    SetTextColor(Dc, Test->Text);
    SetWorldTransform(Dc, &Scale);
    TextOutW(Dc, 0, 0, L"g", 1);
    GdiFlush();
    ModifyWorldTransform(Dc, NULL, MWT_IDENTITY);
    SelectObject(Dc, OldFont);
    DeleteObject(Font);
    DeleteObject(Brush);
}

static void TestMix(HDC Dc, const DWORD *Bits, const MIX_TEST *Test)
{
    BOOL Seen[MAX_COLORS] = { FALSE };
    UINT Contrast = 0, Index, Others = 0;
    DWORD First = 0;
    INT Step, Y;

    ok(SystemParametersInfoW(SPI_SETFONTSMOOTHINGCONTRAST, 0, UlongToPtr(Test->Contrast), 0),
       "contrast %u was refused\n", Test->Contrast);
    SystemParametersInfoW(SPI_GETFONTSMOOTHINGCONTRAST, 0, &Contrast, 0);
    ok(Contrast == Test->Contrast, "the contrast is %u, expected %u\n", Contrast, Test->Contrast);

    for (Step = 0; Step < STEPS; Step++)
    {
        DrawStep(Dc, Test, Step);
        for (Y = 0; Y < SIZE; Y++)
        {
            DWORD Pixel = Bits[Y * SIZE + COLUMN] & 0xFFFFFF;

            for (Index = 0; Index < Test->Count && Test->Pixels[Index] != Pixel; Index++);
            if (Index < Test->Count)
                Seen[Index] = TRUE;
            else if (Others++ == 0)
                First = Pixel;
        }
    }

    ok(Others == 0, "quality %u, text %06lx on %06lx, contrast %u: %u pixels of other colors, the first %06lx\n",
       Test->Quality, Test->Text, Test->Background, Test->Contrast, Others, First);
    for (Index = 0; Index < Test->Count; Index++)
        ok(Seen[Index], "quality %u, text %06lx on %06lx, contrast %u: no pixel is %06lx\n",
           Test->Quality, Test->Text, Test->Background, Test->Contrast, Test->Pixels[Index]);
}

/* Black text on white with a contrast of 1200, by coverage */
static const BYTE GrayColors[16] =
{
    0xFF, 0xF0, 0xE9, 0xE1, 0xD9, 0xD0, 0xC7, 0xBD, 0xB2, 0xA7, 0x9A, 0x8C, 0x7C, 0x68, 0x4D, 0x00
};
static const BYTE ClearTypeColors[7] = { 0xFF, 0xDB, 0xB6, 0x90, 0x66, 0x3A, 0x00 };

static INT CoverageOf(BYTE Quality, BYTE Color)
{
    const BYTE *Colors = Quality == CLEARTYPE_QUALITY ? ClearTypeColors : GrayColors;
    INT Count = Quality == CLEARTYPE_QUALITY ? ARRAYSIZE(ClearTypeColors) : ARRAYSIZE(GrayColors), Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Colors[Index] == Color)
            return Index;
    }
    return -1;
}

static void DrawLetters(HDC Dc, INT Height, BYTE Quality, LPCSTR Text, UINT Count)
{
    HFONT Font = CreateFontW(-Height, 0, 0, 0, 0, 0, 0, 0, DEFAULT_CHARSET, 0, 0, Quality, 0, L"ReactOSTestTahoma");
    HGDIOBJ OldFont = SelectObject(Dc, Font);
    INT Dx[2] = { 0, 0 };

    PatBlt(Dc, 0, 0, SIZE, SIZE, WHITENESS);
    ExtTextOutA(Dc, 10, 10, 0, NULL, Text, Count, Dx);
    GdiFlush();
    SelectObject(Dc, OldFont);
    DeleteObject(Font);
}

/* The levels of the three colors of a ClearType pixel, each the sum of three neighbours of five parts from 0 to 2 */
static BOOL IsClearTypePixel(const INT *Levels)
{
    INT Parts, Digits, Part[5], i;

    for (Parts = 0; Parts < 243; Parts++)
    {
        for (Digits = Parts, i = 0; i < 5; i++, Digits /= 3)
            Part[i] = Digits % 3;
        if (Part[0] + Part[1] + Part[2] == Levels[0] && Part[1] + Part[2] + Part[3] == Levels[1] &&
            Part[2] + Part[3] + Part[4] == Levels[2])
            return TRUE;
    }
    return FALSE;
}

/* The levels of two letters add up, then the nearest ones a pixel can have are taken */
static void AddClearType(const INT *A, const INT *B, INT *Result)
{
    static INT Pixels[343][3], Count;
    INT Sum[3], Index, Distance, Best = MAXLONG, i;

    if (Count == 0)
    {
        for (Index = 0; Index < 343; Index++)
        {
            Pixels[Count][0] = Index / 49;
            Pixels[Count][1] = Index / 7 % 7;
            Pixels[Count][2] = Index % 7;
            if (IsClearTypePixel(Pixels[Count]))
                Count++;
        }
    }
    for (i = 0; i < 3; i++)
        Sum[i] = min(A[i] + B[i], 6);
    for (Index = 0; Index < Count; Index++)
    {
        for (Distance = i = 0; i < 3; i++)
            Distance += (Pixels[Index][i] - Sum[i]) * (Pixels[Index][i] - Sum[i]);
        if (Distance < Best)
        {
            Best = Distance;
            CopyMemory(Result, Pixels[Index], sizeof(Pixels[Index]));
        }
    }
}

/* Two letters of a string on the same place are mixed with the background once */
static void TestOverlap(HDC Dc, const DWORD *Bits, BYTE Quality)
{
    static const LPCSTR Pairs[] = { "ao", "gs", "S8", "mw", "eg", "xk" };
    static DWORD First[SIZE * SIZE], Second[SIZE * SIZE];
    UINT Pair, Index, Unknown, Wrong, Both;
    INT Height;

    SetTextColor(Dc, RGB(0, 0, 0));
    for (Height = 30; Height < 50; Height += 5)
    {
        for (Pair = 0; Pair < ARRAYSIZE(Pairs); Pair++)
        {
            DrawLetters(Dc, Height, Quality, Pairs[Pair], 1);
            CopyMemory(First, Bits, sizeof(First));
            DrawLetters(Dc, Height, Quality, Pairs[Pair] + 1, 1);
            CopyMemory(Second, Bits, sizeof(Second));
            DrawLetters(Dc, Height, Quality, Pairs[Pair], 2);
            Unknown = Wrong = Both = 0;
            for (Index = 0; Index < SIZE * SIZE; Index++)
            {
                INT A[3], B[3], Expected[3], i;

                if (((First[Index] & Second[Index] & Bits[Index]) & 0xFFFFFF) == 0xFFFFFF)
                    continue;
                for (i = 0; i < 3; i++)
                {
                    A[i] = CoverageOf(Quality, (BYTE)(First[Index] >> (16 - i * 8)));
                    B[i] = CoverageOf(Quality, (BYTE)(Second[Index] >> (16 - i * 8)));
                    Expected[i] = A[i] | B[i];
                    if (A[i] < 0 || B[i] < 0)
                        Unknown++;
                }
                if (Quality == CLEARTYPE_QUALITY)
                    AddClearType(A, B, Expected);
                for (i = 0; i < 3; i++)
                {
                    if (CoverageOf(Quality, (BYTE)(Bits[Index] >> (16 - i * 8))) != Expected[i])
                        Wrong++;
                    if (A[i] > 0 && B[i] > 0)
                        Both++;
                }
            }
            ok(Both != 0, "quality %u, %d px, '%s': the letters do not overlap\n", Quality, Height, Pairs[Pair]);
            ok(Unknown == 0, "quality %u, %d px, '%s': %u channels are not of a known coverage\n", Quality, Height,
               Pairs[Pair], Unknown);
            ok(Wrong == 0, "quality %u, %d px, '%s': %u channels are mixed wrong\n", Quality, Height, Pairs[Pair],
               Wrong);
        }
    }
}

/* Text is smoothed only on surfaces with more than 256 colors */
static void TestDepth(WORD Depth)
{
    static const BYTE Qualities[] = { DEFAULT_QUALITY, ANTIALIASED_QUALITY, CLEARTYPE_QUALITY };
    struct
    {
        BITMAPINFOHEADER Header;
        RGBQUAD Colors[256];
    } Info = { { sizeof(BITMAPINFOHEADER), SIZE, -SIZE, 1, Depth, BI_RGB } };
    static BYTE Plain[SIZE * SIZE * 4];
    UINT Size = ((SIZE * Depth + 31) / 32) * 4 * SIZE, Last = (1 << Depth) - 1, Index;
    HDC Dc = CreateCompatibleDC(NULL);
    HGDIOBJ OldBitmap;
    HBITMAP Bitmap;
    PVOID Bits = NULL;

    for (Index = 0; Index <= Last && Depth <= 8; Index++)
    {
        Info.Colors[Index].rgbRed = Info.Colors[Index].rgbGreen = Info.Colors[Index].rgbBlue =
            (BYTE)(Index * 255 / Last);
    }
    Bitmap = CreateDIBSection(Dc, (BITMAPINFO *)&Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    ok(Bitmap != NULL, "%u bpp: CreateDIBSection failed\n", Depth);
    if (Bitmap != NULL)
    {
        OldBitmap = SelectObject(Dc, Bitmap);
        SetBkMode(Dc, TRANSPARENT);
        DrawLetters(Dc, 30, NONANTIALIASED_QUALITY, "g", 1);
        CopyMemory(Plain, Bits, Size);
        for (Index = 0; Index < ARRAYSIZE(Qualities); Index++)
        {
            DrawLetters(Dc, 30, Qualities[Index], "g", 1);
            if (Depth <= 8)
                ok(memcmp(Plain, Bits, Size) == 0, "%u bpp: text of quality %u is smoothed\n", Depth,
                   Qualities[Index]);
            else if (Qualities[Index] != DEFAULT_QUALITY)
                ok(memcmp(Plain, Bits, Size) != 0, "%u bpp: text of quality %u is not smoothed\n", Depth,
                   Qualities[Index]);
        }
        SelectObject(Dc, OldBitmap);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
}

START_TEST(TextSmoothing)
{
    static const WORD Depths[] = { 1, 4, 8, 16, 24, 32 };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SIZE, -SIZE, 1, 32, BI_RGB } };
    HDC Dc = CreateCompatibleDC(NULL);
    UINT OldContrast = 0, Index;
    DWORD *Bits = NULL;
    HGDIOBJ OldBitmap;
    HBITMAP Bitmap;
    HANDLE Font, LetterFont;

    Font = LoadTestFont(L"ReactOSTestMarlett.ttf");
    LetterFont = LoadTestFont(L"ReactOSTestTahoma.ttf");
    ok(Font != NULL && LetterFont != NULL, "the test fonts were not loaded\n");
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    ok(SystemParametersInfoW(SPI_GETFONTSMOOTHINGCONTRAST, 0, &OldContrast, 0), "the contrast is not known\n");
    if (Font != NULL && LetterFont != NULL && Bitmap != NULL)
    {
        OldBitmap = SelectObject(Dc, Bitmap);
        SetGraphicsMode(Dc, GM_ADVANCED);
        SetBkMode(Dc, TRANSPARENT);
        for (Index = 0; Index < ARRAYSIZE(MixTests); Index++)
            TestMix(Dc, Bits, &MixTests[Index]);
        SystemParametersInfoW(SPI_SETFONTSMOOTHINGCONTRAST, 0, UlongToPtr(1200), 0);
        TestOverlap(Dc, Bits, ANTIALIASED_QUALITY);
        TestOverlap(Dc, Bits, CLEARTYPE_QUALITY);
        for (Index = 0; Index < ARRAYSIZE(Depths); Index++)
            TestDepth(Depths[Index]);
        SystemParametersInfoW(SPI_SETFONTSMOOTHINGCONTRAST, 0, UlongToPtr(OldContrast), 0);
        SelectObject(Dc, OldBitmap);
    }
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    if (Font != NULL)
        RemoveFontMemResourceEx(Font);
    if (LetterFont != NULL)
        RemoveFontMemResourceEx(LetterFont);
}
