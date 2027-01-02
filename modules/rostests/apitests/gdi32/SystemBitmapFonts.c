/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the system bitmap fonts GDI loads at startup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _FOUND_FONT
{
    BOOL Found;
    DWORD Type;
    BYTE CharSet;
    BYTE PitchAndFamily;
} FOUND_FONT;

static INT CALLBACK
FindFontProc(const LOGFONTW *Logical, const TEXTMETRICW *Metrics, DWORD Type, LPARAM Param)
{
    FOUND_FONT *Found = (FOUND_FONT *)Param;

    Found->Found = TRUE;
    Found->Type = Type;
    Found->CharSet = Metrics->tmCharSet;
    Found->PitchAndFamily = Metrics->tmPitchAndFamily;
    return 0;
}

static FOUND_FONT
FindFont(HDC Dc, PCWSTR Face)
{
    FOUND_FONT Found;
    LOGFONTW Logical;

    ZeroMemory(&Found, sizeof(Found));
    ZeroMemory(&Logical, sizeof(Logical));
    Logical.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(Logical.lfFaceName, Face, LF_FACESIZE);
    EnumFontFamiliesExW(Dc, &Logical, FindFontProc, (LPARAM)&Found, 0);
    return Found;
}

static VOID
TestStockFace(HDC Dc, INT Stock, PCWSTR Face, BYTE CharSet)
{
    WCHAR Name[LF_FACESIZE];
    TEXTMETRICW Metrics;
    HGDIOBJ Old;

    Old = SelectObject(Dc, GetStockObject(Stock));
    ZeroMemory(Name, sizeof(Name));
    ok(GetTextFaceW(Dc, LF_FACESIZE, Name) != 0, "GetTextFaceW failed for stock font %d\n", Stock);
    ok(lstrcmpiW(Name, Face) == 0, "stock font %d has the face %ls\n", Stock, Name);
    ok(GetTextMetricsW(Dc, &Metrics), "GetTextMetricsW failed for stock font %d\n", Stock);
    ok(Metrics.tmCharSet == CharSet, "stock font %d has the charset %u\n", Stock, Metrics.tmCharSet);
    ok(!(Metrics.tmPitchAndFamily & TMPF_VECTOR), "stock font %d is not a bitmap font: 0x%x\n", Stock,
       Metrics.tmPitchAndFamily);
    SelectObject(Dc, Old);
}

static VOID
TestStockLogFont(INT Stock, PCWSTR Face, LONG Height, LONG Width, LONG Weight, BYTE CharSet, BYTE PitchAndFamily)
{
    LOGFONTW Logical;

    ZeroMemory(&Logical, sizeof(Logical));
    ok(GetObjectW(GetStockObject(Stock), sizeof(Logical), &Logical) == sizeof(Logical), "GetObjectW failed for %d\n", Stock);
    ok(lstrcmpW(Logical.lfFaceName, Face) == 0, "stock font %d is named '%ls'\n", Stock, Logical.lfFaceName);
    ok(Logical.lfHeight == Height, "stock font %d has the height %ld\n", Stock, Logical.lfHeight);
    ok(Logical.lfWidth == Width, "stock font %d has the width %ld\n", Stock, Logical.lfWidth);
    ok(Logical.lfWeight == Weight, "stock font %d has the weight %ld\n", Stock, Logical.lfWeight);
    ok(Logical.lfCharSet == CharSet, "stock font %d has the charset %u\n", Stock, Logical.lfCharSet);
    ok(Logical.lfPitchAndFamily == PitchAndFamily, "stock font %d has the pitch 0x%x\n", Stock, Logical.lfPitchAndFamily);
}

static VOID
TestOemRequest(HDC Dc, LONG Height, LONG Weight, BYTE PitchAndFamily)
{
    TEXTMETRICW Metrics;
    LOGFONTW Logical;
    HFONT Font;
    HGDIOBJ Old;

    ZeroMemory(&Logical, sizeof(Logical));
    Logical.lfHeight = Height;
    Logical.lfWeight = Weight;
    Logical.lfCharSet = OEM_CHARSET;
    Logical.lfPitchAndFamily = PitchAndFamily;
    Font = CreateFontIndirectW(&Logical);
    ok(Font != NULL, "CreateFontIndirectW failed\n");
    if (!Font)
        return;
    Old = SelectObject(Dc, Font);
    ok(GetTextMetricsW(Dc, &Metrics), "GetTextMetricsW failed\n");
    ok(Metrics.tmCharSet == OEM_CHARSET, "an OEM request of height %ld, weight %ld and pitch 0x%x has the charset %u\n",
       Height, Weight, PitchAndFamily, Metrics.tmCharSet);
    ok(Metrics.tmPitchAndFamily & TMPF_TRUETYPE, "an OEM request of height %ld, weight %ld and pitch 0x%x is not TrueType: 0x%x\n",
       Height, Weight, PitchAndFamily, Metrics.tmPitchAndFamily);
    if (PitchAndFamily & FIXED_PITCH)
        ok(!(Metrics.tmPitchAndFamily & TMPF_FIXED_PITCH), "an OEM request of pitch 0x%x is not fixed pitch: 0x%x\n",
           PitchAndFamily, Metrics.tmPitchAndFamily);
    SelectObject(Dc, Old);
    DeleteObject(Font);
}

START_TEST(SystemBitmapFonts)
{
    FOUND_FONT Found;
    HDC Dc;

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    if (!Dc)
        return;

    Found = FindFont(Dc, L"Terminal");
    ok(Found.Found, "the Terminal font is not enumerated\n");
    ok(Found.Type == RASTER_FONTTYPE, "Terminal has the type 0x%lx\n", Found.Type);
    ok(Found.CharSet == OEM_CHARSET, "Terminal has the charset %u\n", Found.CharSet);
    ok(!(Found.PitchAndFamily & TMPF_FIXED_PITCH), "Terminal is not fixed pitch: 0x%x\n", Found.PitchAndFamily);

    Found = FindFont(Dc, L"System");
    ok(Found.Found, "the System font is not enumerated\n");
    ok(Found.Type == RASTER_FONTTYPE, "System has the type 0x%lx\n", Found.Type);

    TestStockLogFont(OEM_FIXED_FONT, L"Terminal", 12, 8, FW_NORMAL, OEM_CHARSET, FIXED_PITCH | FF_MODERN);
    TestStockLogFont(SYSTEM_FONT, L"System", 16, 7, FW_BOLD, ANSI_CHARSET, VARIABLE_PITCH | FF_SWISS);
    TestStockLogFont(SYSTEM_FIXED_FONT, L"Fixedsys", 15, 8, FW_NORMAL, ANSI_CHARSET, FIXED_PITCH | FF_MODERN);
    TestStockFace(Dc, OEM_FIXED_FONT, L"Terminal", OEM_CHARSET);
    TestStockFace(Dc, SYSTEM_FONT, L"System", ANSI_CHARSET);
    TestOemRequest(Dc, 0, FW_DONTCARE, DEFAULT_PITCH | FF_DONTCARE);
    TestOemRequest(Dc, 0, FW_BOLD, DEFAULT_PITCH | FF_DONTCARE);
    TestOemRequest(Dc, 0, FW_DONTCARE, FIXED_PITCH | FF_DONTCARE);
    TestOemRequest(Dc, 12, FW_NORMAL, FIXED_PITCH | FF_MODERN);

    DeleteDC(Dc);
}
