/*
 * PROJECT:     LiberNT uxtheme
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Theme parts drawn by the Kvantum widget theme the user selected
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "uxthemep.h"

#include <winreg.h>
#include <libernt/lnttheme.h>

typedef HRESULT(WINAPI *PFN_OPEN_ACTIVE_WIDGETS)(HLNTWIDGETS *);
typedef VOID(WINAPI *PFN_CLOSE_WIDGETS)(HLNTWIDGETS);
typedef HRESULT(WINAPI *PFN_DRAW_WIDGET)(HLNTWIDGETS, HDC, const RECT *, PCWSTR, PCWSTR, DWORD, UINT);
typedef HRESULT(WINAPI *PFN_WIDGET_TEXT_COLOR)(HLNTWIDGETS, PCWSTR, PCWSTR, DWORD, COLORREF *);

typedef struct _WIDGET_STATE
{
    int StateId;
    PCWSTR State;
} WIDGET_STATE;

typedef struct _WIDGET_PART
{
    PCWSTR ClassName;
    int PartId;
    PCWSTR Section;
    const WIDGET_STATE *States;
    UINT StateCount;
} WIDGET_PART;

static const WIDGET_STATE PushButtonStates[] = {
    { PBS_NORMAL, L"normal" },     { PBS_HOT, L"focused" },      { PBS_PRESSED, L"pressed" },
    { PBS_DISABLED, L"disabled" }, { PBS_DEFAULTED, L"normal" },
};

static const WIDGET_PART WidgetParts[] = {
    { L"BUTTON", BP_PUSHBUTTON, L"PanelButtonCommand", PushButtonStates, ARRAYSIZE(PushButtonStates) },
};

static CRITICAL_SECTION WidgetLock;
static CRITICAL_SECTION_DEBUG WidgetLockDebug =
{
    0, 0, &WidgetLock,
    { &WidgetLockDebug.ProcessLocksList, &WidgetLockDebug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": WidgetLock") }
};
static CRITICAL_SECTION WidgetLock = { &WidgetLockDebug, -1, 0, 0, 0, 0 };
static BOOL WidgetsLoaded;
static HLNTWIDGETS Widgets;
static PFN_CLOSE_WIDGETS pCloseWidgets;
static PFN_DRAW_WIDGET pDrawWidget;
static PFN_WIDGET_TEXT_COLOR pWidgetTextColor;

static VOID
LoadWidgetsLocked(VOID)
{
    static HMODULE Engine;
    PFN_OPEN_ACTIVE_WIDGETS pOpenActiveWidgets;
    WCHAR Name[MAX_PATH];
    DWORD Size = sizeof(Name);

    WidgetsLoaded = TRUE;
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_WIDGETS, RRF_RT_REG_SZ, NULL, Name, &Size) !=
            ERROR_SUCCESS ||
        !Name[0])
    {
        return;
    }
    if (!Engine)
        Engine = LoadLibraryW(L"lnttheme.dll");
    if (!Engine)
        return;
    pOpenActiveWidgets = (PFN_OPEN_ACTIVE_WIDGETS)GetProcAddress(Engine, "LntThemeOpenActiveWidgets");
    pCloseWidgets = (PFN_CLOSE_WIDGETS)GetProcAddress(Engine, "LntThemeCloseWidgets");
    pDrawWidget = (PFN_DRAW_WIDGET)GetProcAddress(Engine, "LntThemeDrawWidget");
    pWidgetTextColor = (PFN_WIDGET_TEXT_COLOR)GetProcAddress(Engine, "LntThemeGetWidgetTextColor");
    if (!pOpenActiveWidgets || !pCloseWidgets || !pDrawWidget || !pWidgetTextColor ||
        pOpenActiveWidgets(&Widgets) != S_OK)
        Widgets = NULL;
}

VOID
UXTHEME_ReloadWidgets(VOID)
{
    EnterCriticalSection(&WidgetLock);
    if (Widgets && pCloseWidgets)
        pCloseWidgets(Widgets);
    Widgets = NULL;
    WidgetsLoaded = FALSE;
    LeaveCriticalSection(&WidgetLock);
}

static PCWSTR
FindWidgetState(const WIDGET_PART *Part, int StateId)
{
    for (UINT i = 0; i < Part->StateCount; i++)
    {
        if (Part->States[i].StateId == StateId)
            return Part->States[i].State;
    }
    return StateId ? NULL : L"normal";
}

static const WIDGET_PART *
FindWidgetPart(PTHEME_CLASS ThemeClass, int PartId)
{
    for (UINT i = 0; i < ARRAYSIZE(WidgetParts); i++)
    {
        if (WidgetParts[i].PartId == PartId && !lstrcmpiW(WidgetParts[i].ClassName, ThemeClass->szClassName))
            return &WidgetParts[i];
    }
    return NULL;
}

BOOL
UXTHEME_GetWidgetTextColor(PTHEME_CLASS ThemeClass, int PartId, int StateId, COLORREF *Color)
{
    const WIDGET_PART *Part = FindWidgetPart(ThemeClass, PartId);
    PCWSTR State;
    BOOL Found = FALSE;

    if (!Part || !(State = FindWidgetState(Part, StateId)))
        return FALSE;
    EnterCriticalSection(&WidgetLock);
    if (!WidgetsLoaded)
        LoadWidgetsLocked();
    if (Widgets)
        Found = pWidgetTextColor(Widgets, Part->Section, State, 0, Color) == S_OK;
    LeaveCriticalSection(&WidgetLock);
    return Found;
}

BOOL
UXTHEME_DrawWidgetBackground(PTHEME_CLASS ThemeClass, HDC Dc, int PartId, int StateId, const RECT *Rect)
{
    const WIDGET_PART *Part = FindWidgetPart(ThemeClass, PartId);
    PCWSTR State;
    BOOL Drawn = FALSE;

    if (!Part || !(State = FindWidgetState(Part, StateId)))
        return FALSE;
    EnterCriticalSection(&WidgetLock);
    if (!WidgetsLoaded)
        LoadWidgetsLocked();
    if (Widgets)
        Drawn = SUCCEEDED(pDrawWidget(Widgets, Dc, Rect, Part->Section, State, 0,
                                      ThemeClass->dpi ? ThemeClass->dpi : 96));
    LeaveCriticalSection(&WidgetLock);
    return Drawn;
}
