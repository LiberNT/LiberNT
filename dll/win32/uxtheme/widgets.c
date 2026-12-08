/*
 * PROJECT:     LiberNT uxtheme
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Theme parts drawn by the KDE widget style the user selected
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "uxthemep.h"

#include <winreg.h>
#include <libernt/lnttheme.h>

typedef HRESULT(WINAPI *PFN_OPEN_WIDGET_STYLE)(HLNTWIDGETSTYLE *);
typedef VOID(WINAPI *PFN_CLOSE_WIDGET_STYLE)(HLNTWIDGETSTYLE);
typedef HRESULT(WINAPI *PFN_DRAW_WIDGET_PART)(HLNTWIDGETSTYLE, HDC, const LNT_MSSTYLES_PART *, const RECT *,
                                              const RECT *);
typedef HRESULT(WINAPI *PFN_WIDGET_PART_COLOR)(HLNTWIDGETSTYLE, const LNT_MSSTYLES_PART *, INT, COLORREF *);
typedef HRESULT(WINAPI *PFN_WIDGET_PART_SIZE)(HLNTWIDGETSTYLE, const LNT_MSSTYLES_PART *, INT, SIZE *);
typedef HRESULT(WINAPI *PFN_WIDGET_PART_TRANSPARENT)(HLNTWIDGETSTYLE, const LNT_MSSTYLES_PART *);
typedef HRESULT(WINAPI *PFN_LOAD_ACTIVE_SCHEME)(HLNTCOLORS *);
typedef HRESULT(WINAPI *PFN_SCHEME_SYSCOLORS)(HLNTCOLORS, COLORREF *, UINT);
typedef VOID(WINAPI *PFN_CLOSE_SCHEME)(HLNTCOLORS);

static CRITICAL_SECTION WidgetLock;
static CRITICAL_SECTION_DEBUG WidgetLockDebug =
{
    0, 0, &WidgetLock,
    { &WidgetLockDebug.ProcessLocksList, &WidgetLockDebug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": WidgetLock") }
};
static CRITICAL_SECTION WidgetLock = { &WidgetLockDebug, -1, 0, 0, 0, 0 };
static BOOL WidgetsLoaded;
static HLNTWIDGETSTYLE WidgetStyle;
static HKEY SelectionKey;
static HANDLE SelectionChanged;
static ULONG WidgetGeneration;
static PFN_CLOSE_WIDGET_STYLE pCloseWidgetStyle;
static PFN_DRAW_WIDGET_PART pDrawWidgetPart;
static PFN_WIDGET_PART_COLOR pWidgetPartColor;
static PFN_WIDGET_PART_SIZE pWidgetPartSize;
static HRESULT (WINAPI *pWidgetCaptionMetrics)(HLNTWIDGETSTYLE, const LOGFONTW *, UINT, PLNT_CAPTION_METRICS);
static PFN_WIDGET_PART_TRANSPARENT pWidgetPartTransparent;

static BOOL
SelectionSet(PCWSTR Value)
{
    WCHAR Name[MAX_PATH];
    DWORD Size = sizeof(Name);

    return RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, Value, RRF_RT_REG_SZ, NULL, Name, &Size) == ERROR_SUCCESS &&
           Name[0];
}

static VOID
WatchSelectionLocked(VOID)
{
    if (!SelectionChanged)
        SelectionChanged = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!SelectionKey &&
        RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_NOTIFY | KEY_QUERY_VALUE, NULL,
                        &SelectionKey, NULL) != ERROR_SUCCESS)
        SelectionKey = NULL;
    if (!SelectionKey || !SelectionChanged)
        return;
    ResetEvent(SelectionChanged);
    RegNotifyChangeKeyValue(SelectionKey, FALSE, REG_NOTIFY_CHANGE_LAST_SET, SelectionChanged, TRUE);
}

static VOID
LoadWidgetsLocked(VOID)
{
    PFN_OPEN_WIDGET_STYLE pOpenWidgetStyle;
    HMODULE Engine;

    WatchSelectionLocked();
    WidgetsLoaded = TRUE;
    if (!SelectionSet(LNT_THEME_VALUE_WIDGETS) && !SelectionSet(LNT_THEME_VALUE_WIDGETSTYLE))
        return;
    Engine = UXTHEME_ThemeEngine();
    if (!Engine)
        return;
    pOpenWidgetStyle = (PFN_OPEN_WIDGET_STYLE)GetProcAddress(Engine, "LntThemeOpenActiveWidgetStyle");
    pCloseWidgetStyle = (PFN_CLOSE_WIDGET_STYLE)GetProcAddress(Engine, "LntThemeCloseWidgetStyle");
    pDrawWidgetPart = (PFN_DRAW_WIDGET_PART)GetProcAddress(Engine, "LntThemeDrawWidgetPart");
    pWidgetPartColor = (PFN_WIDGET_PART_COLOR)GetProcAddress(Engine, "LntThemeGetWidgetPartColor");
    pWidgetPartSize = (PFN_WIDGET_PART_SIZE)GetProcAddress(Engine, "LntThemeGetWidgetPartSize");
    pWidgetCaptionMetrics = (HRESULT (WINAPI *)(HLNTWIDGETSTYLE, const LOGFONTW *, UINT, PLNT_CAPTION_METRICS))
        GetProcAddress(Engine, "LntThemeGetWidgetCaptionMetrics");
    pWidgetPartTransparent = (PFN_WIDGET_PART_TRANSPARENT)GetProcAddress(Engine, "LntThemeIsWidgetPartTransparent");
    if (!pOpenWidgetStyle || !pCloseWidgetStyle || !pDrawWidgetPart || !pWidgetPartColor || !pWidgetPartSize ||
        !pWidgetPartTransparent ||
        pOpenWidgetStyle(&WidgetStyle) != S_OK)
        WidgetStyle = NULL;
}

static VOID
RefreshWidgetsLocked(VOID)
{
    if (WidgetsLoaded && SelectionChanged && WaitForSingleObject(SelectionChanged, 0) == WAIT_OBJECT_0)
    {
        if (WidgetStyle)
            pCloseWidgetStyle(WidgetStyle);
        WidgetStyle = NULL;
        WidgetsLoaded = FALSE;
        WidgetGeneration++;
    }
    if (!WidgetsLoaded)
        LoadWidgetsLocked();
}

static HLNTWIDGETSTYLE
AcquireWidgetStyle(VOID)
{
    EnterCriticalSection(&WidgetLock);
    RefreshWidgetsLocked();
    if (!WidgetStyle)
        LeaveCriticalSection(&WidgetLock);
    return WidgetStyle;
}

BOOL WINAPI
ThemeDwmGetFrameOutline(BOOL Active, COLORREF *Color)
{
    LNT_MSSTYLES_PART Part = { NULL, L"WINDOW", NULL, NULL, WP_FRAMELEFT, Active ? FS_ACTIVE : FS_INACTIVE, 0 };
    HLNTWIDGETSTYLE Style;
    BOOL Found;

    if (!Color || !(Style = AcquireWidgetStyle()))
        return FALSE;
    Found = pWidgetPartColor(Style, &Part, TMT_BORDERCOLOR, Color) == S_OK;
    LeaveCriticalSection(&WidgetLock);
    return Found;
}

ULONG WINAPI
ThemeDwmCaptionButtonGeneration(VOID)
{
    ULONG Generation;

    EnterCriticalSection(&WidgetLock);
    RefreshWidgetsLocked();
    Generation = WidgetGeneration;
    LeaveCriticalSection(&WidgetLock);
    return Generation;
}

static BOOL
WidgetPart(PTHEME_CLASS ThemeClass, int PartId, int StateId, LNT_MSSTYLES_PART *Part)
{
    if (!UXTHEME_EnginePart(ThemeClass, PartId, 0, Part))
        return FALSE;
    Part->StateId = StateId;
    return TRUE;
}

VOID
UXTHEME_ReloadWidgets(VOID)
{
    EnterCriticalSection(&WidgetLock);
    if (WidgetStyle)
        pCloseWidgetStyle(WidgetStyle);
    WidgetStyle = NULL;
    WidgetsLoaded = FALSE;
    WidgetGeneration++;
    LeaveCriticalSection(&WidgetLock);
}

BOOL
UXTHEME_GetWidgetTextColor(PTHEME_CLASS ThemeClass, int PartId, int StateId, COLORREF *Color)
{
    LNT_MSSTYLES_PART Part;
    HLNTWIDGETSTYLE Style;
    BOOL Found;

    if (!WidgetPart(ThemeClass, PartId, StateId, &Part) || !(Style = AcquireWidgetStyle()))
        return FALSE;
    Found = pWidgetPartColor(Style, &Part, TMT_TEXTCOLOR, Color) == S_OK;
    LeaveCriticalSection(&WidgetLock);
    return Found;
}

BOOL
UXTHEME_GetWidgetPartSize(PTHEME_CLASS ThemeClass, int PartId, int StateId, THEMESIZE ThemeSize, SIZE *Size)
{
    LNT_MSSTYLES_PART Part;
    HLNTWIDGETSTYLE Style;
    BOOL Found;

    if (!WidgetPart(ThemeClass, PartId, StateId, &Part) || !(Style = AcquireWidgetStyle()))
        return FALSE;
    Found = pWidgetPartSize(Style, &Part, ThemeSize, Size) == S_OK;
    LeaveCriticalSection(&WidgetLock);
    return Found;
}

BOOL
UXTHEME_GetWidgetCaptionMetrics(UINT Dpi, PLNT_CAPTION_METRICS Metrics)
{
    NONCLIENTMETRICSW NonClient = { sizeof(NonClient) };
    HLNTWIDGETSTYLE Style;
    HDC Screen;
    INT SystemDpi;
    BOOL Found;

    if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(NonClient), &NonClient, 0))
        return FALSE;
    Screen = GetDC(NULL);
    SystemDpi = Screen ? GetDeviceCaps(Screen, LOGPIXELSY) : 96;
    if (Screen)
        ReleaseDC(NULL, Screen);
    NonClient.lfCaptionFont.lfHeight = MulDiv(NonClient.lfCaptionFont.lfHeight, 96, SystemDpi ? SystemDpi : 96);
    if (!(Style = AcquireWidgetStyle()))
        return FALSE;
    Found = pWidgetCaptionMetrics && pWidgetCaptionMetrics(Style, &NonClient.lfCaptionFont, Dpi, Metrics) == S_OK;
    LeaveCriticalSection(&WidgetLock);
    return Found;
}

BOOL
UXTHEME_IsWidgetPartTransparent(PTHEME_CLASS ThemeClass, int PartId, int StateId, BOOL *Transparent)
{
    LNT_MSSTYLES_PART Part;
    HLNTWIDGETSTYLE Style;
    HRESULT Result;

    if (!WidgetPart(ThemeClass, PartId, StateId, &Part) || !(Style = AcquireWidgetStyle()))
        return FALSE;
    Result = pWidgetPartTransparent(Style, &Part);
    LeaveCriticalSection(&WidgetLock);
    if (Result != S_OK && Result != S_FALSE)
        return FALSE;
    *Transparent = Result == S_OK;
    return TRUE;
}

BOOL
UXTHEME_DrawWidgetBackground(PTHEME_CLASS ThemeClass, HDC Dc, int PartId, int StateId, const RECT *Rect)
{
    LNT_MSSTYLES_PART Part;
    HLNTWIDGETSTYLE Style;
    BOOL Drawn;

    if (!WidgetPart(ThemeClass, PartId, StateId, &Part) || !(Style = AcquireWidgetStyle()))
        return FALSE;
    Drawn = pDrawWidgetPart(Style, Dc, &Part, Rect, NULL) == S_OK;
    LeaveCriticalSection(&WidgetLock);
    return Drawn;
}

VOID
UXTHEME_ApplySchemeColors(VOID)
{
    PFN_LOAD_ACTIVE_SCHEME pLoadActiveScheme;
    PFN_SCHEME_SYSCOLORS pSchemeSysColors;
    PFN_CLOSE_SCHEME pCloseScheme;
    COLORREF Colors[COLOR_MENUBAR + 1];
    INT Elements[COLOR_MENUBAR + 1];
    HLNTCOLORS Scheme = NULL;
    HMODULE Engine;

    if (!SelectionSet(LNT_THEME_VALUE_COLORS) || !(Engine = UXTHEME_ThemeEngine()))
        return;
    pLoadActiveScheme = (PFN_LOAD_ACTIVE_SCHEME)GetProcAddress(Engine, "LntThemeLoadActiveColorScheme");
    pSchemeSysColors = (PFN_SCHEME_SYSCOLORS)GetProcAddress(Engine, "LntThemeGetSysColors");
    pCloseScheme = (PFN_CLOSE_SCHEME)GetProcAddress(Engine, "LntThemeCloseColorScheme");
    if (!pLoadActiveScheme || !pSchemeSysColors || !pCloseScheme || pLoadActiveScheme(&Scheme) != S_OK)
        return;
    if (pSchemeSysColors(Scheme, Colors, ARRAYSIZE(Colors)) == S_OK)
    {
        for (INT i = 0; i < ARRAYSIZE(Elements); i++)
            Elements[i] = i;
        SetSysColors(ARRAYSIZE(Elements), Elements, Colors);
    }
    pCloseScheme(Scheme);
}

BOOL
UXTHEME_WidgetStyleDrawsFrames(VOID)
{
    LNT_MSSTYLES_PART Part = { NULL, L"WINDOW", NULL, NULL, WP_CAPTION, CS_ACTIVE, 0 };
    HLNTWIDGETSTYLE Style;
    HRESULT Result;

    if (!(Style = AcquireWidgetStyle()))
        return FALSE;
    Result = pWidgetPartTransparent(Style, &Part);
    LeaveCriticalSection(&WidgetLock);
    return Result == S_OK || Result == S_FALSE;
}
