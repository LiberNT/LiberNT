/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Width of the characters for a given lfWidth
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const WCHAR s_szChars[] = L"AWimn0.";

static HFONT SelectFace(HDC hdc, PCWSTR pszFace, LONG lfHeight, LONG lfWidth, HGDIOBJ *phOld)
{
    HFONT hFont = CreateFontW(lfHeight, lfWidth, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, pszFace);

    *phOld = SelectObject(hdc, hFont);
    return hFont;
}

static BOOL GetDesignWidths(HDC hdc, PCWSTR pszFace, INT *pWidths, LONG *plAverage)
{
    OUTLINETEXTMETRICW otm = { sizeof(otm) };
    WCHAR szSelected[LF_FACESIZE] = L"";
    BYTE ab[2] = { 0 };
    HGDIOBJ hOld;
    HFONT hFont;
    UINT i, cb, cOk = 0;

    hFont = SelectFace(hdc, pszFace, -16, 0, &hOld);
    cb = GetOutlineTextMetricsW(hdc, sizeof(otm), &otm);
    GetTextFaceW(hdc, _countof(szSelected), szSelected);
    SelectObject(hdc, hOld);
    DeleteObject(hFont);
    ok(cb != 0, "GetOutlineTextMetricsW failed\n");
    ok_wstr(szSelected, pszFace);
    if (!cb)
        return FALSE;

    hFont = SelectFace(hdc, pszFace, -(LONG)otm.otmEMSquare, 0, &hOld);
    for (i = 0; i < _countof(s_szChars) - 1; i++)
        cOk += !!GetCharWidth32W(hdc, s_szChars[i], s_szChars[i], &pWidths[i]);
    cb = GetFontData(hdc, '2/SO', 2, ab, sizeof(ab));
    SelectObject(hdc, hOld);
    DeleteObject(hFont);
    *plAverage = MAKEWORD(ab[1], ab[0]);
    ok(cOk == _countof(s_szChars) - 1, "GetCharWidth32W failed\n");
    ok(cb == sizeof(ab) && *plAverage > 0, "got %u bytes, average %ld\n", cb, *plAverage);
    return cOk == _countof(s_szChars) - 1 && cb == sizeof(ab) && *plAverage > 0;
}

static void TestWidths(HDC hdc, PCWSTR pszFace, LONG lfHeight, const INT *pDesign, LONG lAverage)
{
    static const MAT2 mat = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
    TEXTMETRICW tmNormal = { 0 }, tm;
    GLYPHMETRICS gm;
    HGDIOBJ hOld;
    HFONT hFont;
    LONG lfWidth;
    UINT i;

    hFont = SelectFace(hdc, pszFace, lfHeight, 0, &hOld);
    ok(GetTextMetricsW(hdc, &tmNormal), "GetTextMetricsW failed\n");
    SelectObject(hdc, hOld);
    DeleteObject(hFont);

    for (lfWidth = -4; lfWidth <= 20; lfWidth++)
    {
        LONG cx = abs(lfWidth);

        if (lfWidth == 0)
            continue;
        winetest_push_context("%ls height %ld width %ld", pszFace, lfHeight, lfWidth);
        hFont = SelectFace(hdc, pszFace, lfHeight, lfWidth, &hOld);
        ZeroMemory(&tm, sizeof(tm));
        ok(GetTextMetricsW(hdc, &tm), "GetTextMetricsW failed\n");
        ok_long(tm.tmAveCharWidth, cx);
        ok_long(tm.tmHeight, tmNormal.tmHeight);
        for (i = 0; i < _countof(s_szChars) - 1; i++)
        {
            LONG lScaled = MulDiv(pDesign[i] * cx, 1000, lAverage);
            INT iWidth = -1;

            if (abs(lScaled % 1000 - 500) < 30)
                continue;
            ok(GetCharWidth32W(hdc, s_szChars[i], s_szChars[i], &iWidth), "GetCharWidth32W failed\n");
            ok(iWidth == (lScaled + 500) / 1000, "'%lc' is %d wide, expected %ld.%03ld\n",
               s_szChars[i], iWidth, lScaled / 1000, lScaled % 1000);
        }
        ok(GetGlyphOutlineW(hdc, L'W', GGO_METRICS, &gm, 0, NULL, &mat) != GDI_ERROR, "GetGlyphOutlineW failed\n");
        ok((LONG)gm.gmBlackBoxX <= pDesign[1] * cx / lAverage + 2, "the box of 'W' is %u wide, the design %ld\n",
           gm.gmBlackBoxX, pDesign[1] * cx / lAverage);
        SelectObject(hdc, hOld);
        DeleteObject(hFont);
        winetest_pop_context();
    }
}

START_TEST(LogFontWidth)
{
    static const WCHAR szFace[] = L"ReactOSTestTahoma";
    static const LONG s_alHeights[] = { -12, -16, -40, 16, 24, 30 };
    HMODULE hModule = GetModuleHandleW(NULL);
    HRSRC hResource = FindResourceW(hModule, L"ReactOSTestTahoma.ttf", (LPCWSTR)RT_RCDATA);
    HDC hdc = CreateCompatibleDC(NULL);
    INT aDesign[_countof(s_szChars) - 1];
    HANDLE hFontResource = NULL;
    DWORD cFonts = 0;
    LONG lAverage;
    UINT i;

    ok(hdc != NULL && hResource != NULL, "no DC or font\n");
    if (hdc && hResource)
    {
        hFontResource = AddFontMemResourceEx(LockResource(LoadResource(hModule, hResource)),
                                             SizeofResource(hModule, hResource), NULL, &cFonts);
        ok(hFontResource != NULL, "AddFontMemResourceEx failed\n");
    }
    if (hFontResource && GetDesignWidths(hdc, szFace, aDesign, &lAverage))
    {
        for (i = 0; i < _countof(s_alHeights); i++)
            TestWidths(hdc, szFace, s_alHeights[i], aDesign, lAverage);
    }
    if (hFontResource)
        RemoveFontMemResourceEx(hFontResource);
    DeleteDC(hdc);
}
