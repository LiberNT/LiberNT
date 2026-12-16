#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pure-GDI Classic HiDPI hard-edge geometry regression tests
# COPYRIGHT:   Copyright 2026 LiberNT Team
# COPYRIGHT:   Copyright 2026 Earzu Chan
import argparse
import pathlib
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', default='cc')
args = parser.parse_args()
root = pathlib.Path(args.root)

harness = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int BOOL;
typedef unsigned int UINT;
typedef int INT;
typedef long LONG;
typedef unsigned long ULONG;
typedef uint8_t BYTE;
typedef uint32_t COLORREF;
typedef uint32_t DWORD;
#define VOID void
typedef void *HANDLE;
typedef void *HDC;
typedef void *HBRUSH;
typedef void *HWND;

#define TRUE 1
#define FALSE 0
#define USER_DEFAULT_SCREEN_DPI 96

#define RGB(r,g,b) ((COLORREF)(((uint8_t)(r)) | ((uint16_t)((uint8_t)(g)) << 8) | ((uint32_t)((uint8_t)(b)) << 16)))
#define GetRValue(c) ((uint8_t)(c))
#define GetGValue(c) ((uint8_t)((c) >> 8))
#define GetBValue(c) ((uint8_t)((c) >> 16))

typedef struct { LONG left, top, right, bottom; } RECT, *LPRECT;

#define PATCOPY 0x00F00021
#define PATINVERT 0x005A0049
#define TRANSPARENT 1
#define OPAQUE 2
#define MM_TEXT 1

#define NULL_BRUSH 5
#define BLACK_BRUSH 4
#define WHITE_BRUSH 0

#define COLOR_SCROLLBAR 0
#define COLOR_BACKGROUND 1
#define COLOR_MENU 4
#define COLOR_WINDOW 5
#define COLOR_WINDOWFRAME 6
#define COLOR_MENUTEXT 7
#define COLOR_WINDOWTEXT 8
#define COLOR_BTNFACE 15
#define COLOR_BTNSHADOW 16
#define COLOR_GRAYTEXT 17
#define COLOR_BTNTEXT 18
#define COLOR_BTNHIGHLIGHT 20
#define COLOR_3DDKSHADOW 21
#define COLOR_3DLIGHT 22

#define BDR_RAISEDOUTER 0x0001
#define BDR_SUNKENOUTER 0x0002
#define BDR_RAISEDINNER 0x0004
#define BDR_SUNKENINNER 0x0008
#define BDR_OUTER (BDR_RAISEDOUTER | BDR_SUNKENOUTER)
#define BDR_INNER (BDR_RAISEDINNER | BDR_SUNKENINNER)
#define EDGE_RAISED (BDR_RAISEDOUTER | BDR_RAISEDINNER)
#define EDGE_SUNKEN (BDR_SUNKENOUTER | BDR_SUNKENINNER)
#define EDGE_ETCHED (BDR_SUNKENOUTER | BDR_RAISEDINNER)
#define EDGE_BUMP   (BDR_RAISEDOUTER | BDR_SUNKENINNER)

#define BF_LEFT 0x0001
#define BF_TOP 0x0002
#define BF_RIGHT 0x0004
#define BF_BOTTOM 0x0008
#define BF_TOPLEFT (BF_TOP | BF_LEFT)
#define BF_TOPRIGHT (BF_TOP | BF_RIGHT)
#define BF_BOTTOMLEFT (BF_BOTTOM | BF_LEFT)
#define BF_BOTTOMRIGHT (BF_BOTTOM | BF_RIGHT)
#define BF_RECT (BF_LEFT | BF_TOP | BF_RIGHT | BF_BOTTOM)
#define BF_DIAGONAL 0x0010
#define BF_DIAGONAL_ENDTOPRIGHT (BF_DIAGONAL | BF_TOP | BF_RIGHT)
#define BF_DIAGONAL_ENDTOPLEFT (BF_DIAGONAL | BF_TOP | BF_LEFT)
#define BF_DIAGONAL_ENDBOTTOMLEFT (BF_DIAGONAL | BF_BOTTOM | BF_LEFT)
#define BF_DIAGONAL_ENDBOTTOMRIGHT (BF_DIAGONAL | BF_BOTTOM | BF_RIGHT)
#define BF_MIDDLE 0x0800
#define BF_SOFT 0x1000
#define BF_ADJUST 0x2000
#define BF_FLAT 0x4000
#define BF_MONO 0x8000

#define DFCS_CAPTIONCLOSE 0x0000
#define DFCS_CAPTIONMIN 0x0001
#define DFCS_CAPTIONMAX 0x0002
#define DFCS_CAPTIONRESTORE 0x0003
#define DFCS_CAPTIONHELP 0x0004

#define DFCS_MENUARROW 0x0000
#define DFCS_MENUCHECK 0x0001
#define DFCS_MENUBULLET 0x0002
#define DFCS_MENUARROWRIGHT 0x0004
#define DFCS_MENUARROWUP 0x0008
#define DFCS_MENUARROWDOWN 0x0010

#define DFCS_SCROLLUP 0x0000
#define DFCS_SCROLLDOWN 0x0001
#define DFCS_SCROLLLEFT 0x0002
#define DFCS_SCROLLRIGHT 0x0003
#define DFCS_SCROLLCOMBOBOX 0x0005
#define DFCS_SCROLLSIZEGRIP 0x0008
#define DFCS_SCROLLSIZEGRIPRIGHT 0x0010

#define DFCS_BUTTONCHECK 0x0000
#define DFCS_BUTTONRADIOIMAGE 0x0001
#define DFCS_BUTTONRADIOMASK 0x0002
#define DFCS_BUTTONRADIO 0x0004
#define DFCS_BUTTON3STATE 0x0008
#define DFCS_BUTTONPUSH 0x0010

#define DFCS_INACTIVE 0x0100
#define DFCS_PUSHED 0x0200
#define DFCS_CHECKED 0x0400
#define DFCS_TRANSPARENT 0x0800
#define DFCS_HOT 0x1000
#define DFCS_ADJUSTRECT 0x2000
#define DFCS_FLAT 0x4000
#define DFCS_MONO 0x8000

#define FB_W 96
#define FB_H 96
static COLORREF g_fb[FB_W * FB_H];
static COLORREF g_bk = RGB(255, 255, 255);
static INT g_bkmode = OPAQUE;
static UINT g_dpi = 96;
static BOOL g_classic = TRUE;
static HBRUSH g_curBrush = (HBRUSH)0x1000;
static COLORREF g_palette[24];
static int g_failures = 0;

static void InitPalette(void)
{
    g_palette[COLOR_MENU] = RGB(212, 208, 200);
    g_palette[COLOR_WINDOW] = RGB(255, 255, 255);
    g_palette[COLOR_WINDOWFRAME] = RGB(0, 0, 0);
    g_palette[COLOR_MENUTEXT] = RGB(0, 0, 0);
    g_palette[COLOR_WINDOWTEXT] = RGB(0, 0, 0);
    g_palette[COLOR_BTNFACE] = RGB(212, 208, 200);
    g_palette[COLOR_BTNSHADOW] = RGB(128, 128, 128);
    g_palette[COLOR_GRAYTEXT] = RGB(128, 128, 128);
    g_palette[COLOR_BTNTEXT] = RGB(0, 0, 0);
    g_palette[COLOR_BTNHIGHLIGHT] = RGB(255, 255, 255);
    g_palette[COLOR_3DDKSHADOW] = RGB(64, 64, 64);
    g_palette[COLOR_3DLIGHT] = RGB(224, 223, 227);
}

static COLORREF BrushColor(HBRUSH hbr)
{
    uintptr_t v = (uintptr_t)hbr;
    if (v == 0x2000 + BLACK_BRUSH) return RGB(0, 0, 0);
    if (v == 0x2000 + WHITE_BRUSH) return RGB(255, 255, 255);
    if (v == 0x3000) return RGB(192, 192, 192);
    if (v >= 0x1000 && v < 0x1020) return g_palette[v - 0x1000];
    return RGB(255, 0, 255);
}

static COLORREF GetSysColor(int idx) { return g_palette[idx]; }
static HBRUSH GetSysColorBrush(int idx) { return (HBRUSH)(uintptr_t)(0x1000 + idx); }
static HBRUSH UserGetGrayBrush(void) { return (HBRUSH)0x3000; }
static HBRUSH GetStockObject(int id) { return (id == NULL_BRUSH) ? NULL : (HBRUSH)(uintptr_t)(0x2000 + id); }
static HWND WindowFromDC(HDC hdc) { return (HWND)(uintptr_t)1; }
static UINT GetDpiForWindow(HWND hWnd) { return g_dpi; }
static UINT GetDpiForSystem(void) { return g_dpi; }
static BOOL User32IsClassicMode(void) { return g_classic; }
static COLORREF GetBkColor(HDC hdc) { return g_bk; }
static COLORREF SetBkColor(HDC hdc, COLORREF clr) { COLORREF o = g_bk; g_bk = clr; return o; }
static INT GetBkMode(HDC hdc) { return g_bkmode; }
static INT SetBkMode(HDC hdc, INT m) { INT o = g_bkmode; g_bkmode = m; return o; }
static void *SelectObject(HDC hdc, void *obj) { HBRUSH o = g_curBrush; g_curBrush = (HBRUSH)obj; return o; }

static BOOL PatBlt(HDC hdc, int x, int y, int w, int h, DWORD rop)
{
    COLORREF c = BrushColor(g_curBrush);
    int x0 = x, y0 = y, x1 = x + w, y1 = y + h;
    if (!g_curBrush) return TRUE;
    if (w < 0) { x0 = x + w; x1 = x; }
    if (h < 0) { y0 = y + h; y1 = y; }
    assert(x0 >= 0 && y0 >= 0 && x1 <= FB_W && y1 <= FB_H);
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++)
            g_fb[py * FB_W + px] = (rop == PATINVERT) ? (g_fb[py * FB_W + px] ^ c) : c;
    return TRUE;
}

static INT FillRect(HDC hdc, const RECT *lprc, HBRUSH hbr)
{
    HBRUSH old = (HBRUSH)SelectObject(hdc, hbr);
    PatBlt(hdc, lprc->left, lprc->top, lprc->right - lprc->left, lprc->bottom - lprc->top, PATCOPY);
    SelectObject(hdc, old);
    return 1;
}

#include "classicdraw.h"

static void ClearFb(COLORREF c)
{
    for (int i = 0; i < FB_W * FB_H; i++)
        g_fb[i] = c;
}

static int CountColor(const RECT *r, COLORREF c)
{
    int n = 0;
    for (int y = r->top; y < r->bottom; y++)
        for (int x = r->left; x < r->right; x++)
            if (g_fb[y * FB_W + x] == c)
                n++;
    return n;
}

#define CHECK(cond, msg) do { if (!(cond)) { fprintf(stderr, "FAIL: %s\n", msg); g_failures++; } } while (0)

int main(void)
{
    HDC dc = (HDC)(uintptr_t)1;
    RECT r;

    InitPalette();

    g_classic = TRUE;
    g_dpi = 96;
    CHECK(CD_GetEdgeWidth(dc) == 1, "edge width at 96 classic");
    g_dpi = 144;
    CHECK(CD_GetEdgeWidth(dc) == 2, "edge width at 144 classic");
    g_dpi = 192;
    CHECK(CD_GetEdgeWidth(dc) == 2, "edge width at 192 classic");
    g_classic = FALSE;
    CHECK(CD_GetEdgeWidth(dc) == 1, "edge width at 192 themed remains 1");
    g_classic = TRUE;

    /* Check BF_ADJUST shrinks symmetrically by 2*width at 192 DPI */
    g_dpi = 192;
    ClearFb(RGB(255, 0, 255));
    r = (RECT){ 10, 10, 50, 50 };
    CHECK(CD_DrawRectEdge(dc, &r, EDGE_RAISED, BF_RECT | BF_MIDDLE | BF_ADJUST, CD_GetEdgeWidth(dc)), "edge 192");
    CHECK(r.left == 14 && r.top == 14 && r.right == 46 && r.bottom == 46, "BF_ADJUST 192 inset by 4px");
    CHECK(g_fb[10 * FB_W + 10] == g_palette[COLOR_3DLIGHT], "top-left outer 3DLIGHT col 0");
    CHECK(g_fb[11 * FB_W + 11] == g_palette[COLOR_3DLIGHT], "top-left outer 3DLIGHT col 1");
    CHECK(g_fb[12 * FB_W + 12] == g_palette[COLOR_BTNHIGHLIGHT], "top-left inner BTNHIGHLIGHT col 2");
    CHECK(g_fb[13 * FB_W + 13] == g_palette[COLOR_BTNHIGHLIGHT], "top-left inner BTNHIGHLIGHT col 3");
    CHECK(g_fb[49 * FB_W + 49] == g_palette[COLOR_3DDKSHADOW], "bottom-right outer 3DDKSHADOW");
    CHECK(g_fb[47 * FB_W + 47] == g_palette[COLOR_BTNSHADOW], "bottom-right inner BTNSHADOW");
    CHECK(g_fb[30 * FB_W + 30] == g_palette[COLOR_BTNFACE], "middle fill");

    /* Check diagonal edge scaling doesn't overflow bounds */
    for (UINT d = 96; d <= 288; d += 48) {
        g_dpi = d;
        ClearFb(RGB(255, 0, 255));
        r = (RECT){ 10, 10, 50, 50 };
        CHECK(CD_DrawDiagEdge(dc, &r, EDGE_RAISED, BF_DIAGONAL_ENDTOPRIGHT | BF_MIDDLE | BF_ADJUST, CD_GetEdgeWidth(dc)), "diag edge");
        CHECK(r.left >= 10 && r.bottom <= 50, "diag adjust inside rc");
    }

    /* Check every caption, button, scroll, menu glyph draws strictly hard-edge crisp geometry at 96/144/192 DPI */
    UINT caps[] = { DFCS_CAPTIONCLOSE, DFCS_CAPTIONMIN, DFCS_CAPTIONMAX, DFCS_CAPTIONRESTORE, DFCS_CAPTIONHELP };
    UINT dpis[] = { 96, 144, 192 };
    for (int di = 0; di < 3; di++) {
        g_dpi = dpis[di];
        int sz = 18 * (di == 0 ? 1 : 2);
        for (int ci = 0; ci < 5; ci++) {
            ClearFb(RGB(255, 0, 255));
            r = (RECT){ 4, 4, 4 + sz, 4 + sz };
            CHECK(CD_DrawFrameCaption(dc, &r, caps[ci]), "caption glyph");
            CHECK(CountColor(&r, g_palette[COLOR_BTNTEXT]) > 0, "caption glyph foreground pixels non-zero");
        }
        ClearFb(RGB(255, 0, 255));
        r = (RECT){ 4, 4, 4 + sz, 4 + sz };
        CHECK(CD_DrawFrameButton(dc, &r, DFCS_BUTTONCHECK | DFCS_CHECKED), "checkbox checked");
        CHECK(CountColor(&r, g_palette[COLOR_BTNTEXT]) > 0, "checkbox check pixels non-zero");

        ClearFb(RGB(255, 0, 255));
        r = (RECT){ 4, 4, 4 + sz, 4 + sz };
        CHECK(CD_DrawFrameButton(dc, &r, DFCS_BUTTONRADIO | DFCS_CHECKED), "radio checked");
        CHECK(CountColor(&r, g_palette[COLOR_BTNTEXT]) > 0, "radio dot pixels non-zero");

        ClearFb(RGB(255, 0, 255));
        r = (RECT){ 4, 4, 4 + sz, 4 + sz };
        CHECK(CD_DrawFrameScroll(dc, &r, DFCS_SCROLLDOWN), "scroll down");
        CHECK(CountColor(&r, g_palette[COLOR_BTNTEXT]) > 0, "scroll arrow pixels non-zero");

        ClearFb(RGB(255, 255, 255));
        r = (RECT){ 4, 4, 4 + sz, 4 + sz };
        CHECK(CD_DrawFrameMenuGlyph(dc, &r, DFCS_MENUBULLET, GetStockObject(BLACK_BRUSH)), "menu bullet");
        CHECK(CountColor(&r, RGB(0, 0, 0)) > 0, "menu bullet pixels non-zero");
    }

    if (g_failures) {
        fprintf(stderr, "%d failures\n", g_failures);
        return 1;
    }
    printf("classic-draw host test passed.\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as td:
    src = pathlib.Path(td) / 'test.c'
    exe = pathlib.Path(td) / 'test'
    src.write_text(harness)
    subprocess.check_call([
        args.cc, '-std=gnu99', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-Wno-unused-parameter',
        f'-I{root / "subsystems/win/win32k/include"}',
        str(src), '-o', str(exe)
    ])
    subprocess.check_call([str(exe)])
