/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the results and last errors of GDI calls with a handle that is no usable DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define UNCHANGED 0xbadbad
#define NO_EXTRA 0x80000000
#define A_HANDLE 0x10000

typedef struct _EXPECTED
{
    DWORD Result;
    DWORD Error;
} EXPECTED;

static HRGN s_hrgn;
static HDC s_hdc;
static HBITMAP s_hbm;
static RECT s_rc = { 0, 0, 5, 5 };
static POINT s_pt, s_apt[4] = { { 0, 0 }, { 4, 0 }, { 0, 4 }, { 4, 4 } };
static SIZE s_size;
static TEXTMETRICW s_tmw;
static TEXTMETRICA s_tma;
static GLYPHMETRICS s_gm;
static MAT2 s_mat = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
static XFORM s_xf = { 1, 0, 0, 1, 0, 0 };
static BITMAPINFO s_bmi = { { sizeof(BITMAPINFOHEADER), 1, 1, 1, 32, BI_RGB } };
static INT s_an[64];
static const char *s_apszKinds[] = { "NULL", "a region", "an unknown handle", "a deleted DC", "a metafile DC" };

static void Check(const char *Call, INT Kind, INT_PTR Result, DWORD Error, const EXPECTED *Expected)
{
    if (Expected->Result == A_HANDLE)
        ok(Result != 0, "%s with %s returned 0\n", Call, s_apszKinds[Kind]);
    else
        ok((DWORD)Result == Expected->Result, "%s with %s returned 0x%lx, expected 0x%lx\n",
           Call, s_apszKinds[Kind], (DWORD)Result, Expected->Result);
    ok(Error == Expected->Error, "%s with %s set error %lu, expected %lu\n",
       Call, s_apszKinds[Kind], Error, Expected->Error);
}

#define CHECK(Call, ...) \
    do \
    { \
        static const EXPECTED Expected[] = { __VA_ARGS__ }; \
        INT_PTR Result; \
        SetLastError(UNCHANGED); \
        Result = (INT_PTR)(Call); \
        Check(#Call, Kind, Result, GetLastError(), &Expected[Kind]); \
    } while (0)

static void Test_Calls(HDC hdc, INT Kind)
{
    CHECK(OffsetClipRgn(hdc, 0, 0),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(ExcludeClipRect(hdc, 0, 0, 1, 1),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(IntersectClipRect(hdc, 0, 0, 1, 1),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(SelectClipRgn(hdc, s_hrgn),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(ExtSelectClipRgn(hdc, s_hrgn, RGN_AND),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(GetClipBox(hdc, &s_rc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(GetClipRgn(hdc, s_hrgn),
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_HANDLE });
    CHECK(GetRandomRgn(hdc, s_hrgn, 1),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE });
    CHECK(PtVisible(hdc, 1, 1),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE });
    CHECK(RectVisible(hdc, &s_rc),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE });
    CHECK(SetMetaRgn(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(GetMetaRgn(hdc, s_hrgn),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE });
    CHECK(BitBlt(hdc, 0, 0, 1, 1, s_hdc, 0, 0, SRCCOPY),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(BitBlt(s_hdc, 0, 0, 1, 1, hdc, 0, 0, SRCCOPY),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(StretchBlt(s_hdc, 0, 0, 2, 2, hdc, 0, 0, 1, 1, SRCCOPY),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(MaskBlt(hdc, 0, 0, 1, 1, s_hdc, 0, 0, NULL, 0, 0, SRCCOPY),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(PlgBlt(hdc, s_apt, s_hdc, 0, 0, 1, 1, NULL, 0, 0),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(PatBlt(hdc, 0, 0, 1, 1, BLACKNESS),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(Rectangle(hdc, 0, 0, 5, 5),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(Ellipse(hdc, 0, 0, 5, 5),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(RoundRect(hdc, 0, 0, 5, 5, 1, 1),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(Arc(hdc, 0, 0, 5, 5, 0, 0, 5, 5),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(ArcTo(hdc, 0, 0, 5, 5, 0, 0, 5, 5),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(AngleArc(hdc, 5, 5, 3, 0, 90),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(Chord(hdc, 0, 0, 5, 5, 0, 0, 5, 5),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(Pie(hdc, 0, 0, 5, 5, 0, 0, 5, 5),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(Polygon(hdc, s_apt, 3),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(Polyline(hdc, s_apt, 3),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(PolylineTo(hdc, s_apt, 3),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(PolyBezier(hdc, s_apt, 4),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(PolyBezierTo(hdc, s_apt, 3),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(PolyDraw(hdc, s_apt, (const BYTE *)"\6\2", 2),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(LineTo(hdc, 1, 1),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(MoveToEx(hdc, 1, 1, &s_pt),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetCurrentPositionEx(hdc, &s_pt),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(SetPixel(hdc, 0, 0, 0),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(SetPixelV(hdc, 0, 0, 0),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(GetPixel(hdc, 0, 0),
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED });
    CHECK(FillRgn(hdc, s_hrgn, GetStockObject(WHITE_BRUSH)),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(FrameRgn(hdc, s_hrgn, GetStockObject(WHITE_BRUSH), 1, 1),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(PaintRgn(hdc, s_hrgn),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(InvertRgn(hdc, s_hrgn),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(FloodFill(hdc, 0, 0, 0),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(ExtFloodFill(hdc, 0, 0, 0, FLOODFILLSURFACE),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(GetTextMetricsW(hdc, &s_tmw),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(GetTextMetricsA(hdc, &s_tma),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(GetOutlineTextMetricsW(hdc, 0, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(GetTextExtentPoint32W(hdc, L"a", 1, &s_size),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(GetTextExtentPoint32A(hdc, "a", 1, &s_size),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(GetTextExtentExPointW(hdc, L"a", 1, 9, NULL, NULL, &s_size),
          { 0, UNCHANGED },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(GetTextFaceW(hdc, 0, NULL),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(GetTextCharset(hdc),
          { 1, ERROR_INVALID_HANDLE },
          { 1, ERROR_INVALID_HANDLE },
          { 1, ERROR_INVALID_HANDLE },
          { 1, ERROR_INVALID_HANDLE },
          { 1, ERROR_INVALID_HANDLE });
    CHECK(GetTextCharsetInfo(hdc, NULL, 0),
          { 1, ERROR_INVALID_HANDLE },
          { 1, ERROR_INVALID_HANDLE },
          { 1, ERROR_INVALID_HANDLE },
          { 1, ERROR_INVALID_HANDLE },
          { 1, ERROR_INVALID_HANDLE });
    CHECK(GetTextCharacterExtra(hdc),
          { NO_EXTRA, UNCHANGED },
          { NO_EXTRA, UNCHANGED },
          { NO_EXTRA, UNCHANGED },
          { NO_EXTRA, UNCHANGED },
          { NO_EXTRA, UNCHANGED });
    CHECK(SetTextCharacterExtra(hdc, 0),
          { NO_EXTRA, ERROR_INVALID_PARAMETER },
          { NO_EXTRA, ERROR_INVALID_PARAMETER },
          { NO_EXTRA, ERROR_INVALID_PARAMETER },
          { NO_EXTRA, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(SetTextJustification(hdc, 0, 0),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(SetMapperFlags(hdc, 0),
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER });
    CHECK(GetCharWidth32W(hdc, 'a', 'a', s_an),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(GetCharABCWidthsW(hdc, 'a', 'a', (LPABC)s_an),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(GetCharABCWidthsI(hdc, 3, 1, NULL, (LPABC)s_an),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(GetGlyphOutlineW(hdc, 'a', GGO_METRICS, &s_gm, 0, NULL, &s_mat),
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED });
    CHECK(GetGlyphIndicesW(hdc, L"a", 1, (LPWORD)s_an, 0),
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED });
    CHECK(GetFontData(hdc, 0, 0, NULL, 0),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE });
    CHECK(GetFontUnicodeRanges(hdc, NULL),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(GetFontLanguageInfo(hdc),
          { 0x8000, ERROR_INVALID_HANDLE },
          { 0x8000, ERROR_INVALID_HANDLE },
          { 0x8000, ERROR_INVALID_HANDLE },
          { 0x8000, ERROR_INVALID_HANDLE },
          { 0x8000, ERROR_INVALID_HANDLE });
    CHECK(GetKerningPairsW(hdc, 0, NULL),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SetTextColor(hdc, 0),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetTextColor(hdc),
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED });
    CHECK(SetBkColor(hdc, 0),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetBkColor(hdc),
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED });
    CHECK(SetBkMode(hdc, OPAQUE),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetBkMode(hdc),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SetROP2(hdc, R2_COPYPEN),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetROP2(hdc),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SetMapMode(hdc, MM_TEXT),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetMapMode(hdc),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(SetTextAlign(hdc, 0),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetTextAlign(hdc),
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED });
    CHECK(SetStretchBltMode(hdc, COLORONCOLOR),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetStretchBltMode(hdc),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SetPolyFillMode(hdc, ALTERNATE),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetPolyFillMode(hdc),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SetGraphicsMode(hdc, GM_COMPATIBLE),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(GetGraphicsMode(hdc),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SetArcDirection(hdc, AD_COUNTERCLOCKWISE),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(GetArcDirection(hdc),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SetLayout(hdc, 0),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetLayout(hdc),
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, UNCHANGED });
    CHECK(SetBrushOrgEx(hdc, 0, 0, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(GetBrushOrgEx(hdc, &s_pt),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(SetMiterLimit(hdc, 5, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(GetMiterLimit(hdc, (PFLOAT)s_an),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(SetDCBrushColor(hdc, 0),
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER });
    CHECK(GetDCBrushColor(hdc),
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER });
    CHECK(SetDCPenColor(hdc, 0),
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER });
    CHECK(GetDCPenColor(hdc),
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER });
    CHECK(SaveDC(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(RestoreDC(hdc, -1),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(CancelDC(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(GetDeviceCaps(hdc, HORZRES),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(GetCurrentObject(hdc, OBJ_PEN),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SelectObject(hdc, GetStockObject(WHITE_BRUSH)),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { A_HANDLE, UNCHANGED });
    CHECK(SelectObject(hdc, GetStockObject(SYSTEM_FONT)),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { A_HANDLE, UNCHANGED });
    CHECK(SelectObject(hdc, s_hbm),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(DeleteDC(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(CreateCompatibleBitmap(hdc, 1, 1),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(CreateDiscardableBitmap(hdc, 1, 1),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(CreateDIBitmap(hdc, (const BITMAPINFOHEADER *)&s_bmi, 0, NULL, NULL, 0),
          { A_HANDLE, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SetDIBits(hdc, s_hbm, 0, 1, s_an, &s_bmi, DIB_RGB_COLORS),
          { 1, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(GetDIBits(hdc, s_hbm, 0, 1, NULL, &s_bmi, DIB_RGB_COLORS),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(SetDIBitsToDevice(hdc, 0, 0, 1, 1, 0, 0, 0, 1, s_an, &s_bmi, DIB_RGB_COLORS),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(StretchDIBits(hdc, 0, 0, 1, 1, 0, 0, 1, 1, s_an, &s_bmi, DIB_RGB_COLORS, SRCCOPY),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(GetDIBColorTable(hdc, 0, 1, (RGBQUAD *)s_an),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(SetDIBColorTable(hdc, 0, 1, (const RGBQUAD *)s_an),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(GetDCOrgEx(hdc, &s_pt),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SetWindowOrgEx(hdc, 0, 0, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(GetWindowOrgEx(hdc, &s_pt),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(OffsetWindowOrgEx(hdc, 0, 0, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(SetWindowExtEx(hdc, 1, 1, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetWindowExtEx(hdc, &s_size),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(ScaleWindowExtEx(hdc, 1, 1, 1, 1, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(SetViewportOrgEx(hdc, 0, 0, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(GetViewportOrgEx(hdc, &s_pt),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(OffsetViewportOrgEx(hdc, 0, 0, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(SetViewportExtEx(hdc, 1, 1, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(GetViewportExtEx(hdc, &s_size),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(ScaleViewportExtEx(hdc, 1, 1, 1, 1, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 1, UNCHANGED });
    CHECK(DPtoLP(hdc, s_apt, 1),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(LPtoDP(hdc, s_apt, 1),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(SetWorldTransform(hdc, &s_xf),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(GetWorldTransform(hdc, &s_xf),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(ModifyWorldTransform(hdc, &s_xf, MWT_LEFTMULTIPLY),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(BeginPath(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(EndPath(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(CloseFigure(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(StrokePath(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(FillPath(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(StrokeAndFillPath(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(FlattenPath(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(WidenPath(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(AbortPath(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED });
    CHECK(PathToRegion(hdc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(SelectClipPath(hdc, RGN_COPY),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(GetPath(hdc, NULL, NULL, 0),
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER },
          { (DWORD)-1, ERROR_INVALID_PARAMETER });
    CHECK(SelectPalette(hdc, GetStockObject(DEFAULT_PALETTE), FALSE),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(RealizePalette(hdc),
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { (DWORD)-1, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(GetSystemPaletteUse(hdc),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(SetSystemPaletteUse(hdc, SYSPAL_STATIC),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(GetSystemPaletteEntries(hdc, 0, 0, NULL),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(GetNearestColor(hdc, 0),
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED },
          { (DWORD)-1, UNCHANGED });
    CHECK(UpdateColors(hdc),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(GetColorAdjustment(hdc, (LPCOLORADJUSTMENT)s_an),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE });
    CHECK(SetICMMode(hdc, ICM_OFF),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, UNCHANGED });
    CHECK(GetColorSpace(hdc),
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER },
          { 0, ERROR_INVALID_PARAMETER });
    CHECK(ExtEscape(hdc, QUERYESCSUPPORT, 4, (LPCSTR)s_an, 0, NULL),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(WindowFromDC(hdc),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(FillRect(hdc, &s_rc, GetStockObject(WHITE_BRUSH)),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(InvertRect(hdc, &s_rc),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 1, UNCHANGED });
    CHECK(DrawFocusRect(hdc, &s_rc),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
    CHECK(DrawEdge(hdc, &s_rc, EDGE_SUNKEN, BF_RECT),
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 0, ERROR_INVALID_HANDLE },
          { 1, UNCHANGED });
    CHECK(ScrollDC(hdc, 1, 1, NULL, NULL, NULL, NULL),
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED },
          { 0, UNCHANGED });
}

static void Test_CombineRgn(void)
{
    HRGN hrgnDst = CreateRectRgn(0, 0, 1, 1), hrgn2 = CreateRectRgn(3, 3, 19, 9), hrgnDead = CreateRectRgn(0, 0, 5, 5);
    static const struct { INT Dst, Src1, Src2, Mode; DWORD Error; } Tests[] =
    {
        { 0, 0, 0, 0, ERROR_INVALID_PARAMETER },
        { 1, 1, 1, 0, ERROR_INVALID_PARAMETER },
        { 1, 1, 1, 6, ERROR_INVALID_PARAMETER },
        { 0, 1, 1, RGN_AND, ERROR_INVALID_HANDLE },
        { 2, 1, 1, RGN_AND, ERROR_INVALID_HANDLE },
        { 1, 0, 1, RGN_AND, ERROR_INVALID_HANDLE },
        { 1, 2, 1, RGN_AND, ERROR_INVALID_HANDLE },
        { 1, 1, 0, RGN_AND, ERROR_INVALID_HANDLE },
        { 1, 1, 2, RGN_AND, ERROR_INVALID_HANDLE },
        { 1, 0, 0, RGN_COPY, ERROR_INVALID_HANDLE },
    };
    UINT i;

    DeleteObject(hrgnDead);
#define PICK(n, valid) ((n) == 0 ? NULL : (n) == 1 ? (valid) : hrgnDead)
    for (i = 0; i < _countof(Tests); i++)
    {
        SetLastError(UNCHANGED);
        ok(CombineRgn(PICK(Tests[i].Dst, hrgnDst), PICK(Tests[i].Src1, s_hrgn), PICK(Tests[i].Src2, hrgn2),
                      Tests[i].Mode) == ERROR, "Row %u succeeded\n", i);
        ok(GetLastError() == Tests[i].Error, "Row %u set error %lu, expected %lu\n", i, GetLastError(), Tests[i].Error);
    }
#undef PICK
    for (i = 0; i < 2; i++)
    {
        HRGN hrgn = i ? hrgnDead : NULL;

        SetLastError(UNCHANGED);
        ok_int(PtInRegion(hrgn, 1, 1), FALSE);
        ok_err(ERROR_INVALID_HANDLE);
        SetLastError(UNCHANGED);
        ok_int(GetRegionData(hrgn, 0, NULL), 0);
        ok_err(ERROR_INVALID_HANDLE);
    }
    DeleteObject(hrgnDst);
    DeleteObject(hrgn2);
}

START_TEST(BadDcHandles)
{
    HDC hdcDead, hdcMeta;

    s_hrgn = CreateRectRgn(0, 0, 9, 9);
    s_hdc = CreateCompatibleDC(NULL);
    s_hbm = CreateBitmap(4, 4, 1, 32, NULL);
    hdcDead = CreateCompatibleDC(NULL);
    hdcMeta = CreateMetaFileW(NULL);
    ok(s_hrgn && s_hdc && s_hbm && hdcDead && hdcMeta, "Setup failed\n");
    DeleteDC(hdcDead);

    Test_Calls(NULL, 0);
    Test_Calls((HDC)s_hrgn, 1);
    Test_Calls((HDC)(ULONG_PTR)0x12345, 2);
    Test_Calls(hdcDead, 3);
    Test_Calls(hdcMeta, 4);
    Test_CombineRgn();

    DeleteMetaFile(CloseMetaFile(hdcMeta));
    DeleteDC(s_hdc);
    DeleteObject(s_hbm);
    DeleteObject(s_hrgn);
}
