/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Width of the characters for a given lfWidth
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const WCHAR s_szChars[] = L"AWimn0.";

static HFONT SelectTurnedFace(HDC hdc, PCWSTR pszFace, LONG lfHeight, LONG lfWidth, LONG lfAngle, HGDIOBJ *phOld)
{
    HFONT hFont = CreateFontW(lfHeight, lfWidth, lfAngle, lfAngle, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, pszFace);

    *phOld = SelectObject(hdc, hFont);
    return hFont;
}

static HFONT SelectFace(HDC hdc, PCWSTR pszFace, LONG lfHeight, LONG lfWidth, HGDIOBJ *phOld)
{
    return SelectTurnedFace(hdc, pszFace, lfHeight, lfWidth, 0, phOld);
}

static BOOL GetDesignWidths(HDC hdc, PCWSTR pszFace, INT *pWidths, LONG *plAverage, LONG *plEm)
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
    *plEm = otm.otmEMSquare;
    *plAverage = MAKEWORD(ab[1], ab[0]);
    ok(cOk == _countof(s_szChars) - 1, "GetCharWidth32W failed\n");
    ok(cb == sizeof(ab) && *plAverage > 0, "got %u bytes, average %ld\n", cb, *plAverage);
    return cOk == _countof(s_szChars) - 1 && cb == sizeof(ab) && *plAverage > 0;
}

/* Windows rounds the pixels per em across to 1/32 */
static INT GetScaledWidth(INT iDesign, LONG cx, LONG lAverage, LONG lEm)
{
    return MulDiv(iDesign, MulDiv(cx * 32, lEm, lAverage), lEm * 32);
}

/* In text that runs up or down, Windows rounds the width itself, first to 1/16 */
static INT GetScaledHeight(INT iDesign, LONG cx, LONG lAverage)
{
    return (MulDiv(iDesign * 16, cx, lAverage) + 8) / 16;
}

static void TestTurnedWidths(HDC hdc, PCWSTR pszFace, LONG lfHeight, LONG lfWidth, const INT *pDesign,
                             LONG lAverage, LONG lEm)
{
    static const MAT2 mat = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
    LONG lfAngle;
    UINT i;

    for (lfAngle = 900; lfAngle < 3600; lfAngle += 900)
    {
        HGDIOBJ hOld;
        HFONT hFont = SelectTurnedFace(hdc, pszFace, lfHeight, lfWidth, lfAngle, &hOld);

        for (i = 0; i < _countof(s_szChars) - 1; i++)
        {
            INT iExpected = lfAngle == 1800 ? GetScaledWidth(pDesign[i], abs(lfWidth), lAverage, lEm) :
                                              GetScaledHeight(pDesign[i], abs(lfWidth), lAverage);
            GLYPHMETRICS gm = { 0 };
            INT iAlong, iAcross, iWidth = -1;

            if (GetGlyphOutlineW(hdc, s_szChars[i], GGO_METRICS, &gm, 0, NULL, &mat) == GDI_ERROR)
            {
                ok(FALSE, "GetGlyphOutlineW failed\n");
                continue;
            }
            iAlong = lfAngle == 1800 ? -gm.gmCellIncX : lfAngle == 900 ? -gm.gmCellIncY : gm.gmCellIncY;
            iAcross = lfAngle == 1800 ? gm.gmCellIncY : gm.gmCellIncX;
            ok(iAlong == iExpected && iAcross == 0, "'%lc' turned by %ld advances by %d,%d, expected %d\n",
               s_szChars[i], lfAngle / 10, gm.gmCellIncX, gm.gmCellIncY, iExpected);
            ok(GetCharWidth32W(hdc, s_szChars[i], s_szChars[i], &iWidth), "GetCharWidth32W failed\n");
            ok(iWidth == iExpected, "'%lc' turned by %ld is %d wide, expected %d\n", s_szChars[i], lfAngle / 10,
               iWidth, iExpected);
        }
        SelectObject(hdc, hOld);
        DeleteObject(hFont);
    }
}

static void TestWidths(HDC hdc, PCWSTR pszFace, LONG lfHeight, const INT *pDesign, LONG lAverage, LONG lEm)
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
            INT iExpected = GetScaledWidth(pDesign[i], cx, lAverage, lEm);
            INT iWidth = -1;

            ok(GetCharWidth32W(hdc, s_szChars[i], s_szChars[i], &iWidth), "GetCharWidth32W failed\n");
            ok(iWidth == iExpected, "'%lc' is %d wide, expected %d\n", s_szChars[i], iWidth, iExpected);
            if (GetGlyphOutlineW(hdc, s_szChars[i], GGO_METRICS, &gm, 0, NULL, &mat) == GDI_ERROR)
            {
                ok(FALSE, "GetGlyphOutlineW failed\n");
                continue;
            }
            ok(gm.gmCellIncX == iExpected && gm.gmCellIncY == 0, "'%lc' advances by %d,%d, expected %d\n",
               s_szChars[i], gm.gmCellIncX, gm.gmCellIncY, iExpected);
            if (s_szChars[i] == L'W')
                ok((LONG)gm.gmBlackBoxX <= iExpected + 2, "the box of 'W' is %u wide\n", gm.gmBlackBoxX);
        }
        SelectObject(hdc, hOld);
        DeleteObject(hFont);
        TestTurnedWidths(hdc, pszFace, lfHeight, lfWidth, pDesign, lAverage, lEm);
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
    LONG lAverage, lEm;
    UINT i;

    ok(hdc != NULL && hResource != NULL, "no DC or font\n");
    if (hdc && hResource)
    {
        hFontResource = AddFontMemResourceEx(LockResource(LoadResource(hModule, hResource)),
                                             SizeofResource(hModule, hResource), NULL, &cFonts);
        ok(hFontResource != NULL, "AddFontMemResourceEx failed\n");
    }
    if (hFontResource && GetDesignWidths(hdc, szFace, aDesign, &lAverage, &lEm))
    {
        ok_int(GetScaledWidth(aDesign[1], 16, lAverage, lEm), 32);
        ok_int(GetScaledWidth(aDesign[1], 17, lAverage, lEm), 34);
        ok_int(GetScaledWidth(aDesign[1], 18, lAverage, lEm), 37);
        ok_int(GetScaledHeight(aDesign[1], 17, lAverage), 35);
        for (i = 0; i < _countof(s_alHeights); i++)
            TestWidths(hdc, szFace, s_alHeights[i], aDesign, lAverage, lEm);
    }
    if (hFontResource)
        RemoveFontMemResourceEx(hFontResource);
    DeleteDC(hdc);
}
