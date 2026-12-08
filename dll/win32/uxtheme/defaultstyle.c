/*
 * PROJECT:     LiberNT uxtheme
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Theme parts of the LiberNT default visual styles drawn by the theme engine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "uxthemep.h"

#include <winreg.h>
#include <libernt/lnttheme.h>

typedef HRESULT(WINAPI *PFN_OPEN_MSSTYLES)(PCWSTR, PCWSTR, PCWSTR, HLNTMSSTYLES *);
typedef VOID(WINAPI *PFN_CLOSE_MSSTYLES)(HLNTMSSTYLES);
typedef HRESULT(WINAPI *PFN_DRAW_MSSTYLES)(HLNTMSSTYLES, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *,
                                           DWORD);

static CRITICAL_SECTION StyleLock;
static CRITICAL_SECTION_DEBUG StyleLockDebug =
{
    0, 0, &StyleLock,
    { &StyleLockDebug.ProcessLocksList, &StyleLockDebug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": StyleLock") }
};
static CRITICAL_SECTION StyleLock = { &StyleLockDebug, -1, 0, 0, 0, 0 };
static BOOL StyleChecked;
static BOOL StyleEnabled;
static PTHEME_FILE StyleFile;
static HLNTMSSTYLES Style;
static PFN_OPEN_MSSTYLES pOpenMsstyles;
static PFN_CLOSE_MSSTYLES pCloseMsstyles;
static PFN_DRAW_MSSTYLES pDrawMsstyles;

static VOID
CheckStyleLocked(VOID)
{
    DWORD Value = 0, Size = sizeof(Value);
    HMODULE Engine;

    StyleChecked = TRUE;
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_ENGINE, RRF_RT_REG_DWORD, NULL, &Value,
                     &Size) != ERROR_SUCCESS ||
        !Value)
    {
        return;
    }
    Engine = LoadLibraryW(L"lnttheme.dll");
    if (!Engine)
        return;
    pOpenMsstyles = (PFN_OPEN_MSSTYLES)GetProcAddress(Engine, "LntThemeOpenMsstyles");
    pCloseMsstyles = (PFN_CLOSE_MSSTYLES)GetProcAddress(Engine, "LntThemeCloseMsstyles");
    pDrawMsstyles = (PFN_DRAW_MSSTYLES)GetProcAddress(Engine, "LntThemeDrawMsstylesBackground");
    StyleEnabled = pOpenMsstyles && pCloseMsstyles && pDrawMsstyles;
}

VOID
UXTHEME_ReloadDefaultStyle(VOID)
{
    EnterCriticalSection(&StyleLock);
    if (Style)
        pCloseMsstyles(Style);
    Style = NULL;
    StyleFile = NULL;
    StyleChecked = FALSE;
    StyleEnabled = FALSE;
    LeaveCriticalSection(&StyleLock);
}

HRESULT
UXTHEME_DrawDefaultBackground(PTHEME_CLASS ThemeClass, HDC Dc, int PartId, int StateId, const RECT *Rect)
{
    LNT_MSSTYLES_PART Part;
    HRESULT Result = S_FALSE;

    if (!ThemeClass->tf ||
        !MSSTYLES_LookupPartStateNames(ThemeClass->szClassName, PartId, StateId, &Part.PartName, &Part.StateName))
        return S_FALSE;
    Part.AppName = ThemeClass->szAppName;
    Part.ClassName = ThemeClass->szClassName;
    Part.PartId = PartId;
    Part.StateId = StateId;
    Part.Dpi = ThemeClass->dpi;
    EnterCriticalSection(&StyleLock);
    if (!StyleChecked)
        CheckStyleLocked();
    if (StyleEnabled && StyleFile != ThemeClass->tf)
    {
        if (Style)
            pCloseMsstyles(Style);
        Style = NULL;
        StyleFile = ThemeClass->tf;
        if (pOpenMsstyles(StyleFile->szThemeFile, StyleFile->pszSelectedColor, StyleFile->pszSelectedSize, &Style) !=
            S_OK)
            Style = NULL;
    }
    if (StyleEnabled && Style)
        Result = pDrawMsstyles(Style, Dc, &Part, Rect, NULL, 0);
    LeaveCriticalSection(&StyleLock);
    return Result;
}
