/*
 * PROJECT:     LiberNT System Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The display arrangement picture of the Display page
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#include "arrange.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ARRANGE_CONTROL_CLASS L"LiberNTDisplayArrangement"

#define ACM_SETLAYOUT     (WM_USER + 1)
#define ACM_GETLAYOUT     (WM_USER + 2)
#define ACM_SETSTYLE      (WM_USER + 3)
#define ACM_GETCOUNT      (WM_USER + 4)
#define ACM_GETNUMBER     (WM_USER + 5)
#define ACM_GETTILECENTER (WM_USER + 6)
#define ACM_ISDRAGGING    (WM_USER + 7)
#define ACM_GETSELECTED   (WM_USER + 8)

#define ACN_SELECT   0x0401
#define ACN_MOVED    0x0402
#define ACN_DRAGDONE 0x0403

typedef struct _ARRANGE_LAYOUT
{
    ULONG Count;
    ULONG Main;
    LONG Selected;
    UINT Numbers[ARRANGE_MAX_DISPLAYS];
    RECTL Rects[ARRANGE_MAX_DISPLAYS];
} ARRANGE_LAYOUT;

typedef struct _ARRANGE_STYLE
{
    COLORREF Background;
    COLORREF Tile;
    COLORREF TileText;
    COLORREF Border;
    COLORREF Selected;
    COLORREF SelectedText;
    COLORREF Accent;
    HFONT Font;
    UINT Dpi;
} ARRANGE_STYLE;

BOOL
ArrangeControlRegister(HINSTANCE Instance);

#ifdef __cplusplus
}
#endif
