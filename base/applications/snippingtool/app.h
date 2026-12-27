/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared application header (types, theme, controls, modules)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * REFERENCES:
 *   - ksnip:    https://github.com/ksnip/ksnip
 *   - snip4win: https://github.com/maussoft/snip4win
 *   - WSnip:    https://github.com/hjc4869/WSnip
 *   - Shortcuts: https://support.microsoft.com/en-us/windows/apps/use-snipping-tool-to-capture-screenshots
 */

#pragma once

#ifndef UNICODE
#error snippingtool must be compiled with UNICODE
#endif

#include <stdlib.h>
#include <stdarg.h>
#include <math.h>

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>

#include "resource.h"

/* ------------------------------------------------------------------ */
/*  Enums                                                              */
/* ------------------------------------------------------------------ */

typedef enum _SnipMode
{
    SNIP_MODE_RECT = 0,
    SNIP_MODE_FREEFORM = 1,
    SNIP_MODE_WINDOW = 2,
    SNIP_MODE_COUNT
} SnipMode;

typedef enum _EditTool
{
    TOOL_NONE = 0,
    TOOL_PEN = 1,
    TOOL_HIGHLIGHTER = 2,
    TOOL_ERASER = 3
} EditTool;

typedef enum _IconId
{
    IC_NONE = 0,
    IC_SCISSORS,
    IC_MODE_RECT,
    IC_MODE_FREEFORM,
    IC_MODE_WINDOW,
    IC_CLOCK,
    IC_PEN,
    IC_HIGHLIGHTER,
    IC_ERASER,
    IC_UNDO,
    IC_TRASH,
    IC_OPTIONS,
    IC_COPY,
    IC_SAVE,
    IC_CHEV_D,
    IC_CHECK,
    IC_CLOSE,
    IC_BACK,
    IC_COUNT
} IconId;

/* ------------------------------------------------------------------ */
/*  Theme & DPI scaling                                                */
/* ------------------------------------------------------------------ */

/* Standard Windows baseline DPI (100% display scaling = 96 dots per inch). */
#define DEFAULT_DPI 96

/*
 * Theme holds every color and font used by the Snipping Tool UI so light
 * and dark mode can swap cleanly without hard-coding colors in paint code.
 */
typedef struct _Theme
{
    BOOL     dark;              /* TRUE when system dark mode is active      */
    COLORREF material;          /* Shell backdrop base color (from DWM theme)*/
    INT      materialOpacity;   /* 0..255 opacity, or -1 if unavailable      */

    /* Window & surface backgrounds */
    COLORREF winBg;             /* Main frame, toolbar, and status bar fill  */
    COLORREF captionText;       /* Window caption text color                 */
    COLORREF cardBg;            /* Elevated card / popup / dialog surface    */
    COLORREF cardBorder;        /* 1px outline around cards and popups       */
    COLORREF listBg;            /* Canvas and Options page background        */
    COLORREF headerBg;          /* Header strip background                   */

    /* Interactive states */
    COLORREF hoverBg;           /* Subtle fill when hovering buttons/items   */
    COLORREF selBg;             /* Toggled/selected tool button fill         */

    /* Text hierarchy */
    COLORREF textMain;          /* Primary readable text and icons           */
    COLORREF textSec;           /* Secondary labels, hints, status bar text  */
    COLORREF textDis;           /* Disabled/unavailable controls             */

    /* Accent colors (primary "New" button, active indicators, sliders) */
    COLORREF accent;            /* Resting accent fill                       */
    COLORREF accentHover;       /* Hovered accent fill                       */
    COLORREF accentPressed;     /* Pressed accent fill                       */
    COLORREF accentText;        /* Foreground text/icon drawn on accent fill */

    /* Lines, inputs, and misc semantic colors */
    COLORREF divider;           /* Thin horizontal/vertical separator lines  */
    COLORREF inputBg;           /* Text boxes, preview wells, custom buttons */
    COLORREF inputBorder;       /* Outline for inputs and outline buttons    */
    COLORREF scrollThumb;       /* Resting scrollbar thumb                   */
    COLORREF scrollThumbHot;    /* Hovered scrollbar thumb                   */
    COLORREF closeHover;        /* Close-button hover highlight (red)        */
    COLORREF dangerText;        /* Destructive/error text                    */

    /* Fonts created for the current DPI (see theme.c for point sizes) */
    HFONT fCaption;             /* 9 pt  normal   - caption text             */
    HFONT fTitle;               /* 15 pt semibold - page/empty-state titles  */
    HFONT fBody;                /* 10 pt normal   - buttons, labels, menus   */
    HFONT fBodySemi;            /* 10 pt semibold - section headers, values  */
    HFONT fSmall;               /* 8 pt  normal   - status bar, helper hints */
    HFONT fSmallSemi;           /* 8 pt  semibold - capture size badges      */
    HFONT fMed;                 /* 12 pt normal   - medium body text         */
    HFONT fMedSemi;             /* 12 pt semibold - medium emphasis text     */
    HFONT fBig;                 /* 20 pt light    - large display text       */
} Theme;

extern Theme g_theme;

/*
 * Query Windows 11 / LiberNT runtime Light/Dark mode from:
 *   HKCU\SOFTWARE\Microsoft\Windows\CurrentVersion\Themes\Personalize
 * Checks AppsUseLightTheme first, then SystemUsesLightTheme, then falls back
 * to DwmSettingsReadColorScheme(). Returns TRUE for Dark mode, FALSE for Light.
 */
BOOL Theme_IsDarkMode(void);
/* Rebuild g_theme colors and fonts for the given dark/light mode and DPI. */
void Theme_Apply(BOOL dark, int dpi);
/* Delete all HFONT objects owned by g_theme on shutdown or before reload. */
void Theme_Free(void);
/*
 * Scale a logical pixel measurement designed at 96 DPI (100%) to the active
 * monitor DPI. For example, DpiScale(16) returns 16 at 100%, 20 at 125%,
 * and 24 at 150%. Always use DpiScale() for layout sizes and padding.
 */
int  DpiScale(int px);

/* ------------------------------------------------------------------ */
/*  Settings & App state                                               */
/* ------------------------------------------------------------------ */

typedef struct _Settings
{
    DWORD           mode;            /* Active SnipMode (Rect/Freeform/Window) */
    DWORD           delaySec;        /* Capture delay in seconds (0..60)       */
    DWORD           customDelaySec;  /* Last custom value entered (0..60)      */
    COLORREF        penColor;        /* Active pen stroke color (RGB)          */
    DWORD           penThickness;    /* Pen width in image pixels (1..24)      */
    COLORREF        hlColor;         /* Active highlighter color (RGB)         */
    DWORD           hlThickness;     /* Highlighter width in pixels (6..48)    */
    DWORD           eraserSize;      /* Eraser diameter in pixels (8..64)      */
    WINDOWPLACEMENT wp;              /* Saved window position (length==0 unset)*/
} Settings;

typedef struct _AppState
{
    HINSTANCE hInst;
    HWND      hFrame;
    HWND      hCanvas;
    HWND      hOptions;
    int       dpi;                   /* Current horizontal DPI (LOGPIXELSX)    */
    BOOL      active;                /* TRUE when main window is active        */
    BOOL      optionsOpen;           /* TRUE when Options page replaces canvas */
    EditTool  tool;                  /* Active markup tool in edit mode        */
    Settings  st;
    WCHAR     status[160];           /* Text currently shown in the status bar */
    BOOL      statusTemp;            /* TRUE while a 3-sec toast is displayed  */
} AppState;

extern AppState g_app;

void Settings_Load(void);
void Settings_Save(void);
void App_ApplyTheme(void);
void App_SetStatus(const WCHAR *text, BOOL temporary);
void App_UpdateToolbar(void);
void App_StartCapture(void);
void App_CaptureFullScreenToClipboard(void);
void App_ToggleOptions(BOOL open);
void App_SetTool(EditTool tool);
const WCHAR *Mode_Label(SnipMode mode);
const WCHAR *Mode_FullName(SnipMode mode);
IconId Mode_Icon(SnipMode mode);

/* ------------------------------------------------------------------ */
/*  Rendering helpers (render.c)                                       */
/* ------------------------------------------------------------------ */

typedef struct _BufPaint
{
    HDC     target;
    HDC     dc;
    HBITMAP bmp;
    HBITMAP bmpOld;
    RECT    rc;
} BufPaint;

HDC      BufPaint_Begin(BufPaint *bp, HDC hdcTarget, const RECT *rcPaint);
void     BufPaint_End(BufPaint *bp);
ARGB     GP_ARGB(COLORREF c, BYTE a);
COLORREF Blend(COLORREF a, COLORREF b, int pctB);
void     FillRect32(HDC dc, const RECT *r, COLORREF c);
void     FillRoundRect(HDC dc, const RECT *r, COLORREF fill, COLORREF border, int radius);
void     DrawTextClip(HDC dc, const WCHAR *txt, const RECT *r, HFONT f, COLORREF c, UINT dtFlags);
void     DrawVLine(HDC dc, int x, int y0, int y1, COLORREF c);
void     DrawHLine(HDC dc, int y, int x0, int x1, COLORREF c);

/* ------------------------------------------------------------------ */
/*  Papirus multi-resolution .ico resources (icons.c)                  */
/* ------------------------------------------------------------------ */

void DrawGlyph(HDC dc, const RECT *r, IconId icon, COLORREF c);
void Icons_Free(void);

/* ------------------------------------------------------------------ */
/*  Button strip (controls.c)                                          */
/* ------------------------------------------------------------------ */

#define BS_SUBTLE     0
#define BS_ACCENT     1
#define BS_OUTLINE    2
#define BS_ICONONLY   3
#define BS_SEPARATOR  4

#define MAX_STRIP_BTNS 16

typedef struct _UiBtn
{
    int      id;
    WCHAR    text[48];
    IconId   icon;
    UINT     style;
    BOOL     enabled;
    BOOL     checked;
    BOOL     dropdown;
    BOOL     hasSwatch;
    COLORREF swatchColor;
    RECT     r;
} UiBtn;

typedef struct _BtnStrip
{
    UiBtn b[MAX_STRIP_BTNS];
    int   n;
    int   hot;
    int   pressed;
    HWND  hwnd;
    RECT  clip;
    BOOL  clipped;
} BtnStrip;

void   BtnStrip_Init(BtnStrip *s, HWND hwnd);
void   BtnStrip_Clear(BtnStrip *s);
UiBtn *BtnStrip_Add(BtnStrip *s, int id, const WCHAR *text, IconId icon, UINT style, BOOL enabled);
void   BtnStrip_AddSeparator(BtnStrip *s);
void   BtnStrip_SetEnabled(BtnStrip *s, int id, BOOL en);
void   BtnStrip_SetChecked(BtnStrip *s, int id, BOOL checked);
void   BtnStrip_SetText(BtnStrip *s, int id, const WCHAR *text, IconId icon);
void   BtnStrip_SetSwatch(BtnStrip *s, int id, COLORREF color);
BOOL   BtnStrip_GetRect(const BtnStrip *s, int id, RECT *out);
void   BtnStrip_ClipTo(BtnStrip *s, const RECT *area);
int    BtnStrip_LayoutLeft(BtnStrip *s, const RECT *area, int gap);
int    BtnStrip_LayoutRight(BtnStrip *s, const RECT *area, int gap);
void   BtnStrip_Paint(const BtnStrip *s, HDC dc);
int    BtnStrip_OnMouse(BtnStrip *s, UINT msg, POINT pt);
void   BtnStrip_ClearHot(BtnStrip *s);
int    BtnStrip_HitTest(const BtnStrip *s, POINT pt);

/* ------------------------------------------------------------------ */
/*  Fluent popup menu (menu.c)                                         */
/* ------------------------------------------------------------------ */

#define MIF_SEP      1
#define MIF_CHECKED  2
#define MIF_RADIO    4
#define MIF_DISABLED 8
#define MIF_DEFAULT  16

typedef struct _MItem
{
    UINT         id;
    const WCHAR *text;
    UINT         flags;
    IconId       icon;
} MItem;

UINT Menu_Show(HWND owner, POINT screenPt, const MItem *items, int n);
UINT Menu_ShowBelow(HWND owner, const RECT *anchorClient, const MItem *items, int n);

/* ------------------------------------------------------------------ */
/*  Fluent dialogs (dialogs.c)                                         */
/* ------------------------------------------------------------------ */

BOOL Dialog_CustomDelay(HWND owner, int *delaySec);

/* ------------------------------------------------------------------ */
/*  Screen capture overlay (capture.c)                                 */
/* ------------------------------------------------------------------ */

GpBitmap *Capture_Begin(HWND hOwner, SnipMode mode);
GpBitmap *Capture_FullScreen(void);

/* ------------------------------------------------------------------ */
/*  Edit canvas (canvas.c)                                             */
/* ------------------------------------------------------------------ */

BOOL Canvas_Register(void);
HWND Canvas_Create(HWND parent);
void Canvas_Shutdown(void);
void Canvas_SetImage(GpBitmap *bmp);
BOOL Canvas_HasImage(void);
BOOL Canvas_GetImageSize(int *w, int *h);
BOOL Canvas_CanUndo(void);
void Canvas_Undo(void);
void Canvas_ClearAnnotations(void);
BOOL Canvas_CopyToClipboard(HWND owner);
BOOL Canvas_SaveToFile(HWND owner);
void Canvas_OnThemeChanged(void);

/* ------------------------------------------------------------------ */
/*  Options page (options.c)                                           */
/* ------------------------------------------------------------------ */

BOOL Options_Register(void);
HWND Options_Create(HWND parent);
void Options_OnThemeChanged(void);
