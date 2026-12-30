/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A class opened with the light content colors is not drawn by a dark widget style
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../dll/win32/uxtheme/widgets.c"

#include <stdio.h>

#define FAKE_ENGINE ((HMODULE)(ULONG_PTR)0x1000)
#define FAKE_STYLE ((HLNTWIDGETSTYLE)(ULONG_PTR)0x2000)
#define FAKE_KEY ((HKEY)(ULONG_PTR)0x3000)
#define DARK_STYLE_TEXT RGB(0xf6, 0xf6, 0xf7)
#define LIGHT_STYLE_TEXT RGB(0x1c, 0x1c, 0x1c)

static DWORD SystemUsesLightTheme;
static COLORREF WidgetText;
static ULONG WidgetCalls;
static int Checks;
static int Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }

HMODULE UXTHEME_ThemeEngine(VOID) { return FAKE_ENGINE; }

static LONG LockDepth;

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { ++LockDepth; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { CHECK(LockDepth > 0); --LockDepth; }

int WINAPI
lstrcmpiW(LPCWSTR First, LPCWSTR Second)
{
    for (;; ++First, ++Second)
    {
        WCHAR A = (*First >= L'a' && *First <= L'z') ? *First - 32 : *First;
        WCHAR B = (*Second >= L'a' && *Second <= L'z') ? *Second - 32 : *Second;

        if (A != B || !A)
            return (int)A - (int)B;
    }
}

LPWSTR WINAPI
lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    LPWSTR Out = Target;

    while ((*Out++ = *Source++))
        ;
    return Target;
}

static HBRUSH FakeBrush;

HBRUSH WINAPI CreateSolidBrush(COLORREF Color) { return FakeBrush; }
int WINAPI FillRect(HDC Dc, const RECT *Rect, HBRUSH Brush) { return 1; }
BOOL WINAPI DeleteObject(HGDIOBJ Object) { return TRUE; }

BOOL
UXTHEME_EnginePart(PTHEME_CLASS ThemeClass, int PartId, int StateId, LNT_MSSTYLES_PART *Part)
{
    ZeroMemory(Part, sizeof(*Part));
    Part->AppName = ThemeClass->szAppName;
    Part->ClassName = ThemeClass->szClassName;
    Part->PartName = L"PushButton";
    Part->PartId = PartId;
    Part->StateId = StateId;
    Part->Dpi = ThemeClass->dpi;
    return TRUE;
}

static HRESULT WINAPI FakeOpen(HLNTWIDGETSTYLE *Style) { *Style = FAKE_STYLE; return S_OK; }
static VOID WINAPI FakeClose(HLNTWIDGETSTYLE Style) { }
static HRESULT WINAPI FakeDraw(HLNTWIDGETSTYLE Style, HDC Dc, const LNT_MSSTYLES_PART *Part, const RECT *Rect, const RECT *Clip) { ++WidgetCalls; return S_OK; }
static HRESULT WINAPI FakeColor(HLNTWIDGETSTYLE Style, const LNT_MSSTYLES_PART *Part, INT Property, COLORREF *Color) { ++WidgetCalls; *Color = WidgetText; return S_OK; }
static HRESULT WINAPI FakeSize(HLNTWIDGETSTYLE Style, const LNT_MSSTYLES_PART *Part, INT Kind, SIZE *Size) { ++WidgetCalls; Size->cx = Size->cy = 24; return S_OK; }
static HRESULT WINAPI FakeTransparent(HLNTWIDGETSTYLE Style, const LNT_MSSTYLES_PART *Part) { ++WidgetCalls; return S_OK; }

FARPROC WINAPI
GetProcAddress(HMODULE Module, LPCSTR Name)
{
    if (Module != FAKE_ENGINE)
        return NULL;
    if (!strcmp(Name, "LntThemeOpenActiveWidgetStyle")) return (FARPROC)FakeOpen;
    if (!strcmp(Name, "LntThemeCloseWidgetStyle")) return (FARPROC)FakeClose;
    if (!strcmp(Name, "LntThemeDrawWidgetPart")) return (FARPROC)FakeDraw;
    if (!strcmp(Name, "LntThemeGetWidgetPartColor")) return (FARPROC)FakeColor;
    if (!strcmp(Name, "LntThemeGetWidgetPartSize")) return (FARPROC)FakeSize;
    if (!strcmp(Name, "LntThemeIsWidgetPartTransparent")) return (FARPROC)FakeTransparent;
    return NULL;
}

LSTATUS WINAPI
RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Value, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    if (Key != HKEY_CURRENT_USER || lstrcmpiW(SubKey, LNT_THEME_KEY) || lstrcmpiW(Value, LNT_THEME_VALUE_WIDGETSTYLE))
        return ERROR_FILE_NOT_FOUND;
    if (*Size < sizeof(L"kvantum"))
        return ERROR_MORE_DATA;
    memcpy(Data, L"kvantum", sizeof(L"kvantum"));
    *Size = sizeof(L"kvantum");
    return ERROR_SUCCESS;
}

LSTATUS WINAPI
RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    if (Key != HKEY_CURRENT_USER || lstrcmpiW(SubKey, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"))
        return ERROR_FILE_NOT_FOUND;
    *Result = FAKE_KEY;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI
RegQueryValueExW(HKEY Key, LPCWSTR Value, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    if (Key != FAKE_KEY || lstrcmpiW(Value, L"SystemUsesLightTheme"))
        return ERROR_FILE_NOT_FOUND;
    *Type = REG_DWORD;
    *Size = sizeof(DWORD);
    *(DWORD *)Data = SystemUsesLightTheme;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }

static VOID
CheckClass(DWORD Light, COLORREF StyleText, PCWSTR AppName, BOOL ExpectWidget)
{
    BOOL DarkStyle = StyleText == DARK_STYLE_TEXT;
    THEME_CLASS Class;
    COLORREF Color = 0;
    SIZE Size = { 0, 0 };
    BOOL Transparent = FALSE;
    RECT Rect = { 0, 0, 80, 24 };

    ZeroMemory(&Class, sizeof(Class));
    lstrcpyW(Class.szAppName, AppName);
    lstrcpyW(Class.szClassName, L"BUTTON");
    Class.dpi = 96;
    SystemUsesLightTheme = Light;
    WidgetText = StyleText;
    UXTHEME_ReloadWidgets();
    CHECK(UXTHEME_WidgetStyleIsDark() == DarkStyle);
    WidgetCalls = 0;

    CHECK(UXTHEME_GetWidgetTextColor(&Class, BP_PUSHBUTTON, PBS_NORMAL, &Color) == ExpectWidget);
    CHECK(!ExpectWidget || Color == StyleText);
    CHECK(UXTHEME_DrawWidgetBackground(&Class, NULL, BP_PUSHBUTTON, PBS_NORMAL, &Rect) == ExpectWidget);
    CHECK(UXTHEME_GetWidgetPartSize(&Class, BP_PUSHBUTTON, PBS_NORMAL, TS_TRUE, &Size) == ExpectWidget);
    CHECK(UXTHEME_IsWidgetPartTransparent(&Class, BP_PUSHBUTTON, PBS_NORMAL, &Transparent) == ExpectWidget);
    CHECK(WidgetCalls == (ExpectWidget ? 4u : 0u));
    CHECK(UXTHEME_WidgetStyleIsDark() == DarkStyle);
    CHECK(LockDepth == 0);
}

int
main(void)
{
    CheckClass(0, DARK_STYLE_TEXT, L"ContentLight", FALSE);
    CheckClass(0, DARK_STYLE_TEXT, L"", TRUE);
    CheckClass(1, DARK_STYLE_TEXT, L"ContentLight", FALSE);
    CheckClass(1, DARK_STYLE_TEXT, L"", TRUE);
    CheckClass(0, LIGHT_STYLE_TEXT, L"ContentLight", TRUE);
    CheckClass(0, LIGHT_STYLE_TEXT, L"", TRUE);
    CheckClass(1, LIGHT_STYLE_TEXT, L"ContentLight", TRUE);
    CheckClass(1, LIGHT_STYLE_TEXT, L"", TRUE);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
