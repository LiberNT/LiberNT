/*
 * PROJECT:     LiberNT uxtheme
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Theme parts of the LiberNT default visual styles drawn by the theme engine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "uxthemep.h"

#include <libernt/lnttheme.h>

typedef HRESULT(WINAPI *PFN_OPEN_MSSTYLES)(PCWSTR, PCWSTR, PCWSTR, HLNTMSSTYLES *);
typedef VOID(WINAPI *PFN_CLOSE_MSSTYLES)(HLNTMSSTYLES);
typedef HRESULT(WINAPI *PFN_DRAW_MSSTYLES)(HLNTMSSTYLES, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *,
                                           DWORD);
typedef HRESULT(WINAPI *PFN_MSSTYLES_VALUE)(HLNTMSSTYLES, const LNT_MSSTYLES_PART *, PCWSTR, PWSTR, UINT, INT *);
typedef HRESULT(WINAPI *PFN_MSSTYLES_METRIC)(HLNTMSSTYLES, PCWSTR, PWSTR, UINT);
typedef HBITMAP(WINAPI *PFN_MSSTYLES_BITMAP)(HLNTMSSTYLES, PCWSTR, BOOL *, BOOL *);
typedef HRESULT(WINAPI *PFN_MSSTYLES_PART_DEFINED)(HLNTMSSTYLES, const LNT_MSSTYLES_PART *);
typedef HRESULT(WINAPI *PFN_MSSTYLES_CLASS_DEFINED)(HLNTMSSTYLES, PCWSTR, PCWSTR);
typedef HRESULT(WINAPI *PFN_MSSTYLES_ENUM_METRICS)(HLNTMSSTYLES, LNT_ENUM_METRIC_PROC, PVOID);

static CRITICAL_SECTION StyleLock;
static CRITICAL_SECTION_DEBUG StyleLockDebug =
{
    0, 0, &StyleLock,
    { &StyleLockDebug.ProcessLocksList, &StyleLockDebug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": StyleLock") }
};
static CRITICAL_SECTION StyleLock = { &StyleLockDebug, -1, 0, 0, 0, 0 };
static BOOL EngineChecked;
static BOOL EngineReady;
static PFN_OPEN_MSSTYLES pOpenMsstyles;
static PFN_CLOSE_MSSTYLES pCloseMsstyles;
static PFN_DRAW_MSSTYLES pDrawMsstyles;
static PFN_MSSTYLES_VALUE pMsstylesValue;
static PFN_MSSTYLES_METRIC pMsstylesMetric;
static PFN_MSSTYLES_BITMAP pMsstylesBitmap;
static PFN_MSSTYLES_PART_DEFINED pMsstylesPartDefined;
static PFN_MSSTYLES_CLASS_DEFINED pMsstylesClassDefined;
static PFN_MSSTYLES_ENUM_METRICS pMsstylesEnumMetrics;

HMODULE
UXTHEME_ThemeEngine(VOID)
{
    static HMODULE Engine;

    if (!Engine)
        Engine = LoadLibraryW(L"lnttheme.dll");
    return Engine;
}

BOOL
UXTHEME_EnginePart(PTHEME_CLASS ThemeClass, int PartId, int StateId, LNT_MSSTYLES_PART *Part)
{
    if (!MSSTYLES_LookupPartStateNames(ThemeClass->szClassName, PartId, StateId, &Part->PartName, &Part->StateName))
        return FALSE;
    Part->AppName = ThemeClass->szAppName;
    Part->ClassName = ThemeClass->szClassName;
    Part->PartId = PartId;
    Part->StateId = StateId;
    Part->Dpi = ThemeClass->dpi;
    return TRUE;
}

static VOID
ValuePart(PTHEME_CLASS ThemeClass, int PartId, int StateId, LNT_MSSTYLES_PART *Part)
{
    if (UXTHEME_EnginePart(ThemeClass, PartId, StateId, Part))
        return;
    if (!UXTHEME_EnginePart(ThemeClass, PartId, 0, Part))
        UXTHEME_EnginePart(ThemeClass, 0, 0, Part);
}

static BOOL
LoadEngineLocked(VOID)
{
    HMODULE Engine;

    if (EngineChecked)
        return EngineReady;
    EngineChecked = TRUE;
    Engine = UXTHEME_ThemeEngine();
    if (!Engine)
        return FALSE;
    pOpenMsstyles = (PFN_OPEN_MSSTYLES)GetProcAddress(Engine, "LntThemeOpenMsstyles");
    pCloseMsstyles = (PFN_CLOSE_MSSTYLES)GetProcAddress(Engine, "LntThemeCloseMsstyles");
    pDrawMsstyles = (PFN_DRAW_MSSTYLES)GetProcAddress(Engine, "LntThemeDrawMsstylesBackground");
    pMsstylesValue = (PFN_MSSTYLES_VALUE)GetProcAddress(Engine, "LntThemeGetMsstylesValue");
    pMsstylesMetric = (PFN_MSSTYLES_METRIC)GetProcAddress(Engine, "LntThemeGetMsstylesMetric");
    pMsstylesBitmap = (PFN_MSSTYLES_BITMAP)GetProcAddress(Engine, "LntThemeGetMsstylesBitmap");
    pMsstylesPartDefined = (PFN_MSSTYLES_PART_DEFINED)GetProcAddress(Engine, "LntThemeIsMsstylesPartDefined");
    pMsstylesClassDefined = (PFN_MSSTYLES_CLASS_DEFINED)GetProcAddress(Engine, "LntThemeIsMsstylesClassDefined");
    pMsstylesEnumMetrics = (PFN_MSSTYLES_ENUM_METRICS)GetProcAddress(Engine, "LntThemeEnumMsstylesMetrics");
    EngineReady = pOpenMsstyles && pCloseMsstyles && pDrawMsstyles && pMsstylesValue && pMsstylesMetric &&
                  pMsstylesBitmap && pMsstylesPartDefined && pMsstylesClassDefined && pMsstylesEnumMetrics;
    return EngineReady;
}

BOOL
UXTHEME_OpenFileStyle(PTHEME_FILE ThemeFile)
{
    HLNTMSSTYLES Opened = NULL;
    BOOL Open;

    EnterCriticalSection(&StyleLock);
    if (!ThemeFile->style && LoadEngineLocked() &&
        pOpenMsstyles(ThemeFile->szThemeFile, ThemeFile->pszSelectedColor, ThemeFile->pszSelectedSize, &Opened) ==
            S_OK)
        ThemeFile->style = Opened;
    Open = ThemeFile->style != NULL;
    LeaveCriticalSection(&StyleLock);
    return Open;
}

VOID
UXTHEME_CloseFileStyle(PTHEME_FILE ThemeFile)
{
    EnterCriticalSection(&StyleLock);
    if (ThemeFile->style)
        pCloseMsstyles(ThemeFile->style);
    ThemeFile->style = NULL;
    LeaveCriticalSection(&StyleLock);
}

static HLNTMSSTYLES
ClassStyle(PTHEME_CLASS ThemeClass)
{
    return ThemeClass && ThemeClass->tf ? ThemeClass->tf->style : NULL;
}

BOOL
UXTHEME_IsClassDefined(PTHEME_FILE ThemeFile, LPCWSTR AppName, LPCWSTR ClassName)
{
    BOOL Defined = FALSE;

    EnterCriticalSection(&StyleLock);
    if (ThemeFile && ThemeFile->style)
        Defined = pMsstylesClassDefined(ThemeFile->style, AppName, ClassName) == S_OK;
    LeaveCriticalSection(&StyleLock);
    return Defined;
}

BOOL
UXTHEME_ApplyDefaultMetrics(PTHEME_FILE ThemeFile)
{
    INT Elements[TMT_LASTCOLOR - TMT_FIRSTCOLOR + 1];
    COLORREF Colors[TMT_LASTCOLOR - TMT_FIRSTCOLOR + 1];
    INT Count = 0, FlatMenus = -1;
    BOOL Open, FlatMenuValue = FALSE;
    WCHAR Value[UXTHEME_VALUE_LENGTH];

    EnterCriticalSection(&StyleLock);
    Open = ThemeFile && ThemeFile->style;
    if (Open)
    {
        for (INT i = 0; i <= TMT_LASTCOLOR - TMT_FIRSTCOLOR; i++)
        {
            INT Primitive = TMT_COLOR;
            LPCWSTR Name = MSSTYLES_LookupPropertyName(&Primitive, TMT_FIRSTCOLOR + i);
            THEME_PROPERTY Property;

            if (!Name || pMsstylesMetric(ThemeFile->style, Name, Value, ARRAYSIZE(Value)) != S_OK)
                continue;
            Property.lpValue = Value;
            Property.dwValueLen = lstrlenW(Value);
            if (SUCCEEDED(MSSTYLES_GetPropertyColor(&Property, &Colors[Count])))
                Elements[Count++] = i;
        }
        {
            INT Primitive = TMT_BOOL;
            LPCWSTR Name = MSSTYLES_LookupPropertyName(&Primitive, TMT_FLATMENUS);
            THEME_PROPERTY Property;

            if (Name && pMsstylesMetric(ThemeFile->style, Name, Value, ARRAYSIZE(Value)) == S_OK)
            {
                Property.lpValue = Value;
                Property.dwValueLen = lstrlenW(Value);
                if (SUCCEEDED(MSSTYLES_GetPropertyBool(&Property, &FlatMenuValue)))
                    FlatMenus = FlatMenuValue;
            }
        }
    }
    LeaveCriticalSection(&StyleLock);
    if (!Open)
        return FALSE;
    if (Count > 0)
        SetSysColors(Count, Elements, Colors);
    if (FlatMenus >= 0)
        SystemParametersInfoW(SPI_SETFLATMENU, 0, (PVOID)(INT_PTR)FlatMenus, 0);
    return TRUE;
}

HRESULT
UXTHEME_DrawDefaultBackground(PTHEME_CLASS ThemeClass, HDC Dc, int PartId, int StateId, const RECT *Rect)
{
    LNT_MSSTYLES_PART Part;
    HRESULT Result = S_FALSE;

    if (!UXTHEME_EnginePart(ThemeClass, PartId, StateId, &Part))
        return S_FALSE;
    EnterCriticalSection(&StyleLock);
    if (ClassStyle(ThemeClass))
        Result = pDrawMsstyles(ClassStyle(ThemeClass), Dc, &Part, Rect, NULL, 0);
    LeaveCriticalSection(&StyleLock);
    return Result;
}

BOOL
UXTHEME_DefaultPropertyValue(PTHEME_CLASS ThemeClass, int PartId, int StateId, int Primitive, int PropertyId,
                             PTHEME_PROPERTY Property, PWSTR Value, UINT Length)
{
    static const PROPERTYORIGIN Origins[] = { PO_STATE, PO_PART, PO_CLASS, PO_GLOBAL };
    LPCWSTR Name = MSSTYLES_LookupPropertyName(&Primitive, PropertyId);
    LNT_MSSTYLES_PART Part;
    BOOL Found = FALSE;
    INT Origin = 0;

    if (!Name)
        return FALSE;
    ValuePart(ThemeClass, PartId, StateId, &Part);
    EnterCriticalSection(&StyleLock);
    if (ClassStyle(ThemeClass))
        Found = pMsstylesValue(ClassStyle(ThemeClass), &Part, Name, Value, Length, &Origin) == S_OK;
    LeaveCriticalSection(&StyleLock);
    if (!Found || Origin < 0 || Origin > 3)
        return FALSE;
    Property->iPrimitiveType = Primitive;
    Property->iPropertyId = PropertyId;
    Property->origin = Origins[Origin];
    Property->lpValue = Value;
    Property->dwValueLen = lstrlenW(Value);
    Property->next = NULL;
    return TRUE;
}

PTHEME_PROPERTY
UXTHEME_FindMetricValue(PTHEME_CLASS ThemeClass, int Primitive, int PropertyId, PTHEME_PROPERTY Property, PWSTR Value)
{
    LPCWSTR Name = MSSTYLES_LookupPropertyName(&Primitive, PropertyId);
    BOOL Found = FALSE;

    if (!Name)
        return NULL;
    EnterCriticalSection(&StyleLock);
    if (ClassStyle(ThemeClass))
        Found = pMsstylesMetric(ClassStyle(ThemeClass), Name, Value, UXTHEME_VALUE_LENGTH) == S_OK;
    LeaveCriticalSection(&StyleLock);
    if (!Found)
        return NULL;
    Property->iPrimitiveType = Primitive;
    Property->iPropertyId = PropertyId;
    Property->origin = PO_GLOBAL;
    Property->lpValue = Value;
    Property->dwValueLen = lstrlenW(Value);
    Property->next = NULL;
    return Property;
}

HBITMAP
UXTHEME_LoadThemeBitmap(PTHEME_CLASS ThemeClass, LPCWSTR File, BOOL *HasAlpha, BOOL *HasDefaultTransparent)
{
    HBITMAP Bitmap = NULL;

    EnterCriticalSection(&StyleLock);
    if (ClassStyle(ThemeClass))
        Bitmap = pMsstylesBitmap(ClassStyle(ThemeClass), File, HasAlpha, HasDefaultTransparent);
    LeaveCriticalSection(&StyleLock);
    return Bitmap;
}

static BOOL
PartDefined(PTHEME_CLASS ThemeClass, const LNT_MSSTYLES_PART *Part, BOOL *Defined)
{
    HRESULT Result = E_FAIL;

    EnterCriticalSection(&StyleLock);
    if (ClassStyle(ThemeClass))
        Result = pMsstylesPartDefined(ClassStyle(ThemeClass), Part);
    LeaveCriticalSection(&StyleLock);
    if (Result != S_OK && Result != S_FALSE)
        return FALSE;
    *Defined = Result == S_OK;
    return TRUE;
}

BOOL
UXTHEME_IsPartDefined(PTHEME_CLASS ThemeClass, int PartId, BOOL *Defined)
{
    LNT_MSSTYLES_PART Part;

    if (!UXTHEME_EnginePart(ThemeClass, PartId, 0, &Part) || !Part.PartName)
        return FALSE;
    return PartDefined(ThemeClass, &Part, Defined);
}

BOOL
UXTHEME_IsPartStateDefined(PTHEME_CLASS ThemeClass, int PartId, int StateId, BOOL *Defined)
{
    LNT_MSSTYLES_PART Part;

    if (!UXTHEME_EnginePart(ThemeClass, PartId, StateId, &Part) || (!Part.PartName && !Part.StateName))
        return FALSE;
    return PartDefined(ThemeClass, &Part, Defined);
}

BOOL
UXTHEME_EnumDefaultMetrics(PTHEME_FILE ThemeFile, LNT_ENUM_METRIC_PROC Proc, PVOID Context)
{
    BOOL Open;

    EnterCriticalSection(&StyleLock);
    Open = ThemeFile && ThemeFile->style;
    if (Open)
        pMsstylesEnumMetrics(ThemeFile->style, Proc, Context);
    LeaveCriticalSection(&StyleLock);
    return Open;
}
