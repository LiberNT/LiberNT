/*
 * PROJECT:     LiberNT Win32 subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LiberNT-private SystemParametersInfo actions published by the theme engine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define SPI_LNT_FIRST           0x4C00
#define SPI_GETLNTMENUMETRICS   0x4C00
#define SPI_SETLNTMENUMETRICS   0x4C01
#define SPI_GETLNTSCROLLMETRICS 0x4C02
#define SPI_SETLNTSCROLLMETRICS 0x4C03
#define SPI_GETLNTMENUGLASS     0x4C04
#define SPI_SETLNTMENUGLASS     0x4C05
#define SPI_GETLNTWINDOWSHADOW  0x4C06
#define SPI_SETLNTWINDOWSHADOW  0x4C07
#define SPI_GETLNTMENUARROW     0x4C08
#define SPI_SETLNTMENUARROW     0x4C09
#define SPI_LNT_LAST            0x4CFF

#define LNT_MENU_METRIC_MAX     512
#define LNT_MENU_COLOR_SET      0x01000000u
#define LNT_MENU_COLOR(cr)      (LNT_MENU_COLOR_SET | ((ULONG)(cr) & 0x00FFFFFFu))

typedef struct _LNTMENUMETRICS
{
    UINT cbSize;
    INT iItemHeight;
    INT iItemPadding;
    INT iIconGap;
    INT iPadding;
    INT iSeparatorHeight;
    INT iMinWidth;
    INT iRadius;
    INT iItemRadius;
    /* How much of the text colour the highlighted item gets, of 255; 0 keeps the system's tint */
    INT iItemTint;
    /* LNT_MENU_COLOR() values; 0 keeps the system's colour */
    ULONG ulBorder;
    ULONG ulSeparator;
    ULONG ulShortcut;
    ULONG ulIcon;
} LNTMENUMETRICS, *PLNTMENUMETRICS;

#define LNT_SCROLL_THUMB_MAX    256

/* Kvantum scroll_arrows=false and scroll_min_extent, in px at 96 DPI: every field 0 keeps the system scroll bar */
typedef struct _LNTSCROLLMETRICS
{
    UINT cbSize;
    BOOL bNoArrows;
    INT iMinThumb;
} LNTSCROLLMETRICS, *PLNTSCROLLMETRICS;

#define LNT_GLASS_LEVELS        51
#define LNT_GLASS_GRID_COLUMNS  64
#define LNT_GLASS_GRID_ROWS     36
#define LNT_GLASS_LUMA_MAX      1000

typedef struct _LNTMENUGLASS
{
    UINT cbSize;
    ULONG ulGlass;
    COLORREF crKey;
    ULONG ulWindowLuma;
    RECT rcGrid;
    COLORREF crTint[LNT_GLASS_LEVELS];
    BYTE bAlpha[LNT_GLASS_LEVELS];
    BYTE bLuma[LNT_GLASS_GRID_ROWS][LNT_GLASS_GRID_COLUMNS];
} LNTMENUGLASS, *PLNTMENUGLASS;

#define LNT_SHADOW_LAYERS       2
#define LNT_SHADOW_OFFSET_MAX   64
#define LNT_SHADOW_BLUR_MAX     128

/* A CSS box-shadow layer "0 <iOffsetY>px <uBlur>px" in black at bAlpha, in px at 96 DPI */
typedef struct _LNTSHADOWLAYER
{
    INT iOffsetY;
    UINT uBlur;
    UINT uAlpha;
} LNTSHADOWLAYER, *PLNTSHADOWLAYER;

/* Every layer 0 keeps the system window shadow, unless bNone asks for windows without one */
typedef struct _LNTWINDOWSHADOW
{
    UINT cbSize;
    LNTSHADOWLAYER Active[LNT_SHADOW_LAYERS];
    LNTSHADOWLAYER Inactive[LNT_SHADOW_LAYERS];
    BOOL bNone;
} LNTWINDOWSHADOW, *PLNTWINDOWSHADOW;

#define LNT_MENU_ARROW_MAX      48

/* The theme's submenu arrow, premultiplied BGRA at iSize px square for the system DPI; iSize 0 keeps the system arrow */
typedef struct _LNTMENUARROW
{
    UINT cbSize;
    INT iSize;
    ULONG ulNormal[LNT_MENU_ARROW_MAX * LNT_MENU_ARROW_MAX];
    ULONG ulDisabled[LNT_MENU_ARROW_MAX * LNT_MENU_ARROW_MAX];
} LNTMENUARROW, *PLNTMENUARROW;
