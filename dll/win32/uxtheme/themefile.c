/*
 * PROJECT:     LiberNT uxtheme
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Visual style files, theme class handles and theme values read through the LiberNT theme engine
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <stdlib.h>

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/user32_compat.h>
#include <undocuser.h>
#include <winnls.h>
#include <vfwmsgs.h>
#include <uxtheme.h>
#include <vssym32.h>

#include "msstyles.h"

#define THEME_FILE_VERSION 0x0003

#define THEME_VALUE_BUCKETS 256

typedef struct _THEME_VALUE
{
    struct _THEME_VALUE *next;
    int PartId;
    int StateId;
    int Primitive;
    int PropertyId;
    BOOL Found;
    THEME_PROPERTY Property;
    WCHAR Text[ANYSIZE_ARRAY];
} THEME_VALUE, *PTHEME_VALUE;

static CRITICAL_SECTION HandleLock;
static CRITICAL_SECTION_DEBUG HandleLockDebug =
{
    0, 0, &HandleLock,
    { &HandleLockDebug.ProcessLocksList, &HandleLockDebug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": HandleLock") }
};
static CRITICAL_SECTION HandleLock = { &HandleLockDebug, -1, 0, 0, 0, 0 };

static CRITICAL_SECTION_DEBUG ImageLockDebug =
{
    0, 0, &MSSTYLES_ImageLock,
    { &ImageLockDebug.ProcessLocksList, &ImageLockDebug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": MSSTYLES_ImageLock") }
};
CRITICAL_SECTION MSSTYLES_ImageLock = { &ImageLockDebug, -1, 0, 0, 0, 0 };

static PTHEME_CLASS OpenHandles;
static PTHEME_FILE ActiveTheme;

static PTHEME_FILE
ReferenceActiveTheme(VOID)
{
    PTHEME_FILE ThemeFile;

    EnterCriticalSection(&HandleLock);
    ThemeFile = ActiveTheme;
    if (ThemeFile)
        InterlockedIncrement(&ThemeFile->refcount);
    LeaveCriticalSection(&HandleLock);
    return ThemeFile;
}

static LPWSTR
FindName(LPWSTR Names, LPCWSTR Name)
{
    for (LPWSTR Entry = Names; *Entry; Entry += lstrlenW(Entry) + 1)
    {
        if (!lstrcmpiW(Entry, Name))
            return Entry;
    }
    return NULL;
}

static LPWSTR
NameOrDefault(LPWSTR Names, LPCWSTR Name)
{
    LPWSTR Entry = Name ? FindName(Names, Name) : NULL;

    return Entry ? Entry : Names;
}

static LPWSTR
LoadNames(HMODULE Module, LPCWSTR Type)
{
    HRSRC Resource = FindResourceW(Module, MAKEINTRESOURCEW(1), Type);
    LPWSTR Names = Resource ? LoadResource(Module, Resource) : NULL;
    DWORD Count = Names ? SizeofResource(Module, Resource) / sizeof(WCHAR) : 0;
    BOOL EntryStart = TRUE;

    for (DWORD i = 0; i < Count; i++)
    {
        if (!Names[i] && EntryStart)
            return Names;
        EntryStart = !Names[i];
    }
    return NULL;
}

HRESULT
MSSTYLES_OpenThemeFile(LPCWSTR lpThemeFile, LPCWSTR pszColorName, LPCWSTR pszSizeName, PTHEME_FILE *tf)
{
    HMODULE Module;
    HRSRC Resource;
    LPWSTR Colors, Sizes, Color, Size;
    const WORD *Version;

    *tf = NULL;
    Module = LoadLibraryExW(lpThemeFile, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!Module)
        return HRESULT_FROM_WIN32(GetLastError());
    Resource = FindResourceW(Module, MAKEINTRESOURCEW(1), L"PACKTHEM_VERSION");
    Version = Resource && SizeofResource(Module, Resource) == sizeof(WORD) ? LoadResource(Module, Resource) : NULL;
    Colors = LoadNames(Module, L"COLORNAMES");
    Sizes = LoadNames(Module, L"SIZENAMES");
    if (!Version || *Version != THEME_FILE_VERSION || !Colors || !Sizes)
    {
        FreeLibrary(Module);
        return HRESULT_FROM_WIN32(ERROR_BAD_FORMAT);
    }
    Color = pszColorName ? FindName(Colors, pszColorName) : Colors;
    Size = pszSizeName ? FindName(Sizes, pszSizeName) : Sizes;
    if (!Color || !Size)
    {
        FreeLibrary(Module);
        return E_PROP_ID_UNSUPPORTED;
    }
    *tf = calloc(1, sizeof(THEME_FILE));
    if (!*tf)
    {
        FreeLibrary(Module);
        return E_OUTOFMEMORY;
    }
    (*tf)->hTheme = Module;
    GetFullPathNameW(lpThemeFile, MAX_PATH, (*tf)->szThemeFile, NULL);
    GetFileAttributesExW((*tf)->szThemeFile, GetFileExInfoStandard, &(*tf)->attributes);
    (*tf)->pszAvailColors = Colors;
    (*tf)->pszAvailSizes = Sizes;
    (*tf)->pszSelectedColor = Color;
    (*tf)->pszSelectedSize = Size;
    (*tf)->refcount = 1;
    return S_OK;
}

static VOID
FreeValues(struct _THEME_VALUE **Buckets)
{
    if (!Buckets)
        return;
    for (UINT i = 0; i < THEME_VALUE_BUCKETS; i++)
    {
        PTHEME_VALUE Value = Buckets[i];

        while (Value)
        {
            PTHEME_VALUE Next = Value->next;

            free(Value);
            Value = Next;
        }
    }
    free(Buckets);
}

static UINT
ValueBucket(int PartId, int StateId, int Primitive, int PropertyId)
{
    UINT Hash = 2166136261u;

    Hash = (Hash ^ (UINT)PartId) * 16777619u;
    Hash = (Hash ^ (UINT)StateId) * 16777619u;
    Hash = (Hash ^ (UINT)Primitive) * 16777619u;
    Hash = (Hash ^ (UINT)PropertyId) * 16777619u;
    return Hash % THEME_VALUE_BUCKETS;
}

void
MSSTYLES_CloseThemeFile(PTHEME_FILE tf)
{
    PTHEME_CLASS *Link;

    if (!tf || InterlockedDecrement(&tf->refcount) != 0)
        return;
    EnterCriticalSection(&HandleLock);
    for (Link = &OpenHandles; *Link;)
    {
        PTHEME_CLASS Handle = *Link;

        if (Handle->tf != tf)
        {
            Link = &Handle->next;
            continue;
        }
        *Link = Handle->next;
        FreeValues(Handle->values);
        free(Handle);
    }
    LeaveCriticalSection(&HandleLock);
    UXTHEME_CloseFileStyle(tf);
    FreeValues(tf->values);
    FreeLibrary(tf->hTheme);
    free(tf);
}

static BOOL
FileUnchanged(PTHEME_FILE ThemeFile)
{
    WIN32_FILE_ATTRIBUTE_DATA Now;

    return GetFileAttributesExW(ThemeFile->szThemeFile, GetFileExInfoStandard, &Now) &&
           !CompareFileTime(&Now.ftLastWriteTime, &ThemeFile->attributes.ftLastWriteTime) &&
           Now.nFileSizeLow == ThemeFile->attributes.nFileSizeLow &&
           Now.nFileSizeHigh == ThemeFile->attributes.nFileSizeHigh;
}

BOOL
MSSTYLES_IsActiveTheme(LPCWSTR pszThemeFile, LPCWSTR pszColorName, LPCWSTR pszSizeName, LPWSTR pszSelectedColor,
                       int cchColor, LPWSTR pszSelectedSize, int cchSize)
{
    WCHAR FullPath[MAX_PATH];
    PTHEME_FILE ThemeFile = ReferenceActiveTheme();
    BOOL Active;

    if (!ThemeFile)
        return FALSE;
    Active = ThemeFile->loaded && GetFullPathNameW(pszThemeFile, ARRAY_SIZE(FullPath), FullPath, NULL) &&
             !lstrcmpiW(FullPath, ThemeFile->szThemeFile) &&
             NameOrDefault(ThemeFile->pszAvailColors, pszColorName) == ThemeFile->pszSelectedColor &&
             NameOrDefault(ThemeFile->pszAvailSizes, pszSizeName) == ThemeFile->pszSelectedSize &&
             FileUnchanged(ThemeFile);
    if (Active)
    {
        lstrcpynW(pszSelectedColor, ThemeFile->pszSelectedColor, cchColor);
        lstrcpynW(pszSelectedSize, ThemeFile->pszSelectedSize, cchSize);
    }
    MSSTYLES_CloseThemeFile(ThemeFile);
    return Active;
}

typedef struct _FIRST_METRICS
{
    INT Elements[TMT_LASTCOLOR - TMT_FIRSTCOLOR + 1];
    COLORREF Colors[TMT_LASTCOLOR - TMT_FIRSTCOLOR + 1];
    INT Count;
    INT CaptionColors;
    NONCLIENTMETRICSW Metrics;
    LOGFONTW IconTitleFont;
    BOOL MetricsChanged;
    INT Dpi;
} FIRST_METRICS, *PFIRST_METRICS;

static BOOL ParseFont(LPCWSTR Value, LPCWSTR End, LOGFONTW *Font);

static BOOL CALLBACK
CollectFirstMetric(PCWSTR Name, PCWSTR Value, PVOID Context)
{
    PFIRST_METRICS State = Context;
    THEME_PROPERTY Property;
    int Primitive, Id, Number;
    COLORREF Color;
    LOGFONTW Font;

    if (!MSSTYLES_LookupProperty(Name, &Primitive, &Id))
        return TRUE;
    Property.lpValue = Value;
    Property.dwValueLen = lstrlenW(Value);
    if (Id >= TMT_FIRSTCOLOR && Id <= TMT_LASTCOLOR)
    {
        if (SUCCEEDED(MSSTYLES_GetPropertyColor(&Property, &Color)) &&
            State->Count < (INT)ARRAY_SIZE(State->Colors))
        {
            State->Elements[State->Count] = Id - TMT_FIRSTCOLOR;
            State->Colors[State->Count++] = Color;
            if (Id == TMT_ACTIVECAPTION)
                State->CaptionColors |= 0x1;
            else if (Id == TMT_INACTIVECAPTION)
                State->CaptionColors |= 0x2;
            else if (Id == TMT_GRADIENTACTIVECAPTION)
                State->CaptionColors |= 0x4;
            else if (Id == TMT_GRADIENTINACTIVECAPTION)
                State->CaptionColors |= 0x8;
        }
    }
    else if (Id == TMT_FLATMENUS)
    {
        BOOL Flat;

        MSSTYLES_GetPropertyBool(&Property, &Flat);
        SystemParametersInfoW(SPI_SETFLATMENU, 0, (PVOID)(INT_PTR)Flat, 0);
    }
    else if (Id >= TMT_FIRSTFONT && Id <= TMT_LASTFONT)
    {
        if (!ParseFont(Value, Value + lstrlenW(Value), &Font))
            return TRUE;
        Font.lfHeight = -MulDiv(Font.lfHeight, State->Dpi, 72);
        switch (Id)
        {
            case TMT_CAPTIONFONT: State->Metrics.lfCaptionFont = Font; break;
            case TMT_SMALLCAPTIONFONT: State->Metrics.lfSmCaptionFont = Font; break;
            case TMT_MENUFONT: State->Metrics.lfMenuFont = Font; break;
            case TMT_STATUSFONT: State->Metrics.lfStatusFont = Font; break;
            case TMT_MSGBOXFONT: State->Metrics.lfMessageFont = Font; break;
            case TMT_ICONTITLEFONT: State->IconTitleFont = Font; break;
            default: return TRUE;
        }
        State->MetricsChanged = TRUE;
    }
    else if (Id >= TMT_FIRSTSIZE && Id <= TMT_LASTSIZE)
    {
        if (FAILED(MSSTYLES_GetPropertyInt(&Property, &Number)))
            return TRUE;
        Number = MulDiv(Number, State->Dpi, 96);
        switch (Id)
        {
            case TMT_SIZINGBORDERWIDTH: State->Metrics.iBorderWidth = Number; break;
            case TMT_SCROLLBARWIDTH: State->Metrics.iScrollWidth = Number; break;
            case TMT_SCROLLBARHEIGHT: State->Metrics.iScrollHeight = Number; break;
            case TMT_CAPTIONBARWIDTH: State->Metrics.iCaptionWidth = Number; break;
            case TMT_CAPTIONBARHEIGHT: State->Metrics.iCaptionHeight = Number; break;
            case TMT_SMCAPTIONBARWIDTH: State->Metrics.iSmCaptionWidth = Number; break;
            case TMT_SMCAPTIONBARHEIGHT: State->Metrics.iSmCaptionHeight = Number; break;
            case TMT_MENUBARWIDTH: State->Metrics.iMenuWidth = Number; break;
            case TMT_MENUBARHEIGHT: State->Metrics.iMenuHeight = Number; break;
            case TMT_PADDEDBORDERWIDTH: State->Metrics.iPaddedBorderWidth = Number; break;
            default: return TRUE;
        }
        State->MetricsChanged = TRUE;
    }
    return TRUE;
}

static VOID
ApplyFirstMetrics(PTHEME_FILE ThemeFile)
{
    PFIRST_METRICS State = calloc(1, sizeof(*State));
    DPI_AWARENESS_CONTEXT OldContext;
    HDC Dc;

    if (!State)
        return;
    OldContext = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    State->Metrics.cbSize = sizeof(State->Metrics);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(State->Metrics), &State->Metrics, 0);
    SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(State->IconTitleFont), &State->IconTitleFont, 0);
    Dc = GetDC(NULL);
    State->Dpi = Dc ? GetDeviceCaps(Dc, LOGPIXELSY) : 96;
    if (Dc)
        ReleaseDC(NULL, Dc);
    SetThreadDpiAwarenessContext(OldContext);
    UXTHEME_EnumDefaultMetrics(ThemeFile, CollectFirstMetric, State);
    if (State->Count > 0)
        UserSetSysColorTable(FALSE, State->Count, State->Elements, State->Colors);
    UXTHEME_ApplySchemeColors();
    if (State->CaptionColors == 0xf)
        SystemParametersInfoW(SPI_SETGRADIENTCAPTIONS, 0, (PVOID)TRUE, 0);
    if (State->MetricsChanged)
    {
        OldContext = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
        SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(State->Metrics), &State->Metrics, 0);
        SystemParametersInfoW(SPI_SETICONTITLELOGFONT, sizeof(State->IconTitleFont), &State->IconTitleFont, 0);
        SetThreadDpiAwarenessContext(OldContext);
    }
    free(State);
}

static VOID
ApplyStoredMetrics(PTHEME_FILE ThemeFile)
{
    UXTHEME_ApplyDefaultMetrics(ThemeFile);
    UXTHEME_ApplySchemeColors();
}

static BOOL
LoadThemeFile(PTHEME_FILE ThemeFile, BOOL SetMetrics)
{
    if (ThemeFile->loaded)
        return TRUE;
    if (!UXTHEME_OpenFileStyle(ThemeFile))
        return FALSE;
    ThemeFile->loaded = TRUE;
    if (SetMetrics)
        ApplyFirstMetrics(ThemeFile);
    return TRUE;
}

HRESULT
MSSTYLES_SetActiveTheme(PTHEME_FILE tf, BOOL setMetrics)
{
    PTHEME_FILE Old;

    if (tf)
    {
        InterlockedIncrement(&tf->refcount);
        if (!tf->loaded)
            LoadThemeFile(tf, setMetrics);
        else if (setMetrics)
            ApplyStoredMetrics(tf);
    }
    EnterCriticalSection(&HandleLock);
    Old = ActiveTheme;
    ActiveTheme = tf;
    LeaveCriticalSection(&HandleLock);
    UXTHEME_ResetDecorations();
    MSSTYLES_CloseThemeFile(Old);
    return S_OK;
}

BOOL
MSSTYLES_ReapplyActiveThemeMetrics(VOID)
{
    PTHEME_FILE ThemeFile = ReferenceActiveTheme();
    BOOL Loaded;

    if (!ThemeFile)
        return FALSE;
    Loaded = ThemeFile->loaded;
    if (Loaded)
        ApplyStoredMetrics(ThemeFile);
    MSSTYLES_CloseThemeFile(ThemeFile);
    return Loaded;
}

PUXINI_FILE
MSSTYLES_GetThemeIni(PTHEME_FILE tf)
{
    return UXINI_LoadINI(tf->hTheme, L"themes_ini");
}

UINT
MSSTYLES_GetThemeDPI(PTHEME_CLASS tc)
{
    return tc->dpi;
}

static VOID
SplitClassName(LPCWSTR Name, LPWSTR AppName, LPWSTR ClassName)
{
    LPCWSTR Separator = wcsstr(Name, L"::");

    AppName[0] = 0;
    if (Separator)
    {
        lstrcpynW(AppName, Name, min((int)(Separator - Name) + 1, MAX_THEME_APP_NAME));
        Name = Separator + 2;
    }
    lstrcpynW(ClassName, Name, MAX_THEME_CLASS_NAME);
}

static BOOL
FindAppClass(PTHEME_FILE ThemeFile, LPCWSTR AppName, LPCWSTR DefaultAppName, LPCWSTR ClassName, LPWSTR FoundApp)
{
    LPCWSTR Candidates[3] = { AppName, DefaultAppName, NULL };

    for (UINT i = 0; i < ARRAY_SIZE(Candidates); i++)
    {
        if (i < 2 && !Candidates[i])
            continue;
        if (UXTHEME_IsClassDefined(ThemeFile, Candidates[i], ClassName))
        {
            lstrcpynW(FoundApp, Candidates[i] ? Candidates[i] : L"", MAX_THEME_APP_NAME);
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL
MenuSystemColorsAreDark(void)
{
    COLORREF Text = GetSysColor(COLOR_MENUTEXT);
    COLORREF Background = GetSysColor(COLOR_MENUBAR);
    int TextLuma = 299 * GetRValue(Text) + 587 * GetGValue(Text) + 114 * GetBValue(Text);
    int BackgroundLuma = 299 * GetRValue(Background) + 587 * GetGValue(Background) + 114 * GetBValue(Background);

    return TextLuma > BackgroundLuma;
}

static BOOL
FindListedClass(PTHEME_FILE ThemeFile, LPCWSTR AppName, LPCWSTR DefaultAppName, LPCWSTR DarkModeAppName,
                LPCWSTR Entry, BOOL ForceLight, BOOL *QualifiedSeen, LPWSTR FoundApp, LPWSTR FoundClass)
{
    WCHAR EntryApp[MAX_THEME_APP_NAME];

    SplitClassName(Entry, EntryApp, FoundClass);
    if (!FoundClass[0])
        return FALSE;
    if (!wcsstr(Entry, L"::"))
    {
        if (DarkModeAppName && UXTHEME_IsDarkModeClass(DarkModeAppName, FoundClass))
            DefaultAppName = DarkModeAppName;
        else if (!ForceLight && DefaultAppName && !lstrcmpiW(FoundClass, L"MENU") && MenuSystemColorsAreDark())
            DefaultAppName = NULL;
        return FindAppClass(ThemeFile, AppName, DefaultAppName, FoundClass, FoundApp);
    }
    if (AppName || *QualifiedSeen)
        return FALSE;
    *QualifiedSeen = TRUE;
    DarkModeAppName = UXTHEME_DarkModeAppName(EntryApp);
    if (DarkModeAppName && UXTHEME_IsDarkModeClass(DarkModeAppName, FoundClass))
        DefaultAppName = DarkModeAppName;
    return FindAppClass(ThemeFile, EntryApp[0] ? EntryApp : NULL, DefaultAppName, FoundClass, FoundApp);
}

static PTHEME_CLASS
OpenClassHandle(PTHEME_FILE ThemeFile, LPCWSTR AppName, LPCWSTR ClassName, UINT Dpi)
{
    PTHEME_CLASS Handle;

    EnterCriticalSection(&HandleLock);
    for (Handle = OpenHandles; Handle; Handle = Handle->next)
    {
        if (Handle->tf == ThemeFile && Handle->dpi == Dpi && !lstrcmpiW(Handle->szAppName, AppName) &&
            !lstrcmpiW(Handle->szClassName, ClassName))
            break;
    }
    if (Handle)
    {
        if (Handle->refcount++ == 0)
            InterlockedIncrement(&ThemeFile->refcount);
        LeaveCriticalSection(&HandleLock);
        return Handle;
    }
    Handle = calloc(1, sizeof(*Handle));
    if (Handle)
    {
        Handle->refcount = 1;
        Handle->tf = ThemeFile;
        Handle->dpi = Dpi;
        lstrcpynW(Handle->szAppName, AppName, MAX_THEME_APP_NAME);
        lstrcpynW(Handle->szClassName, ClassName, MAX_THEME_CLASS_NAME);
        InterlockedIncrement(&ThemeFile->refcount);
        Handle->next = OpenHandles;
        OpenHandles = Handle;
    }
    LeaveCriticalSection(&HandleLock);
    return Handle;
}

static PTHEME_CLASS
OpenThemeClass(PTHEME_FILE ThemeFile, LPCWSTR AppName, LPCWSTR DefaultAppName, LPCWSTR DarkModeAppName,
               LPCWSTR ClassList, UINT Dpi, BOOL ForceLight)
{
    WCHAR Entry[MAX_THEME_APP_NAME + MAX_THEME_CLASS_NAME];
    WCHAR FoundApp[MAX_THEME_APP_NAME], FoundClass[MAX_THEME_CLASS_NAME];
    BOOL QualifiedSeen = FALSE;
    LPCWSTR Start = ClassList, End;

    if (!ThemeFile || !ThemeFile->loaded || !ClassList)
        return NULL;
    for (;;)
    {
        End = wcschr(Start, L';');
        lstrcpynW(Entry, Start, End ? min((int)(End - Start) + 1, (int)ARRAY_SIZE(Entry)) : (int)ARRAY_SIZE(Entry));
        if (Entry[0] &&
            FindListedClass(ThemeFile, AppName, DefaultAppName, DarkModeAppName, Entry, ForceLight, &QualifiedSeen,
                            FoundApp, FoundClass))
            return OpenClassHandle(ThemeFile, FoundApp, FoundClass, Dpi);
        if (UXTHEME_IsAnimationClass(Entry))
            return OpenClassHandle(ThemeFile, L"", Entry, Dpi);
        if (!End)
            return NULL;
        Start = End + 1;
    }
}

PTHEME_CLASS
MSSTYLES_OpenThemeClass(LPCWSTR pszAppName, LPCWSTR pszClassList, UINT dpi)
{
    PTHEME_FILE ThemeFile = ReferenceActiveTheme();
    PTHEME_CLASS Class = OpenThemeClass(ThemeFile, pszAppName, NULL, NULL, pszClassList, dpi, FALSE);

    MSSTYLES_CloseThemeFile(ThemeFile);
    return Class;
}

PTHEME_CLASS
MSSTYLES_OpenThemeClassForApp(LPCWSTR pszAppName, LPCWSTR pszDefaultAppName, LPCWSTR pszDarkModeAppName,
                              LPCWSTR pszClassList, UINT dpi, BOOL ForceLight)
{
    PTHEME_FILE ThemeFile = ReferenceActiveTheme();
    PTHEME_CLASS Class = OpenThemeClass(ThemeFile, pszAppName, pszDefaultAppName, pszDarkModeAppName, pszClassList,
                                        dpi, ForceLight);

    MSSTYLES_CloseThemeFile(ThemeFile);
    return Class;
}

PTHEME_CLASS
MSSTYLES_OpenThemeClassFromFile(PTHEME_FILE tf, LPCWSTR pszAppName, LPCWSTR pszClassList, UINT dpi)
{
    if (tf)
        LoadThemeFile(tf, FALSE);
    return OpenThemeClass(tf, pszAppName, NULL, NULL, pszClassList, dpi, FALSE);
}

BOOL
MSSTYLES_ValidateHandle(HTHEME hTheme)
{
    PTHEME_CLASS Handle;

    if (!hTheme)
        return FALSE;
    EnterCriticalSection(&HandleLock);
    for (Handle = OpenHandles; Handle && Handle != (PTHEME_CLASS)hTheme; Handle = Handle->next)
        ;
    LeaveCriticalSection(&HandleLock);
    return Handle != NULL;
}

HRESULT
MSSTYLES_CloseThemeClass(PTHEME_CLASS tc)
{
    PTHEME_CLASS Handle;
    PTHEME_FILE Release = NULL;

    EnterCriticalSection(&HandleLock);
    for (Handle = OpenHandles; Handle && Handle != tc; Handle = Handle->next)
        ;
    if (Handle && Handle->refcount > 0 && --Handle->refcount == 0)
        Release = Handle->tf;
    LeaveCriticalSection(&HandleLock);
    if (!Handle)
        return E_HANDLE;
    MSSTYLES_CloseThemeFile(Release);
    return S_OK;
}

static PTHEME_PROPERTY
LookupValue(struct _THEME_VALUE ***Table, PTHEME_CLASS ThemeClass, int PartId, int StateId, int Primitive,
            int PropertyId, BOOL Metric)
{
    WCHAR Text[UXTHEME_VALUE_LENGTH];
    THEME_PROPERTY Property;
    PTHEME_VALUE Entry, *Values;
    BOOL Found;
    SIZE_T Length;
    UINT Bucket = ValueBucket(PartId, StateId, Primitive, PropertyId);

    EnterCriticalSection(&HandleLock);
    if (!*Table)
        *Table = calloc(THEME_VALUE_BUCKETS, sizeof(**Table));
    if (!*Table)
    {
        LeaveCriticalSection(&HandleLock);
        return NULL;
    }
    Values = &(*Table)[Bucket];
    for (Entry = *Values; Entry; Entry = Entry->next)
    {
        if (Entry->PartId == PartId && Entry->StateId == StateId && Entry->Primitive == Primitive &&
            Entry->PropertyId == PropertyId)
        {
            LeaveCriticalSection(&HandleLock);
            return Entry->Found ? &Entry->Property : NULL;
        }
    }
    LeaveCriticalSection(&HandleLock);
    Text[0] = 0;
    if (Metric)
        Found = UXTHEME_FindMetricValue(ThemeClass, Primitive, PropertyId, &Property, Text) != NULL;
    else
        Found = UXTHEME_DefaultPropertyValue(ThemeClass, PartId, StateId, Primitive, PropertyId, &Property, Text,
                                             ARRAY_SIZE(Text));
    Length = Found ? (SIZE_T)lstrlenW(Text) : 0;
    Entry = calloc(1, FIELD_OFFSET(THEME_VALUE, Text[Length + 1]));
    if (!Entry)
        return NULL;
    Entry->PartId = PartId;
    Entry->StateId = StateId;
    Entry->Primitive = Primitive;
    Entry->PropertyId = PropertyId;
    Entry->Found = Found;
    if (Found)
    {
        CopyMemory(Entry->Text, Text, (Length + 1) * sizeof(WCHAR));
        Entry->Property = Property;
        Entry->Property.lpValue = Entry->Text;
        Entry->Property.dwValueLen = (DWORD)Length;
        Entry->Property.next = NULL;
    }
    EnterCriticalSection(&HandleLock);
    Entry->next = *Values;
    *Values = Entry;
    LeaveCriticalSection(&HandleLock);
    return Found ? &Entry->Property : NULL;
}

PTHEME_PROPERTY
MSSTYLES_FindProperty(PTHEME_CLASS tc, int iPartId, int iStateId, int iPropertyPrimitive, int iPropertyId)
{
    return LookupValue(&tc->values, tc, iPartId, iStateId, iPropertyPrimitive, iPropertyId, FALSE);
}

PTHEME_PROPERTY
MSSTYLES_FindMetric(PTHEME_CLASS tc, int iPropertyPrimitive, int iPropertyId)
{
    return LookupValue(&tc->tf->values, tc, 0, 0, iPropertyPrimitive, iPropertyId, TRUE);
}

BOOL
MSSTYLES_FindPart(PTHEME_CLASS tc, int iPartId)
{
    BOOL Defined = FALSE;

    return iPartId > 0 && UXTHEME_IsPartDefined(tc, iPartId, &Defined) && Defined;
}

BOOL
MSSTYLES_FindPartState(PTHEME_CLASS tc, int iPartId, int iStateId, PTHEME_CLASS *tcNext)
{
    BOOL Defined = FALSE;

    if (tcNext)
        *tcNext = NULL;
    return UXTHEME_IsPartStateDefined(tc, iPartId, iStateId, &Defined) && Defined;
}

HBITMAP
MSSTYLES_LoadBitmap(PTHEME_CLASS tc, LPCWSTR lpFilename, BOOL *hasAlpha, BOOL *hasDefaultTransparentColour)
{
    return UXTHEME_LoadThemeBitmap(tc, lpFilename, hasAlpha, hasDefaultTransparentColour);
}

static inline BOOL
IsBlank(WCHAR Character)
{
    return Character == ' ' || Character == '\f' || Character == '\n' || Character == '\r' || Character == '\t' ||
           Character == '\v';
}

static BOOL
NextLong(LPCWSTR *Cursor, LPCWSTR End, LONG *Value)
{
    LPCWSTR Current = *Cursor;
    LONG Number = 0;
    BOOL Negative = FALSE;

    while (Current < End && *Current != '-' && (*Current < '0' || *Current > '9'))
        Current++;
    if (Current >= End)
        return FALSE;
    if (*Current == '-')
    {
        Negative = TRUE;
        Current++;
    }
    while (Current < End && *Current >= '0' && *Current <= '9')
        Number = Number * 10 + (*Current++ - '0');
    *Value = Negative ? -Number : Number;
    *Cursor = Current;
    return TRUE;
}

static BOOL
NextInt(LPCWSTR *Cursor, LPCWSTR End, int *Value)
{
    LONG Number;

    if (!NextLong(Cursor, End, &Number))
        return FALSE;
    *Value = (int)Number;
    return TRUE;
}

static BOOL
NextToken(LPCWSTR *Cursor, LPCWSTR End, LPWSTR Buffer, DWORD Size)
{
    LPCWSTR Current = *Cursor, First, Last;

    while (Current < End && (IsBlank(*Current) || *Current == ','))
        Current++;
    if (Current >= End)
        return FALSE;
    First = Current;
    while (Current < End && *Current != ',')
        Current++;
    Last = Current;
    while (Last > First && IsBlank(Last[-1]))
        Last--;
    lstrcpynW(Buffer, First, (int)min(Size, (DWORD)(Last - First) + 1));
    *Cursor = Current;
    return TRUE;
}

HRESULT
MSSTYLES_GetPropertyBool(PTHEME_PROPERTY tp, BOOL *pfVal)
{
    *pfVal = tp->lpValue[0] == 't' || tp->lpValue[0] == 'T';
    return S_OK;
}

HRESULT
MSSTYLES_GetPropertyColor(PTHEME_PROPERTY tp, COLORREF *pColor)
{
    LPCWSTR Cursor = tp->lpValue, End = tp->lpValue + tp->dwValueLen;
    int Red, Green, Blue;

    if (!NextInt(&Cursor, End, &Red) || !NextInt(&Cursor, End, &Green) || !NextInt(&Cursor, End, &Blue))
        return E_PROP_ID_UNSUPPORTED;
    *pColor = RGB(Red, Green, Blue);
    return S_OK;
}

static BOOL
ParseFont(LPCWSTR Value, LPCWSTR End, LOGFONTW *Font)
{
    LPCWSTR Cursor = Value;
    WCHAR Attribute[32];
    int Points;

    ZeroMemory(Font, sizeof(*Font));
    if (!NextToken(&Cursor, End, Font->lfFaceName, LF_FACESIZE) || !NextInt(&Cursor, End, &Points))
        return FALSE;
    Font->lfHeight = Points;
    Font->lfWeight = FW_REGULAR;
    Font->lfCharSet = DEFAULT_CHARSET;
    while (NextToken(&Cursor, End, Attribute, ARRAY_SIZE(Attribute)))
    {
        if (!lstrcmpiW(Attribute, L"bold"))
            Font->lfWeight = FW_BOLD;
        else if (!lstrcmpiW(Attribute, L"italic"))
            Font->lfItalic = TRUE;
        else if (!lstrcmpiW(Attribute, L"underline"))
            Font->lfUnderline = TRUE;
        else if (!lstrcmpiW(Attribute, L"strikeout"))
            Font->lfStrikeOut = TRUE;
    }
    return TRUE;
}

HRESULT
MSSTYLES_GetPropertyFont(PTHEME_PROPERTY tp, HDC hdc, LOGFONTW *pFont)
{
    HDC Screen;

    if (!ParseFont(tp->lpValue, tp->lpValue + tp->dwValueLen, pFont))
        return E_PROP_ID_UNSUPPORTED;
    Screen = hdc ? NULL : GetDC(NULL);
    pFont->lfHeight = -MulDiv(pFont->lfHeight, GetDeviceCaps(hdc ? hdc : Screen, LOGPIXELSY), 72);
    if (Screen)
        ReleaseDC(NULL, Screen);
    return S_OK;
}

HRESULT
MSSTYLES_GetPropertyInt(PTHEME_PROPERTY tp, int *piVal)
{
    LPCWSTR Cursor = tp->lpValue;

    return NextInt(&Cursor, tp->lpValue + tp->dwValueLen, piVal) ? S_OK : E_PROP_ID_UNSUPPORTED;
}

HRESULT
MSSTYLES_GetPropertyIntList(PTHEME_PROPERTY tp, INTLIST *pIntList)
{
    LPCWSTR Cursor = tp->lpValue, End = tp->lpValue + tp->dwValueLen;
    int Count = 0;

    while (Count < MAX_INTLIST_COUNT && NextInt(&Cursor, End, &pIntList->iValues[Count]))
        Count++;
    pIntList->iValueCount = Count;
    return S_OK;
}

HRESULT
MSSTYLES_GetPropertyPosition(PTHEME_PROPERTY tp, POINT *pPoint)
{
    LPCWSTR Cursor = tp->lpValue, End = tp->lpValue + tp->dwValueLen;
    int X, Y;

    if (!NextInt(&Cursor, End, &X) || !NextInt(&Cursor, End, &Y))
        return E_PROP_ID_UNSUPPORTED;
    pPoint->x = X;
    pPoint->y = Y;
    return S_OK;
}

HRESULT
MSSTYLES_GetPropertyString(PTHEME_PROPERTY tp, LPWSTR pszBuff, int cchMaxBuffChars)
{
    lstrcpynW(pszBuff, tp->lpValue, min((int)tp->dwValueLen + 1, cchMaxBuffChars));
    return S_OK;
}

HRESULT
MSSTYLES_GetPropertyRect(PTHEME_PROPERTY tp, RECT *pRect)
{
    LPCWSTR Cursor = tp->lpValue, End = tp->lpValue + tp->dwValueLen;

    NextLong(&Cursor, End, &pRect->left);
    NextLong(&Cursor, End, &pRect->top);
    NextLong(&Cursor, End, &pRect->right);
    return NextLong(&Cursor, End, &pRect->bottom) ? S_OK : E_PROP_ID_UNSUPPORTED;
}

HRESULT
MSSTYLES_GetPropertyMargins(PTHEME_PROPERTY tp, RECT *prc, MARGINS *pMargins)
{
    LPCWSTR Cursor = tp->lpValue, End = tp->lpValue + tp->dwValueLen;

    NextInt(&Cursor, End, &pMargins->cxLeftWidth);
    NextInt(&Cursor, End, &pMargins->cxRightWidth);
    NextInt(&Cursor, End, &pMargins->cyTopHeight);
    return NextInt(&Cursor, End, &pMargins->cyBottomHeight) ? S_OK : E_PROP_ID_UNSUPPORTED;
}
