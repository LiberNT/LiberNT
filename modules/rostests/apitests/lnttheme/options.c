/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the user's theme settings work in every installed theme
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include <libernt/dwmframe.h>
#include <libernt/lnttheme.h>
#include <libernt/startpins.h>
#include "events.h"

#define MAX_THEMES 32
#define SavedOptionsKey LNT_THEME_KEY L"\\OptionsBeforeTest"

typedef struct _SAVED_SELECTION
{
    BOOL HadTheme;
    WCHAR Theme[MAX_PATH];
} SAVED_SELECTION;

static const PCWSTR OptionNames[] = { L"PanelAlignment", L"PanelLength",  L"PanelHeight",
                                      L"TrayPlacement",  L"SurfaceTint", L"BlurStrength",
                                      L"StartColumns",   L"StartRows",  L"AnimationDuration" };
static WCHAR Themes[MAX_THEMES][MAX_PATH];
static UINT ThemeCount;
static HRESULT(WINAPI *pEnumThemes)(LNT_ENUM_THEME_PROC, PVOID);
static HRESULT(WINAPI *pApply)(PCWSTR);
static HRESULT(WINAPI *pClearSelection)(VOID);
static HRESULT(WINAPI *pGetOption)(LNT_THEME_OPTION, PULONG);
static HRESULT(WINAPI *pSetOption)(LNT_THEME_OPTION, ULONG);
static HRESULT(WINAPI *pClearOption)(LNT_THEME_OPTION);
static HRESULT(WINAPI *pResetOptions)(VOID);
static HRESULT(WINAPI *pModeTheme)(BOOL, PWSTR, UINT);
static HRESULT(WINAPI *pPanel)(PLNT_PANEL_LAYOUT);
static HRESULT(WINAPI *pWidgetPanel)(PCWSTR, PLNT_PANEL_LAYOUT, PUINT);
static HRESULT(WINAPI *pLoadColors)(HLNTCOLORS *);
static VOID(WINAPI *pCloseColors)(HLNTCOLORS);
static HRESULT(WINAPI *pSchemeColor)(HLNTCOLORS, LNT_COLOR_SET, LNT_COLOR_STATE, LNT_COLOR_ROLE, COLORREF *);
static HRESULT(WINAPI *pOpenStyle)(DWORD, HLNTSTYLE *);
static VOID(WINAPI *pCloseStyle)(HLNTSTYLE);
static HRESULT(WINAPI *pStyleGlass)(HLNTSTYLE, PCWSTR, PULONG, PULONG);

static BOOL
LoadOptions(VOID)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");

#define LOAD(Pointer, Name) \
    Pointer = Engine ? (PVOID)GetProcAddress(Engine, Name) : NULL; \
    ok(Pointer != NULL, "lnttheme.dll misses " Name "\n"); \
    if (!Pointer) \
        return FALSE
    LOAD(pEnumThemes, "LntThemeEnumThemes");
    LOAD(pApply, "LntThemeApplyGlobalTheme");
    LOAD(pClearSelection, "LntThemeClearSelection");
    LOAD(pGetOption, "LntThemeGetOption");
    LOAD(pSetOption, "LntThemeSetOption");
    LOAD(pClearOption, "LntThemeClearOption");
    LOAD(pResetOptions, "LntThemeResetOptions");
    LOAD(pModeTheme, "LntThemeGetModeTheme");
    LOAD(pPanel, "LntThemeGetActivePanelLayout");
    LOAD(pWidgetPanel, "LntThemeGetActiveWidgetPanel");
    LOAD(pLoadColors, "LntThemeLoadActiveColorScheme");
    LOAD(pCloseColors, "LntThemeCloseColorScheme");
    LOAD(pSchemeColor, "LntThemeGetSchemeColor");
    LOAD(pOpenStyle, "LntThemeOpenActiveStyle");
    LOAD(pCloseStyle, "LntThemeCloseStyle");
    LOAD(pStyleGlass, "LntThemeGetStyleGlass");
#undef LOAD
    return TRUE;
}

static BOOL CALLBACK
CollectTheme(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context)
{
    if (Kind == LntThemeKindGlobal && ThemeCount < MAX_THEMES)
        lstrcpynW(Themes[ThemeCount++], Id, MAX_PATH);
    return TRUE;
}

static PCWSTR
ThemeName(PCWSTR Theme)
{
    return Theme ? Theme : L"no theme";
}

static VOID
SelectTheme(PCWSTR Theme)
{
    if (Theme)
        RegSetKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, REG_SZ, Theme,
                        (lstrlenW(Theme) + 1) * sizeof(WCHAR));
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL);
}

static VOID
WriteOption(PCWSTR Theme, LNT_THEME_OPTION Option, LONG Value)
{
    WCHAR Key[MAX_PATH * 2];

    wsprintfW(Key, L"%s\\%s", LNT_THEME_OPTIONS_KEY, Theme ? Theme : LNT_THEME_OPTIONS_NONE);
    if (Value < 0)
        RegDeleteKeyValueW(HKEY_CURRENT_USER, Key, OptionNames[Option]);
    else
        RegSetKeyValueW(HKEY_CURRENT_USER, Key, OptionNames[Option], REG_DWORD, &Value, sizeof(Value));
}

static BOOL
MoveOptions(PCWSTR From, PCWSTR To)
{
    LSTATUS Status;
    HKEY Source, Target;

    Status = RegOpenKeyExW(HKEY_CURRENT_USER, From, 0, KEY_READ, &Source);
    if (Status == ERROR_FILE_NOT_FOUND)
        return TRUE;
    if (Status != ERROR_SUCCESS)
        return FALSE;
    Status = RegCreateKeyExW(HKEY_CURRENT_USER, To, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Target, NULL);
    if (Status == ERROR_SUCCESS)
    {
        Status = RegCopyTreeW(Source, NULL, Target);
        RegCloseKey(Target);
    }
    RegCloseKey(Source);
    return Status == ERROR_SUCCESS && RegDeleteTreeW(HKEY_CURRENT_USER, From) == ERROR_SUCCESS;
}

static VOID
SaveSelection(SAVED_SELECTION *Saved)
{
    DWORD Size = sizeof(Saved->Theme);

    Saved->HadTheme = RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL,
                                   Saved->Theme, &Size) == ERROR_SUCCESS;
    ok(MoveOptions(LNT_THEME_OPTIONS_KEY, SavedOptionsKey), "The user's options could not be set aside\n");
}

static VOID
RestoreSelection(const SAVED_SELECTION *Saved)
{
    RegDeleteTreeW(HKEY_CURRENT_USER, LNT_THEME_OPTIONS_KEY);
    ok(MoveOptions(SavedOptionsKey, LNT_THEME_OPTIONS_KEY), "The user's options could not be put back\n");
    SelectTheme(Saved->HadTheme ? Saved->Theme : NULL);
}

static VOID
TestOptionStorage(VOID)
{
    ULONG Value = 77;
    UINT Option;

    ok(pGetOption(LntOptionCount, &Value) == E_INVALIDARG && pGetOption(LntOptionPanelHeight, NULL) == E_INVALIDARG &&
           pSetOption(LntOptionCount, 0) == E_INVALIDARG && pClearOption(LntOptionCount) == E_INVALIDARG,
       "An unknown option or a missing value was accepted\n");
    ok(pSetOption(LntOptionPanelAlignment, 3) == E_INVALIDARG && pSetOption(LntOptionPanelLength, 2) == E_INVALIDARG &&
           pSetOption(LntOptionPanelHeight, LNT_PANEL_HEIGHT_MIN - 1) == E_INVALIDARG &&
           pSetOption(LntOptionPanelHeight, LNT_PANEL_HEIGHT_MAX + 1) == E_INVALIDARG &&
           pSetOption(LntOptionTrayPlacement, 3) == E_INVALIDARG &&
           pSetOption(LntOptionSurfaceTint, LntSurfaceTintCount) == E_INVALIDARG &&
           pSetOption(LntOptionBlurStrength, LNT_BLUR_STRENGTH_MAX + 1) == E_INVALIDARG,
       "A value outside its range was accepted\n");
    for (Option = 0; Option < LntOptionCount; Option++)
    {
        Value = 77;
        ok(pGetOption((LNT_THEME_OPTION)Option, &Value) == S_FALSE && Value == 77, "Option %u was set to %lu\n", Option,
           Value);
    }
    SelectTheme(L"org.lnttest.first");
    ok(pSetOption(LntOptionPanelHeight, 72) == S_OK, "The height was not stored\n");
    ok(pGetOption(LntOptionPanelHeight, &Value) == S_OK && Value == 72, "The height reads %lu\n", Value);
    SelectTheme(L"org.lnttest.second");
    ok(pGetOption(LntOptionPanelHeight, &Value) == S_FALSE, "Another theme got the first theme's height %lu\n", Value);
    ok(pSetOption(LntOptionPanelHeight, 50) == S_OK, "The second height was not stored\n");
    SelectTheme(NULL);
    ok(pGetOption(LntOptionPanelHeight, &Value) == S_FALSE, "No theme got a theme's height %lu\n", Value);
    SelectTheme(L"org.lnttest.first");
    ok(pGetOption(LntOptionPanelHeight, &Value) == S_OK && Value == 72, "The first theme's height became %lu\n", Value);
    ok(pClearOption(LntOptionPanelHeight) == S_OK && pGetOption(LntOptionPanelHeight, &Value) == S_FALSE &&
           pClearOption(LntOptionPanelHeight) == S_FALSE, "The height was not cleared\n");
    WriteOption(L"org.lnttest.first", LntOptionPanelHeight, 4000);
    ok(pGetOption(LntOptionPanelHeight, &Value) == S_FALSE, "A damaged height of %lu was used\n", Value);
    SelectTheme(L"org.lnttest.second");
    ok(pResetOptions() == S_OK && pGetOption(LntOptionPanelHeight, &Value) == S_FALSE && pResetOptions() == S_FALSE,
       "The options were not reset\n");
    SelectTheme(L"org.lnttest.first");
    ok(pResetOptions() == S_OK, "The reset of one theme removed the other theme's options\n");
}

static VOID
CheckPanels(PCWSTR Theme, LONG Alignment, LONG Length, LONG Height, LONG Tray, const LNT_PANEL_LAYOUT *Own,
            HRESULT OwnResult, BOOL OwnSplit)
{
    const BOOL Changed = Alignment >= 0 || Length >= 0 || Height >= 0;
    LNT_PANEL_LAYOUT Panel = { 0 }, Corner = { 0 };
    HRESULT Result;
    UINT Index = 9;
    INT Expected;

    WriteOption(Theme, LntOptionPanelAlignment, Alignment);
    WriteOption(Theme, LntOptionPanelLength, Length);
    WriteOption(Theme, LntOptionPanelHeight, Height);
    WriteOption(Theme, LntOptionTrayPlacement, Tray);
    winetest_push_context("%ls align %ld length %ld height %ld tray %ld", ThemeName(Theme), Alignment, Length, Height,
                          Tray);
    Result = pPanel(&Panel);
    if (!Changed)
    {
        ok(Result == OwnResult, "The panel gave 0x%lx instead of 0x%lx\n", Result, OwnResult);
        ok(Result != S_OK || !memcmp(&Panel, Own, sizeof(Panel)), "The theme's own panel changed\n");
    }
    else
    {
        Expected = Height >= 0 ? Height : OwnResult == S_OK && Own->Height > 0 ? Own->Height : LNT_PANEL_HEIGHT_DEFAULT;
        ok(Result == S_OK && LntPanelIsDock(&Panel) && (Panel.Flags & LNT_PANEL_CUSTOMIZED),
           "The changed panel gave 0x%lx with flags 0x%lx\n", Result, Panel.Flags);
        ok(Panel.Height == Expected, "The panel is %d high instead of %d\n", Panel.Height, Expected);
        ok(Alignment < 0 || Panel.Alignment == (LNT_PANEL_ALIGNMENT)Alignment, "The panel is aligned %d\n",
           Panel.Alignment);
        ok(Length < 0 || Panel.LengthMode == (LNT_PANEL_LENGTH)Length, "The panel's length mode is %d\n",
           Panel.LengthMode);
        ok((Panel.Flags & LNT_PANEL_THEME_DOCK) == (Own->Flags & LNT_PANEL_THEME_DOCK),
           "The theme's own design changed with the user's panel\n");
    }
    if (Result == S_OK && LntPanelIsDock(&Panel))
    {
        Result = pWidgetPanel(L"org.kde.plasma.systemtray", &Corner, &Index);
        if (Tray == LntTrayJoined)
            ok(Result == S_OK && Index == 0, "The joined tray is in panel %u, 0x%lx\n", Index, Result);
        else if (Tray > 0)
            ok(Result == S_OK && Index != 0, "The separate tray is in panel %u, 0x%lx\n", Index, Result);
        else
            ok((Result == S_OK && Index != 0) == OwnSplit, "The tray moved to panel %u, 0x%lx\n", Index, Result);
        if (Result == S_OK && Index != 0)
        {
            if (Panel.Alignment == LntPanelAlignCenter)
                ok(Tray < 0 || Corner.Alignment == (Tray == LntTrayLeftCorner ? LntPanelAlignLeft : LntPanelAlignRight),
                   "The tray is aligned %d\n", Corner.Alignment);
            else
                ok(Corner.Alignment == (Panel.Alignment == LntPanelAlignLeft ? LntPanelAlignRight : LntPanelAlignLeft),
                   "The tray is aligned %d, over the taskbar at %d\n", Corner.Alignment, Panel.Alignment);
            ok(Corner.Height == Panel.Height || !Changed, "The tray is %d high beside a panel of %d\n", Corner.Height,
               Panel.Height);
        }
    }
    winetest_pop_context();
}

static VOID
TestPanelOptions(PCWSTR Theme)
{
    static const LONG Heights[] = { -1, LNT_PANEL_HEIGHT_MIN, LNT_PANEL_HEIGHT_MAX };
    LNT_PANEL_LAYOUT Own = { 0 }, Tray;
    HRESULT OwnResult;
    BOOL OwnSplit;
    UINT Index = 0;
    LONG Alignment, Length, Place, Height;

    SelectTheme(Theme);
    OwnResult = pPanel(&Own);
    OwnSplit = pWidgetPanel(L"org.kde.plasma.systemtray", &Tray, &Index) == S_OK && Index != 0;
    ok(!(Own.Flags & LNT_PANEL_CUSTOMIZED), "%ls starts with a changed panel\n", ThemeName(Theme));
    for (Alignment = -1; Alignment <= LntPanelAlignRight; Alignment++)
        for (Length = -1; Length <= LntPanelLengthFit; Length++)
            for (Place = -1; Place <= LntTrayLeftCorner; Place++)
                for (Height = 0; Height < (LONG)_countof(Heights); Height++)
                    CheckPanels(Theme, Alignment, Length, Heights[Height], Place, &Own, OwnResult, OwnSplit);
    CheckPanels(Theme, -1, -1, -1, -1, &Own, OwnResult, OwnSplit);
}

static BOOL
WindowColor(COLORREF *Color)
{
    HLNTCOLORS Colors = NULL;
    BOOL Found = pLoadColors(&Colors) == S_OK && Colors &&
                 pSchemeColor(Colors, LntColorSetWindow, LntColorStateActive, LntBackgroundNormal, Color) == S_OK;

    if (Colors)
        pCloseColors(Colors);
    return Found;
}

static INT
Spread(COLORREF Color)
{
    INT Low = min(min(GetRValue(Color), GetGValue(Color)), GetBValue(Color));

    return max(max(GetRValue(Color), GetGValue(Color)), GetBValue(Color)) - Low;
}

static VOID
TestLookOptions(PCWSTR Theme)
{
    COLORREF Own, Tinted[LntSurfaceTintCount], Again, Red, Azure, Green;
    HLNTSTYLE Style = NULL;
    ULONG Blur, Changed, Saturation;
    INT Tint, Other;

    if (pApply(Theme) != S_OK)
    {
        ok(0, "%ls could not be applied\n", Theme);
        return;
    }
    winetest_push_context("%ls", Theme);
    if (WindowColor(&Own))
    {
        for (Tint = LntSurfaceTintOff; Tint < LntSurfaceTintCount; Tint++)
        {
            WriteOption(Theme, LntOptionSurfaceTint, Tint);
            ok(WindowColor(&Tinted[Tint]), "The colours did not load with tint %d\n", Tint);
        }
        ok(Spread(Tinted[LntSurfaceTintOff]) <= 1, "Without tint the window is 0x%06lx\n", Tinted[LntSurfaceTintOff]);
        for (Tint = LntSurfaceTintOff + 1; Tint < LntSurfaceTintCount; Tint++)
        {
            ok(Spread(Tinted[Tint]) > 1, "Tint %d leaves the window grey at 0x%06lx\n", Tint, Tinted[Tint]);
            for (Other = LntSurfaceTintOff; Other < Tint; Other++)
                ok(Tinted[Tint] != Tinted[Other], "Tints %d and %d both give 0x%06lx\n", Other, Tint, Tinted[Tint]);
        }
        Red = Tinted[LntSurfaceTintRed];
        Azure = Tinted[LntSurfaceTintAzure];
        Green = Tinted[LntSurfaceTintGreen];
        ok(GetRValue(Red) > GetGValue(Red) && GetRValue(Red) > GetBValue(Red), "The red tint is 0x%06lx\n", Red);
        ok(GetBValue(Azure) > GetRValue(Azure) && GetBValue(Azure) > GetGValue(Azure), "The azure tint is 0x%06lx\n",
           Azure);
        ok(GetGValue(Green) > GetRValue(Green) && GetGValue(Green) > GetBValue(Green), "The green tint is 0x%06lx\n",
           Green);
        WriteOption(Theme, LntOptionSurfaceTint, -1);
        ok(WindowColor(&Again) && Again == Own, "The window stayed 0x%06lx instead of 0x%06lx\n", Again, Own);
    }
    if (pOpenStyle(0, &Style) == S_OK && Style)
    {
        if (pStyleGlass(Style, L"widgets/panel-background", &Blur, &Saturation) == S_OK)
        {
            WriteOption(Theme, LntOptionBlurStrength, 0);
            ok(pStyleGlass(Style, L"widgets/panel-background", &Changed, &Saturation) == S_OK && Changed == Blur,
               "Without blur the taskbar reports %lu instead of the theme's %lu\n", Changed, Blur);
            WriteOption(Theme, LntOptionBlurStrength, 200);
            ok(pStyleGlass(Style, L"widgets/panel-background", &Changed, &Saturation) == S_OK && Changed == Blur,
               "At double blur the taskbar reports %lu instead of the theme's %lu\n", Changed, Blur);
            WriteOption(Theme, LntOptionBlurStrength, -1);
        }
        pCloseStyle(Style);
    }
    winetest_pop_context();
}

static VOID
TestAnimationDuration(VOID)
{
    HWND Desktop = GetDesktopWindow();
    HANDLE Before = GetPropW(Desktop, DWM_PROP_ANIMATION_SCALE);
    UINT Index;

    ok(DwmScaleAnimation(200, 0) == 200 && DwmScaleAnimation(200, 50) == 100 && DwmScaleAnimation(200, 200) == 400 &&
           DwmScaleAnimation(200, DWM_ANIMATION_SCALE_MIN - 1) == 200 &&
           DwmScaleAnimation(200, DWM_ANIMATION_SCALE_MAX + 1) == 200, "The animation durations scale wrongly\n");
    ok(DwmScaleTransitionUnits(56, 50) == 28 && DwmScaleTransitionUnits(200, 200) == 255 &&
           DwmScaleTransitionUnits(1, 50) == 1 && DwmScaleTransitionUnits(0, 200) == 0,
       "The packed animation durations scale wrongly\n");
    for (Index = 0; Index <= ThemeCount; Index++)
    {
        PCWSTR Theme = Index < ThemeCount ? Themes[Index] : NULL;
        ULONG_PTR Scale;

        SelectTheme(Theme);
        ok(pSetOption(LntOptionAnimationDuration, 50) == S_OK, "%ls: no animation speed\n", ThemeName(Theme));
        Scale = (ULONG_PTR)GetPropW(Desktop, DWM_PROP_ANIMATION_SCALE);
        ok(Scale == 50, "%ls: the compositor got %lu percent\n", ThemeName(Theme), (ULONG)Scale);
        ok(pClearOption(LntOptionAnimationDuration) == S_OK && !GetPropW(Desktop, DWM_PROP_ANIMATION_SCALE),
           "%ls: the theme's own speed did not come back\n", ThemeName(Theme));
    }
    if (Before)
        SetPropW(Desktop, DWM_PROP_ANIMATION_SCALE, Before);
}

static VOID
TestBlurStrength(VOID)
{
    static const ULONG Strengths[] = { 0, LNT_BLUR_STRENGTH_MAX };
    HWND Desktop = GetDesktopWindow();
    HANDLE Before = GetPropW(Desktop, DWM_PROP_BLUR_SCALE);
    UINT Index, Strength;

    ok(DwmScaleBlur(20, 0) == 20 && DwmScaleBlur(20, DWM_BLUR_SCALE(0)) == 0 &&
           DwmScaleBlur(20, DWM_BLUR_SCALE(50)) == 10 && DwmScaleBlur(20, DWM_BLUR_SCALE(DWM_BLUR_SCALE_MAX)) == 40 &&
           DwmScaleBlur(20, DWM_BLUR_SCALE(DWM_BLUR_SCALE_MAX) + 1) == 20,
       "The blur radii scale wrongly\n");
    for (Index = 0; Index <= ThemeCount; Index++)
    {
        PCWSTR Theme = Index < ThemeCount ? Themes[Index] : NULL;
        ULONG_PTR Scale;

        SelectTheme(Theme);
        for (Strength = 0; Strength < _countof(Strengths); Strength++)
        {
            ok(pSetOption(LntOptionBlurStrength, Strengths[Strength]) == S_OK, "%ls: no blur strength %lu\n",
               ThemeName(Theme), Strengths[Strength]);
            Scale = (ULONG_PTR)GetPropW(Desktop, DWM_PROP_BLUR_SCALE);
            ok(Scale == DWM_BLUR_SCALE(Strengths[Strength]), "%ls: the compositor got %lu for %lu percent\n",
               ThemeName(Theme), (ULONG)Scale, Strengths[Strength]);
        }
        ok(pClearOption(LntOptionBlurStrength) == S_OK && !GetPropW(Desktop, DWM_PROP_BLUR_SCALE),
           "%ls: the theme's own blur did not come back\n", ThemeName(Theme));
    }
    if (Before)
        SetPropW(Desktop, DWM_PROP_BLUR_SCALE, Before);
}

static VOID
ModeFixture(BOOL Install)
{
    static const PCWSTR Folders[] = { L"", L"\\plasma", L"\\plasma\\look-and-feel",
                                      L"\\plasma\\look-and-feel\\org.lnttest.light",
                                      L"\\plasma\\look-and-feel\\org.lnttest.light\\contents",
                                      L"\\plasma\\look-and-feel\\org.lnttest.dark",
                                      L"\\plasma\\look-and-feel\\org.lnttest.dark\\contents" };
    static const char Defaults[] = "[LiberNT:Mode]\nLight=org.lnttest.light\nDark=org.lnttest.dark\n";
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    UINT Index;

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    for (Index = 0; Install && Index < _countof(Folders); Index++)
    {
        wsprintfW(Path, L"%s%s", Root, Folders[Index]);
        CreateDirectoryW(Path, NULL);
    }
    for (Index = 4; Index < _countof(Folders); Index += 2)
    {
        wsprintfW(Path, L"%s%s\\defaults", Root, Folders[Index]);
        if (Install)
        {
            HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
            DWORD Written = 0;

            ok(File != INVALID_HANDLE_VALUE, "%ls was not created: %lu\n", Path, GetLastError());
            if (File == INVALID_HANDLE_VALUE)
                continue;
            ok(WriteFile(File, Defaults, sizeof(Defaults) - 1, &Written, NULL) && Written == sizeof(Defaults) - 1,
               "%ls was not written\n", Path);
            CloseHandle(File);
        }
        else
            DeleteFileW(Path);
    }
    for (Index = _countof(Folders); !Install && Index-- > 0;)
    {
        wsprintfW(Path, L"%s%s", Root, Folders[Index]);
        RemoveDirectoryW(Path);
    }
}

static VOID
TestThemeModes(VOID)
{
    WCHAR Light[MAX_PATH], Dark[MAX_PATH];
    ULONG Value = 0;
    UINT Index;

    SelectTheme(NULL);
    ok(pModeTheme(FALSE, Light, _countof(Light)) == S_FALSE, "No theme has a light version\n");
    ModeFixture(TRUE);
    SelectTheme(L"org.lnttest.light");
    ok(pModeTheme(FALSE, NULL, 1) == E_INVALIDARG && pModeTheme(FALSE, Light, 0) == E_INVALIDARG &&
           pModeTheme(FALSE, Light, 4) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "A bad buffer was accepted\n");
    ok(pModeTheme(FALSE, Light, _countof(Light)) == S_OK && !lstrcmpW(Light, L"org.lnttest.light") &&
           pModeTheme(TRUE, Dark, _countof(Dark)) == S_OK && !lstrcmpW(Dark, L"org.lnttest.dark"),
       "The theme does not name its two versions\n");
    ok(pSetOption(LntOptionPanelHeight, 72) == S_OK, "The height was not stored\n");
    SelectTheme(L"org.lnttest.dark");
    ok(pGetOption(LntOptionPanelHeight, &Value) == S_OK && Value == 72, "The dark version has height %lu\n", Value);
    ok(pResetOptions() == S_OK, "The dark version's options were not reset\n");
    SelectTheme(L"org.lnttest.light");
    ok(pGetOption(LntOptionPanelHeight, &Value) == S_FALSE, "The reset in the dark version left the light version's height\n");
    ModeFixture(FALSE);
    for (Index = 0; Index < ThemeCount; Index++)
    {
        HRESULT First, Second;

        SelectTheme(Themes[Index]);
        First = pModeTheme(FALSE, Light, _countof(Light));
        Second = pModeTheme(TRUE, Dark, _countof(Dark));
        ok(First == Second && (First == S_FALSE || !lstrcmpiW(Light, Themes[Index]) || !lstrcmpiW(Dark, Themes[Index])),
           "%ls is not one of its own versions\n", Themes[Index]);
    }
}

static VOID
TestStatusBars(VOID)
{
    static const PCWSTR Names[] = { L"org.libernt.earzu", L"org.libernt.earzudark", L"org.kde.breeze.desktop",
                                    L"org.kde.breezedark.desktop" };
    static const INT Parts[] = { SP_PANE, SP_GRIPPERPANE };
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    HRESULT(WINAPI *pOpen)(HLNTWIDGETSTYLE *) = (void *)GetProcAddress(Engine, "LntThemeOpenActiveWidgetStyle");
    HRESULT(WINAPI *pDraw)(HLNTWIDGETSTYLE, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *) =
        (void *)GetProcAddress(Engine, "LntThemeDrawWidgetPart");
    VOID(WINAPI *pClose)(HLNTWIDGETSTYLE) = (void *)GetProcAddress(Engine, "LntThemeCloseWidgetStyle");
    VOID(WINAPI *pReload)(VOID) = (void *)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), "ThemeDwmReloadWidgets");
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 40, -20, 1, 32, BI_RGB } };
    RECT Rect = { 0, 0, 40, 20 };
    HDC Memory = CreateCompatibleDC(NULL);
    ULONG *Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);

    for (UINT Index = 0; Index < _countof(Names); Index++)
    {
        HLNTWIDGETSTYLE Style = NULL;
        HLNTCOLORS Colors = NULL;
        COLORREF Window = 0;

        ok(pApply(Names[Index]) == S_OK, "%ls could not be applied\n", Names[Index]);
        ok(pLoadColors(&Colors) == S_OK && pOpen(&Style) == S_OK, "%ls could not be opened\n", Names[Index]);
        if (Colors && Style)
        {
            pSchemeColor(Colors, LntColorSetWindow, LntColorStateActive, LntBackgroundNormal, &Window);
            for (UINT Part = 0; Part < _countof(Parts); Part++)
            {
                LNT_MSSTYLES_PART Pane = { NULL, L"STATUS", NULL, NULL, Parts[Part], 0, 96 };
                HRESULT Result;

                FillRect(Memory, &Rect, GetStockObject(WHITE_BRUSH));
                Result = pDraw(Style, Memory, &Pane, &Rect, NULL);
                ok(Result == S_OK && GetPixel(Memory, 20, 10) == Window && GetPixel(Memory, 0, 0) == Window,
                   "%ls draws status bar part %d (0x%08lx) as 0x%06lx instead of the window colour 0x%06lx\n",
                   Names[Index], Parts[Part], Result, GetPixel(Memory, 20, 10), Window);
            }
            pReload();
            HTHEME Theme = OpenThemeData(NULL, L"STATUS");
            ok(Theme != NULL, "%ls has no status bar theme data\n", Names[Index]);
            for (UINT Part = 0; Theme && Part < _countof(Parts); Part++)
            {
                HRESULT Result;

                FillRect(Memory, &Rect, GetStockObject(WHITE_BRUSH));
                Result = DrawThemeBackground(Theme, Memory, Parts[Part], 0, &Rect, NULL);
                ok(Result == S_OK && GetPixel(Memory, 20, 10) == Window && GetPixel(Memory, 0, 0) == Window,
                   "%ls: DrawThemeBackground draws status bar part %d (0x%08lx) as 0x%06lx instead of 0x%06lx\n",
                   Names[Index], Parts[Part], Result, GetPixel(Memory, 20, 10), Window);
            }
            if (Theme)
                CloseThemeData(Theme);
        }
        if (Style)
            pClose(Style);
        if (Colors)
            pCloseColors(Colors);
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
}

START_TEST(lntoptions)
{
    SAVED_SELECTION Saved;
    UINT Index;

    if (!LoadOptions())
        return;
    pEnumThemes(CollectTheme, NULL);
    ok(ThemeCount >= 5, "Only %u themes are installed\n", ThemeCount);
    SaveSelection(&Saved);
    TestStatusBars();
    pClearSelection();
    TestOptionStorage();
    TestPanelOptions(NULL);
    for (Index = 0; Index < ThemeCount; Index++)
        TestPanelOptions(Themes[Index]);
    for (Index = 0; Index < ThemeCount; Index++)
        TestLookOptions(Themes[Index]);
    if (!Saved.HadTheme)
        pClearSelection();
    TestAnimationDuration();
    TestBlurStrength();
    TestThemeModes();
    RestoreSelection(&Saved);
    if (Saved.HadTheme)
        pApply(Saved.Theme);
}

static VOID
RefreshTaskbar(HWND Taskbar)
{
    HWND Secondary = NULL;

    SetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD, (HANDLE)(ULONG_PTR)(GetTickCount() | 1));
    SendMessageW(Taskbar, WM_THEMECHANGED, 0, 0);
    while ((Secondary = FindWindowExW(NULL, Secondary, L"Shell_SecondaryTrayWnd", NULL)) != NULL)
        SendMessageW(Secondary, WM_THEMECHANGED, 0, 0);
    RemovePropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD);
}

static HWND
FindTray(HWND Taskbar)
{
    HWND Tray = FindWindowExW(Taskbar, NULL, L"TrayNotifyWnd", NULL), Panel = NULL;

    while (!Tray && (Panel = FindWindowExW(NULL, Panel, NULL, NULL)) != NULL)
        Tray = FindWindowExW(Panel, NULL, L"TrayNotifyWnd", NULL);
    return Tray;
}

static VOID
CheckTaskbar(HWND Taskbar, PCWSTR Theme, LONG Alignment, LONG Length, LONG Height, LONG Place)
{
    const INT Scale = GetDpiForWindow(Taskbar), Gap = MulDiv(8, Scale, 96);
    MONITORINFO Monitor = { sizeof(Monitor) };
    RECT Bar, Tray, Start, Common;
    HWND TrayWindow, StartWindow;

    WriteOption(Theme, LntOptionPanelAlignment, Alignment);
    WriteOption(Theme, LntOptionPanelLength, Length);
    WriteOption(Theme, LntOptionPanelHeight, Height);
    WriteOption(Theme, LntOptionTrayPlacement, Place);
    RefreshTaskbar(Taskbar);
    winetest_push_context("%ls align %ld length %ld height %ld tray %ld", ThemeName(Theme), Alignment, Length, Height,
                          Place);
    GetMonitorInfoW(MonitorFromWindow(Taskbar, MONITOR_DEFAULTTOPRIMARY), &Monitor);
    GetWindowRect(Taskbar, &Bar);
    StartWindow = FindWindowExW(Taskbar, NULL, L"Button", NULL);
    TrayWindow = FindTray(Taskbar);
    ok(StartWindow && GetWindowRect(StartWindow, &Start) && IntersectRect(&Common, &Start, &Bar) &&
           EqualRect(&Common, &Start), "The Start button %s is outside the taskbar %s\n", wine_dbgstr_rect(&Start),
       wine_dbgstr_rect(&Bar));
    ok(TrayWindow && GetWindowRect(TrayWindow, &Tray) && IntersectRect(&Common, &Tray, &Monitor.rcMonitor) &&
           EqualRect(&Common, &Tray), "The tray %s is outside the screen\n", wine_dbgstr_rect(&Tray));
    ok(Bar.bottom - Bar.top == MulDiv(Height, Scale, 96), "The taskbar is %ld high\n", Bar.bottom - Bar.top);
    if (Length == LntPanelLengthFill)
        ok(Bar.left == Monitor.rcMonitor.left && Bar.right == Monitor.rcMonitor.right &&
               Bar.bottom == Monitor.rcMonitor.bottom, "The full bar is %s\n", wine_dbgstr_rect(&Bar));
    else if (Bar.bottom < Monitor.rcMonitor.bottom)
    {
        if (Alignment == LntPanelAlignLeft)
            ok(Bar.left == Monitor.rcMonitor.left + Gap, "The left dock is %s\n", wine_dbgstr_rect(&Bar));
        else if (Alignment == LntPanelAlignRight)
            ok(Bar.right == Monitor.rcMonitor.right - Gap, "The right dock is %s\n", wine_dbgstr_rect(&Bar));
        else
            ok(abs((INT)(Bar.left + Bar.right - Monitor.rcMonitor.left - Monitor.rcMonitor.right)) <= 1,
               "The centred dock is %s\n", wine_dbgstr_rect(&Bar));
    }
    else
        ok(0, "The dock %s does not float\n", wine_dbgstr_rect(&Bar));
    ok((GetAncestor(TrayWindow, GA_ROOT) == Taskbar) == (Place == LntTrayJoined), "The tray is in the wrong panel\n");
    ok(!IntersectRect(&Common, &Tray, &Start), "The tray %s covers the Start button %s\n", wine_dbgstr_rect(&Tray),
       wine_dbgstr_rect(&Start));
    if (Place != LntTrayJoined)
    {
        const BOOL Left = Alignment == LntPanelAlignCenter ? Place == LntTrayLeftCorner : Alignment == LntPanelAlignRight;

        ok(Left ? Tray.left - Monitor.rcMonitor.left <= MulDiv(32, Scale, 96)
                : Monitor.rcMonitor.right - Tray.right <= MulDiv(32, Scale, 96),
           "The tray %s is not in the %s corner\n", wine_dbgstr_rect(&Tray), Left ? "left" : "right");
    }
    winetest_pop_context();
}

static VOID
CheckSecondaryTaskbar(HWND Taskbar, PCWSTR Theme, LONG Alignment, LONG Length, LONG Height, LONG Place)
{
    const INT Scale = GetDpiForWindow(Taskbar), Gap = MulDiv(8, Scale, 96), Thick = MulDiv(Height, Scale, 96);
    MONITORINFO Monitor = { sizeof(Monitor) };
    RECT Bar, Start, Tasks, Clock, Common;
    HWND StartWindow, TasksWindow, ClockWindow;
    INT Band = Thick;

    winetest_push_context("second taskbar %ls align %ld length %ld height %ld tray %ld", ThemeName(Theme), Alignment,
                          Length, Height, Place);
    GetMonitorInfoW(MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONEAREST), &Monitor);
    GetWindowRect(Taskbar, &Bar);
    StartWindow = FindWindowExW(Taskbar, NULL, L"Button", NULL);
    TasksWindow = FindWindowExW(Taskbar, NULL, L"MSTaskSwWClass", NULL);
    ClockWindow = FindWindowExW(Taskbar, NULL, L"TrayClockWClass", NULL);
    ok(Bar.bottom - Bar.top == Thick, "The taskbar is %ld high instead of %d\n", Bar.bottom - Bar.top, Thick);
    if (Length == LntPanelLengthFill)
        ok(Bar.left == Monitor.rcMonitor.left && Bar.right == Monitor.rcMonitor.right &&
               Bar.bottom == Monitor.rcMonitor.bottom, "The full bar is %s\n", wine_dbgstr_rect(&Bar));
    else
    {
        Band += 2 * Gap;
        ok(Bar.bottom == Monitor.rcMonitor.bottom - Gap, "The dock %s does not float\n", wine_dbgstr_rect(&Bar));
        if (Alignment == LntPanelAlignLeft)
            ok(Bar.left == Monitor.rcMonitor.left + Gap, "The left dock is %s\n", wine_dbgstr_rect(&Bar));
        else if (Alignment == LntPanelAlignRight)
            ok(Bar.right == Monitor.rcMonitor.right - Gap, "The right dock is %s\n", wine_dbgstr_rect(&Bar));
        else
            ok(abs((INT)(Bar.left + Bar.right - Monitor.rcMonitor.left - Monitor.rcMonitor.right)) <= 1,
               "The centred dock is %s\n", wine_dbgstr_rect(&Bar));
    }
    ok(Monitor.rcWork.bottom == Monitor.rcMonitor.bottom - Band, "The work area ends at %ld, not %ld\n",
       Monitor.rcWork.bottom, Monitor.rcMonitor.bottom - Band);
    ok(StartWindow && GetWindowRect(StartWindow, &Start) && IntersectRect(&Common, &Start, &Bar) &&
           EqualRect(&Common, &Start), "The Start button %s is outside the taskbar %s\n", wine_dbgstr_rect(&Start),
       wine_dbgstr_rect(&Bar));
    if (TasksWindow && GetWindowRect(TasksWindow, &Tasks) && !IsRectEmpty(&Tasks))
        ok(Tasks.left >= Start.right && Tasks.right <= Bar.right, "The buttons %s are outside the taskbar %s\n",
           wine_dbgstr_rect(&Tasks), wine_dbgstr_rect(&Bar));
    if (ClockWindow && IsWindowVisible(ClockWindow) && GetWindowRect(ClockWindow, &Clock))
    {
        const BOOL Left = Alignment == LntPanelAlignCenter ? Place == LntTrayLeftCorner : Alignment == LntPanelAlignRight;

        ok(IntersectRect(&Common, &Clock, &Bar) && EqualRect(&Common, &Clock), "The clock %s is outside the taskbar %s\n",
           wine_dbgstr_rect(&Clock), wine_dbgstr_rect(&Bar));
        ok(!IntersectRect(&Common, &Clock, &Start), "The clock %s covers the Start button %s\n", wine_dbgstr_rect(&Clock),
           wine_dbgstr_rect(&Start));
        if (Length == LntPanelLengthFill && Place != LntTrayJoined)
            ok(Left ? Clock.left == Bar.left : Clock.right == Bar.right, "The clock %s is not in the %s corner\n",
               wine_dbgstr_rect(&Clock), Left ? "left" : "right");
    }
    else
        ok(ClockWindow == NULL, "The clock is hidden\n");
    winetest_pop_context();
}

static BOOL CALLBACK
MinimizeWindow(HWND Window, LPARAM Context)
{
    if (IsWindowVisible(Window) && (GetWindowLongW(Window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION)
        ShowWindow(Window, SW_FORCEMINIMIZE);
    return TRUE;
}

START_TEST(lntoptionstaskbar)
{
    HWND Taskbar = FindWindowW(L"Shell_TrayWnd", NULL);
    SAVED_SELECTION Saved;
    LONG Alignment, Length, Place;
    UINT Index;

    if (!Taskbar)
    {
        skip("No taskbar is running\n");
        return;
    }
    if (!LoadOptions())
        return;
    pEnumThemes(CollectTheme, NULL);
    SaveSelection(&Saved);
    EnumWindows(MinimizeWindow, 0);
    for (Index = 0; Index <= ThemeCount; Index++)
    {
        PCWSTR Theme = Index < ThemeCount ? Themes[Index] : NULL;

        ok((Theme ? pApply(Theme) : pClearSelection()) == S_OK, "%ls could not be applied\n", ThemeName(Theme));
        for (Alignment = LntPanelAlignLeft; Alignment <= LntPanelAlignRight; Alignment++)
            for (Length = LntPanelLengthFill; Length <= LntPanelLengthFit; Length++)
                for (Place = LntTrayJoined; Place <= LntTrayLeftCorner; Place++)
                {
                    HWND Secondary = NULL;

                    CheckTaskbar(Taskbar, Theme, Alignment, Length, Place == LntTrayRightCorner ? 72 : 60, Place);
                    while ((Secondary = FindWindowExW(NULL, Secondary, L"Shell_SecondaryTrayWnd", NULL)) != NULL)
                        CheckSecondaryTaskbar(Secondary, Theme, Alignment, Length, Place == LntTrayRightCorner ? 72 : 60,
                                              Place);
                }
        pResetOptions();
    }
    RestoreSelection(&Saved);
    if (Saved.HadTheme)
        pApply(Saved.Theme);
    else
        pClearSelection();
}

/* Win+A opens the control centre in the corner of the tray */
START_TEST(lntoptionspopups)
{
    HWND Taskbar = FindWindowW(L"Shell_TrayWnd", NULL), Flyout;
    MONITORINFO Monitor = { sizeof(Monitor) };
    SAVED_SELECTION Saved;
    RECT Rect = { 0 };

    if (!Taskbar)
    {
        skip("No taskbar is running\n");
        return;
    }
    if (!LoadOptions())
        return;
    SaveSelection(&Saved);
    ok(pApply(L"org.libernt.earzu") == S_OK, "Earzu could not be applied\n");
    WriteOption(L"org.libernt.earzu", LntOptionPanelAlignment, LntPanelAlignCenter);
    WriteOption(L"org.libernt.earzu", LntOptionTrayPlacement, LntTrayLeftCorner);
    RefreshTaskbar(Taskbar);
    GetMonitorInfoW(MonitorFromWindow(Taskbar, MONITOR_DEFAULTTOPRIMARY), &Monitor);
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Taskbar, WM_HOTKEY, 0x20a, MAKELPARAM(MOD_WIN, 'A'));
    Flyout = FindWindowW(L"TrayQuickSettingsFlyout", NULL);
    ok(Flyout && IsWindowVisible(Flyout) && GetWindowRect(Flyout, &Rect), "Win+A did not open the control centre\n");
    ok(Rect.left - Monitor.rcMonitor.left == MulDiv(12, GetDpiForWindow(Taskbar), 96),
       "The control centre %s is not over the tray in the left corner\n", wine_dbgstr_rect(&Rect));
    SendMessageW(Taskbar, WM_HOTKEY, 0x20a, MAKELPARAM(MOD_WIN, 'A'));
    pResetOptions();
    RestoreSelection(&Saved);
    if (Saved.HadTheme)
        pApply(Saved.Theme);
    else
        pClearSelection();
}

static BOOL
SameList(PCWSTR List, PCWSTR Expected)
{
    SIZE_T Length = StartPinsLength(Expected);

    return StartPinsLength(List) == Length && !memcmp(List, Expected, (Length + 1) * sizeof(WCHAR));
}

static VOID
TestPinList(VOID)
{
    static const WCHAR Empty[] = L"", Three[] = L"a.lnk\0bb.lnk\0ccc.lnk\0";
    PWSTR List, Next;

    List = StartPinsAdd(Empty, L"a.lnk");
    ok(List && SameList(List, L"a.lnk\0"), "The first pin was not added\n");
    Next = StartPinsAdd(List, L"bb.lnk");
    LocalFree(List);
    List = StartPinsAdd(Next, L"ccc.lnk");
    LocalFree(Next);
    ok(SameList(List, Three) && StartPinsCount(List) == 3, "Three pins gave %u\n", StartPinsCount(List));
    Next = StartPinsAdd(List, L"BB.LNK");
    ok(Next && SameList(Next, Three), "An app was pinned twice\n");
    LocalFree(Next);
    ok(StartPinsFind(List, L"CCC.lnk") == 2 && StartPinsFind(List, L"d.lnk") == START_PINS_NONE &&
           !lstrcmpW(StartPinsGet(List, 1), L"bb.lnk") && !StartPinsGet(List, 3), "The pins are in the wrong places\n");
    ok(!StartPinsMove(List, L"a.lnk", -1) && !StartPinsMove(List, L"ccc.lnk", 1) && !StartPinsMove(List, L"d.lnk", 1) &&
           !StartPinsMove(List, L"a.lnk", 2) && SameList(List, Three), "A move past the end changed the pins\n");
    ok(StartPinsMove(List, L"a.lnk", 1) && SameList(List, L"bb.lnk\0a.lnk\0ccc.lnk\0"), "The pin did not move right\n");
    ok(StartPinsMove(List, L"ccc.lnk", -1) && SameList(List, L"bb.lnk\0ccc.lnk\0a.lnk\0"), "The pin did not move left\n");
    ok(StartPinsRemove(List, L"ccc.lnk") && SameList(List, L"bb.lnk\0a.lnk\0") && !StartPinsRemove(List, L"ccc.lnk"),
       "The middle pin was not removed\n");
    ok(StartPinsRemove(List, L"a.lnk") && StartPinsRemove(List, L"bb.lnk") && SameList(List, Empty),
       "The last pins were not removed\n");
    ok(StartPinsWrite(List), "An empty list was not stored\n");
    LocalFree(List);
    List = StartPinsRead();
    ok(List && SameList(List, Empty), "An empty list reads as never chosen\n");
    LocalFree(List);
    ok(StartPinsWrite(Three), "The pins were not stored\n");
    List = StartPinsRead();
    ok(List && SameList(List, Three), "The stored pins changed\n");
    LocalFree(List);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, START_PINS_KEY, START_PINS_VALUE);
    ok(!StartPinsRead(), "Pins were found where none were chosen\n");
}

static HWND
OpenStart(HWND Taskbar)
{
    static const PCWSTR Classes[] = { L"StartMenu2", L"PlasmaKickoff" };
    UINT Index;

    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Taskbar, WM_USER + 260, 0, 0);
    for (Index = 0; Index < _countof(Classes); Index++)
    {
        HWND Start = FindWindowW(Classes[Index], NULL);

        if (Start && IsWindowVisible(Start))
            return Start;
    }
    return NULL;
}

static POINT
SettingsPlace(HWND Taskbar, UINT Before, PCSTR Where)
{
    static const PCWSTR Apps[] = { L"explorer.exe", L"regedit.exe", L"system32\\cmd.exe", L"system32\\notepad.exe" };
    WCHAR Windows[MAX_PATH], Path[MAX_PATH];
    PWSTR List = StartPinsAdd(L"", L""), Next;
    POINT Place = { -1, -1 };
    LRESULT Result = 0;
    HWND Start;
    UINT Index;

    GetWindowsDirectoryW(Windows, _countof(Windows));
    for (Index = 0; Index <= Before; Index++)
    {
        wsprintfW(Path, L"%s\\%s", Windows,
                  Index < Before ? Apps[Index] : L"ImmersiveControlPanel\\SystemSettings.exe");
        Next = StartPinsAdd(List, Path);
        LocalFree(List);
        List = Next;
    }
    StartPinsWrite(List);
    LocalFree(List);
    Start = OpenStart(Taskbar);
    ok(Start != NULL, "%s: Start did not open\n", Where);
    if (Start)
    {
        RECT Window;
        MONITORINFO Monitor = { sizeof(Monitor) };

        Result = SendMessageW(Start, RegisterWindowMessageW(L"LiberNT.Launcher.SettingsPoint"), 0, 0);
        GetMonitorInfoW(MonitorFromWindow(Start, MONITOR_DEFAULTTOPRIMARY), &Monitor);
        GetWindowRect(Start, &Window);
        ok(Window.left >= Monitor.rcMonitor.left && Window.top >= Monitor.rcMonitor.top &&
               Window.right <= Monitor.rcMonitor.right && Window.bottom <= Monitor.rcMonitor.bottom,
           "%s: Start is at %s\n", Where, wine_dbgstr_rect(&Window));
        SendMessageW(Start, WM_ACTIVATE, WA_INACTIVE, 0);
    }
    ok(Result != 0, "%s: Settings is not in Start behind %u apps\n", Where, Before);
    Place.x = (SHORT)LOWORD(Result);
    Place.y = (SHORT)HIWORD(Result);
    return Place;
}

START_TEST(lntstartpins)
{
    static const PCWSTR Designs[] = { NULL, L"org.libernt.earzudark", L"org.kde.breeze.desktop" };
    HWND Taskbar = FindWindowW(L"Shell_TrayWnd", NULL);
    ANIMATIONINFO Animation = { sizeof(Animation) }, Still = { sizeof(Still), 0 };
    SAVED_SELECTION Saved;
    PWSTR Pins = StartPinsRead();
    BOOL ClientAnimation = TRUE;
    UINT Index;

    TestPinList();
    if (!Taskbar || !LoadOptions())
    {
        skip("No taskbar is running\n");
    }
    else
    {
        SaveSelection(&Saved);
        SystemParametersInfoW(SPI_GETANIMATION, sizeof(Animation), &Animation, 0);
        SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &ClientAnimation, 0);
        SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)FALSE, 0);
        for (Index = 0; Index < _countof(Designs); Index++)
        {
            PCWSTR Theme = Designs[Index];
            POINT First, Second, Wrapped;
            CHAR Name[64];

            wsprintfA(Name, "%ls", ThemeName(Theme));
            ok((Theme ? pApply(Theme) : pClearSelection()) == S_OK, "%s could not be applied\n", Name);
            WriteOption(Theme, LntOptionStartColumns, 3);
            WriteOption(Theme, LntOptionStartRows, 2);
            RefreshTaskbar(Taskbar);
            First = SettingsPlace(Taskbar, 0, Name);
            Second = SettingsPlace(Taskbar, 1, Name);
            Wrapped = SettingsPlace(Taskbar, 3, Name);
            ok(Second.x > First.x && Second.y == First.y, "%s: the second pin is at %ld,%ld and the first at %ld,%ld\n",
               Name, Second.x, Second.y, First.x, First.y);
            ok(Wrapped.y > First.y && Wrapped.x < Second.x,
               "%s: with 3 columns the fourth pin is at %ld,%ld and the first at %ld,%ld\n", Name, Wrapped.x, Wrapped.y,
               First.x, First.y);
            WriteOption(Theme, LntOptionStartColumns, 4);
            Wrapped = SettingsPlace(Taskbar, 3, Name);
            ok(Wrapped.y == First.y && Wrapped.x > Second.x,
               "%s: with 4 columns the fourth pin is at %ld,%ld and the first at %ld,%ld\n", Name, Wrapped.x, Wrapped.y,
               First.x, First.y);
        }
        RestoreSelection(&Saved);
        if (Saved.HadTheme)
            pApply(Saved.Theme);
        else
            pClearSelection();
        SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animation), &Animation, 0);
        SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(ULONG_PTR)ClientAnimation, 0);
    }
    if (Pins)
    {
        StartPinsWrite(Pins);
        LocalFree(Pins);
    }
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, START_PINS_KEY, START_PINS_VALUE);
}

static INT
SearchesInTimer(HWND Window)
{
    SetPropW(Window, LNT_TEST_SEARCH_PROP, (HANDLE)1);
    SendMessageW(Window, WM_NULL, 2, 0);
    return (INT)(INT_PTR)RemovePropW(Window, LNT_TEST_SEARCH_PROP) - 2;
}

START_TEST(lntstartrefresh)
{
    HWND Taskbar = FindWindowW(L"Shell_TrayWnd", NULL), Data = FindWindowW(L"StartMenu2", NULL), Start;
    HMODULE Hold = LoadLibraryW(L"lnttheme_hold.dll");
    HOOKPROC Counter = Hold ? (HOOKPROC)GetProcAddress(Hold, "CountSearchesHook") : NULL;
    BOOL ClientAnimation = TRUE;
    SAVED_SELECTION Saved;
    HHOOK Hook;
    DWORD Thread;
    INT Count;

    if (!Taskbar || !Data || !Counter || !LoadOptions())
    {
        skip("No taskbar is running or lnttheme_hold.dll is missing\n");
        return;
    }
    SaveSelection(&Saved);
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &ClientAnimation, 0);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)FALSE, 0);
    ok(pApply(L"org.kde.breeze.desktop") == S_OK, "Breeze could not be applied\n");
    RefreshTaskbar(Taskbar);
    Thread = GetWindowThreadProcessId(Data, NULL);
    Hook = SetWindowsHookExW(WH_CALLWNDPROC, Counter, Hold, Thread);
    ok(Hook != NULL, "The hook was not set, error %lu\n", GetLastError());
    Count = SearchesInTimer(Data);
    ok(Count > 0, "The closed Start menu read %d folders to refresh its apps\n", Count);
    Start = OpenStart(Taskbar);
    ok(Start && Start != Data, "Kickoff did not open\n");
    if (Start && Start != Data)
    {
        Count = SearchesInTimer(Data);
        ok(Count == 0, "The apps an open Kickoff shows were replaced under it, %d folders were read\n", Count);
        SendMessageW(Start, WM_ACTIVATE, WA_INACTIVE, 0);
        Count = SearchesInTimer(Data);
        ok(Count > 0, "The apps are not refreshed again after Kickoff closed, %d folders were read\n", Count);
    }
    UnhookWindowsHookEx(Hook);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(ULONG_PTR)ClientAnimation, 0);
    RestoreSelection(&Saved);
    if (Saved.HadTheme)
        pApply(Saved.Theme);
    else
        pClearSelection();
}
