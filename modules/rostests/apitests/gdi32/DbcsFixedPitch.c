/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the widths of fixed-pitch Japanese fonts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static LONG GetWidth(HDC hdc, WCHAR ch)
{
    SIZE size = { 0 };
    ok(GetTextExtentPoint32W(hdc, &ch, 1, &size), "GetTextExtentPoint32W failed\n");
    return size.cx;
}

static void TestSize(PCWSTR pszFace, LONG lfHeight, LONG lfWidth)
{
    LONG cxHalf = lfWidth ? lfWidth : abs(lfHeight) / 2;
    HDC hdc = CreateCompatibleDC(NULL);
    HFONT hFont = CreateFontW(lfHeight, lfWidth, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN,
                              pszFace);
    HGDIOBJ hOld = SelectObject(hdc, hFont);
    TEXTMETRICW tm = { 0 };

    winetest_push_context("%ls height %ld width %ld", pszFace, lfHeight, lfWidth);
    ok(GetTextMetricsW(hdc, &tm), "GetTextMetricsW failed\n");
    ok_long(tm.tmAveCharWidth, cxHalf);
    ok(!(tm.tmPitchAndFamily & TMPF_FIXED_PITCH), "pitch and family 0x%x\n", tm.tmPitchAndFamily);
    ok_long(GetWidth(hdc, L'i'), cxHalf);
    ok_long(GetWidth(hdc, L'W'), cxHalf);
    ok_long(GetWidth(hdc, 0xFF71), cxHalf);
    ok_long(GetWidth(hdc, 0x3042), 2 * cxHalf);
    ok_long(GetWidth(hdc, 0x6F22), 2 * cxHalf);
    winetest_pop_context();

    SelectObject(hdc, hOld);
    DeleteObject(hFont);
    DeleteDC(hdc);
}

static int CALLBACK EnumProc(const LOGFONTW *plf, const TEXTMETRICW *ptm, DWORD dwType, LPARAM lParam)
{
    const NEWTEXTMETRICW *pntm = (const NEWTEXTMETRICW *)ptm;

    ok(dwType & TRUETYPE_FONTTYPE, "font type 0x%lx\n", dwType);
    ok_long(pntm->ntmAvgWidth, pntm->ntmSizeEM / 2);
    ok_long(ptm->tmAveCharWidth, plf->lfHeight / 2);
    ok_long(plf->lfWidth, plf->lfHeight / 2);
    ++*(ULONG *)lParam;
    return FALSE;
}

static int CALLBACK AverageProc(const LOGFONTW *plf, const TEXTMETRICW *ptm, DWORD dwType, LPARAM lParam)
{
    *(LONG *)lParam = ((const NEWTEXTMETRICW *)ptm)->ntmAvgWidth;
    return FALSE;
}

static void TestAverage(PCWSTR pszFace)
{
    HDC hdc = CreateCompatibleDC(NULL);
    HFONT hFont = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, pszFace);
    HGDIOBJ hOld = SelectObject(hdc, hFont);
    LOGFONTW lf = { 0 };
    LONG lAverage = -1;
    BYTE ab[2] = { 0 };

    winetest_push_context("%ls", pszFace);
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy(lf.lfFaceName, pszFace);
    EnumFontFamiliesExW(hdc, &lf, AverageProc, (LPARAM)&lAverage, 0);
    ok_long(GetFontData(hdc, '2/SO', 2, ab, sizeof(ab)), sizeof(ab));
    ok_long(lAverage, MAKEWORD(ab[1], ab[0]));
    winetest_pop_context();

    SelectObject(hdc, hOld);
    DeleteObject(hFont);
    DeleteDC(hdc);
}

static ULONG TestEnum(PCWSTR pszFace)
{
    HDC hdc = CreateCompatibleDC(NULL);
    LOGFONTW lf = { 0 };
    ULONG cFonts = 0;

    lf.lfCharSet = SHIFTJIS_CHARSET;
    wcscpy(lf.lfFaceName, pszFace);
    winetest_push_context("%ls", pszFace);
    EnumFontFamiliesExW(hdc, &lf, EnumProc, (LPARAM)&cFonts, 0);
    winetest_pop_context();
    DeleteDC(hdc);
    return cFonts;
}

static void TestMissingFace(BYTE bCharSet, LONG lfWeight, BYTE bPitchAndFamily)
{
    HDC hdc = CreateCompatibleDC(NULL);
    HFONT hFont = CreateFontW(16, 0, 0, 0, lfWeight, FALSE, FALSE, FALSE, bCharSet, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, bPitchAndFamily, L"No such font");
    HGDIOBJ hOld = SelectObject(hdc, hFont);
    WCHAR szFace[LF_FACESIZE] = L"";
    TEXTMETRICW tm = { 0 };

    winetest_push_context("charset %u weight %ld pitch and family 0x%x", bCharSet, lfWeight, bPitchAndFamily);
    ok(GetTextFaceW(hdc, _countof(szFace), szFace) != 0, "GetTextFaceW failed\n");
    ok(GetTextMetricsW(hdc, &tm), "GetTextMetricsW failed\n");
    ok(!(tm.tmPitchAndFamily & TMPF_FIXED_PITCH), "pitch and family 0x%x\n", tm.tmPitchAndFamily);
    ok_int(tm.tmCharSet, bCharSet);
    if (bCharSet == ANSI_CHARSET)
        ok_wstr(szFace, L"Courier New");
    else
        ok(wcscmp(szFace, L"Courier New") != 0, "got Courier New\n");
    winetest_pop_context();

    SelectObject(hdc, hOld);
    DeleteObject(hFont);
    DeleteDC(hdc);
}

static void TestConsolas(void)
{
    HDC hdc = CreateCompatibleDC(NULL);
    HFONT hFont = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    HGDIOBJ hOld = SelectObject(hdc, hFont);
    BYTE ab[1024] = { 0 };
    OUTLINETEXTMETRICW *potm = (OUTLINETEXTMETRICW *)ab;
    PCWSTR pszFamily;

    ok(GetOutlineTextMetricsW(hdc, sizeof(ab), potm) != 0, "GetOutlineTextMetricsW failed\n");
    ok(!(potm->otmTextMetrics.tmPitchAndFamily & TMPF_FIXED_PITCH), "pitch and family 0x%x\n",
       potm->otmTextMetrics.tmPitchAndFamily);
    pszFamily = (PCWSTR)(ab + (ULONG_PTR)potm->otmpFamilyName);
    trace("Consolas is %s\n", wine_dbgstr_w(pszFamily));
    ok(!wcscmp(pszFamily, L"Consolas") || !wcscmp(pszFamily, L"Cascadia Mono"), "got %s\n", wine_dbgstr_w(pszFamily));
    ok_long(GetWidth(hdc, L'i'), GetWidth(hdc, L'W'));

    SelectObject(hdc, hOld);
    DeleteObject(hFont);
    DeleteDC(hdc);
}

START_TEST(DbcsFixedPitch)
{
    static const PCWSTR s_faces[] = { L"MS Gothic", L"BIZ UDGothic" };
    static const LONG s_sizes[][2] =
    {
        { 12, 0 }, { 14, 0 }, { 16, 0 }, { 20, 0 }, { 24, 0 }, { 100, 0 }, { -16, 0 },
        { 16, 8 }, { 16, 9 }, { 16, 10 }, { 20, 10 }, { 32, 8 }, { 32, 32 },
    };

    for (UINT i = 0; i < _countof(s_faces); i++)
    {
        ULONG cFonts = TestEnum(s_faces[i]);

        if (i != 0 && cFonts == 0)
        {
            skip("%ls is not installed\n", s_faces[i]);
            continue;
        }
        ok_long(cFonts, 1);
        TestAverage(s_faces[i]);
        for (UINT k = 0; k < _countof(s_sizes); k++)
            TestSize(s_faces[i], s_sizes[k][0], s_sizes[k][1]);
    }
    TestAverage(L"Arial");
    TestConsolas();
    for (UINT i = 0; i < 2; i++)
    {
        BYTE bCharSet = i ? SHIFTJIS_CHARSET : ANSI_CHARSET;
        TestMissingFace(bCharSet, FW_NORMAL, FIXED_PITCH);
        TestMissingFace(bCharSet, FW_NORMAL, FIXED_PITCH | FF_MODERN);
        TestMissingFace(bCharSet, FW_BOLD, FIXED_PITCH);
    }
}
