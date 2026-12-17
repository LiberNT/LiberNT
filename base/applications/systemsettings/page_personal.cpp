/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Personalization pages: mode, effects, background, taskbar and fonts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "settings.h"
extern "C"
{
#include "../../system/dwm/settings.h"
}
#include <commdlg.h>
#include <uxtheme.h>
#include <uxundoc.h>
#include <libernt/lnttheme.h>
#include <shobjidl.h>
#include <algorithm>

#define PERSONALIZE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"
#define EXPLORER_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer"
#define ADVANCED_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced"
#define DESKTOP_KEY L"Control Panel\\Desktop"
#define PERSONALIZATION_KEY L"Software\\LiberNT\\Personalization"

static void
NotifyCompositor()
{
    HWND compositor = FindWindowExW(HWND_MESSAGE, NULL, DWM_SETTINGS_CLASS, NULL);
    DWORD_PTR reply = 0;

    if (compositor)
        SendMessageTimeoutW(compositor, WM_SETTINGCHANGE, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &reply);
}

static void
SetDarkMode(bool dark)
{
    DwmSettingsWriteColorScheme(dark ? DWM_COLOR_SCHEME_DARK : DWM_COLOR_SCHEME_LIGHT);
    BroadcastSetting(L"ImmersiveColorSet");
    BroadcastSetting(REACTOS_DWM_SETTINGS_KEY);
}

static void
SetEffect(DWORD effect, bool on)
{
    DwmSettingsWrite(effect, on);
    if (effect == DWM_EFFECT_ACRYLIC)
    {
        DwmSettingsWrite(DWM_EFFECT_BLUR, on);
        WriteDword(HKEY_CURRENT_USER, PERSONALIZE_KEY, L"EnableTransparency", on);
        BroadcastSetting(L"ImmersiveColorSet");
    }
    NotifyCompositor();
}

typedef HRESULT(WINAPI *PFN_LNT_ENUM_THEMES)(LNT_ENUM_THEME_PROC, PVOID);
typedef HRESULT(WINAPI *PFN_LNT_APPLY_GLOBAL)(PCWSTR);
typedef HRESULT(WINAPI *PFN_LNT_CLEAR)(VOID);
typedef HRESULT(WINAPI *PFN_LNT_SET_PART)(LNT_THEME_KIND, PCWSTR);
typedef HRESULT(WINAPI *PFN_LNT_SHELL_COLORS)(PLNT_SHELL_COLORS);
typedef HRESULT(WINAPI *PFN_LNT_GET_OPTION)(LNT_THEME_OPTION, PULONG);
typedef HRESULT(WINAPI *PFN_LNT_SET_OPTION)(LNT_THEME_OPTION, ULONG);
typedef HRESULT(WINAPI *PFN_LNT_CLEAR_OPTION)(LNT_THEME_OPTION);
typedef HRESULT(WINAPI *PFN_LNT_RESET_OPTIONS)(VOID);
typedef HRESULT(WINAPI *PFN_LNT_MODE_THEME)(BOOL, PWSTR, UINT);

typedef std::vector<std::pair<std::wstring, std::wstring>> ThemeList;

struct PartOption
{
    LNT_THEME_KIND Kind;
    std::wstring Id;
    std::wstring Name;
};

static std::wstring CurrentWallpaper();
static void AddAccentChoice(PageBuilder &page, bool enabled, bool schemed);

static HMODULE
ThemeEngine()
{
    static HMODULE Engine = LoadLibraryW(L"lnttheme.dll");

    return Engine;
}

static BOOL CALLBACK
CollectTheme(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context)
{
    ThemeList *Themes = (ThemeList *)Context;

    if (Kind >= LntThemeKindGlobal && Kind <= LntThemeKindLayout)
        Themes[Kind].push_back(std::make_pair(std::wstring(Id), std::wstring(Name)));
    return TRUE;
}

static std::wstring
ThemeSelection(LPCWSTR Value)
{
    WCHAR Text[MAX_PATH] = L"";
    DWORD Size = sizeof(Text);

    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, Value, RRF_RT_REG_SZ, NULL, Text, &Size) != ERROR_SUCCESS)
        Text[0] = 0;
    return Text;
}

static bool
SchemeOwnsAccent()
{
    PFN_LNT_SHELL_COLORS pShell =
        ThemeEngine() ? (PFN_LNT_SHELL_COLORS)GetProcAddress(ThemeEngine(), "LntThemeGetShellColors") : NULL;
    LNT_SHELL_COLORS Colors = {};

    return !pShell || pShell(&Colors) != S_OK || !Colors.AccentFromSystem;
}

static std::wstring
FormatOption(UINT Format, ULONG Value)
{
    WCHAR Text[64];

    StringCchPrintfW(Text, _countof(Text), Str(Format).c_str(), Value);
    return Text;
}

static void
AddThemeOption(PageBuilder &page, UINT Title, UINT Detail, LPCWSTR Icon, LNT_THEME_OPTION Option,
               std::vector<std::pair<ULONG, std::wstring>> Choices)
{
    PFN_LNT_GET_OPTION pGet =
        ThemeEngine() ? (PFN_LNT_GET_OPTION)GetProcAddress(ThemeEngine(), "LntThemeGetOption") : NULL;
    std::vector<std::wstring> Options(1, Str(IDS_FOLLOW_THEME));
    std::vector<ULONG> Values;
    ULONG Current = 0;
    int Selected = 0;
    bool Set = !page.Indexing && pGet && pGet(Option, &Current) == S_OK;

    for (const auto &Choice : Choices)
    {
        if (Set && Choice.first == Current)
            Selected = (int)Options.size();
        Values.push_back(Choice.first);
        Options.push_back(Choice.second);
    }
    if (Set && !Selected)
    {
        Selected = (int)Options.size();
        Values.push_back(Current);
        Options.push_back(Printf(L"%lu", Current));
    }
    SettingRow &Row = page.Choice(Str(Title), Detail ? Str(Detail) : std::wstring(), Icon, Options, Selected,
                                  [Option, Values](int index)
                                  {
                                      PFN_LNT_SET_OPTION pSet =
                                          (PFN_LNT_SET_OPTION)GetProcAddress(ThemeEngine(), "LntThemeSetOption");
                                      PFN_LNT_CLEAR_OPTION pClear =
                                          (PFN_LNT_CLEAR_OPTION)GetProcAddress(ThemeEngine(), "LntThemeClearOption");

                                      if (index == 0 && pClear)
                                          pClear(Option);
                                      else if (index > 0 && index <= (int)Values.size() && pSet)
                                          pSet(Option, Values[index - 1]);
                                  });
    Row.Enabled = page.Indexing || pGet != NULL;
    Row.Keywords = Str(IDS_OPT_OPTION_KEYWORDS);
}

typedef struct _THEME_CHOICE
{
    ULONG Value;
    UINT Text;
} THEME_CHOICE;

static std::vector<std::pair<ULONG, std::wstring>>
NamedChoices(const THEME_CHOICE *Choices, size_t Count)
{
    std::vector<std::pair<ULONG, std::wstring>> Named;

    for (size_t Index = 0; Index < Count; Index++)
        Named.push_back(std::make_pair(Choices[Index].Value, Str(Choices[Index].Text)));
    return Named;
}

static void
AddThemeLookOptions(PageBuilder &page)
{
    static const THEME_CHOICE Tints[] = {
        { LntSurfaceTintOff, IDS_OPT_TINT_OFF },
        { LntSurfaceTintSoft, IDS_OPT_TINT_SOFT },
        { LntSurfaceTintStrong, IDS_OPT_TINT_STRONG },
    };
    static const THEME_CHOICE Speeds[] = {
        { 50, IDS_OPT_ANIMATION_FAST },
        { 100, IDS_OPT_ANIMATION_NORMAL },
        { 200, IDS_OPT_ANIMATION_SLOW },
    };
    std::vector<std::pair<ULONG, std::wstring>> Levels;

    AddThemeOption(page, IDS_OPT_SURFACE_TINT, IDS_OPT_SURFACE_TINT_DESC, L"color_20_regular", LntOptionSurfaceTint,
                   NamedChoices(Tints, _countof(Tints)));
    for (ULONG Level = 0; Level <= LNT_BLUR_STRENGTH_MAX; Level += 25)
        Levels.push_back({ Level, FormatOption(IDS_OPT_PERCENT, Level) });
    AddThemeOption(page, IDS_OPT_BLUR_STRENGTH, IDS_OPT_BLUR_STRENGTH_DESC, L"window_apps_20_regular",
                   LntOptionBlurStrength, Levels);
    AddThemeOption(page, IDS_OPT_ANIMATION, IDS_OPT_ANIMATION_DESC, L"top_speed_20_regular", LntOptionAnimationDuration,
                   NamedChoices(Speeds, _countof(Speeds)));
}

static void
AddThemeReset(PageBuilder &page)
{
    page.Button(Str(IDS_OPT_RESET_THEME), Str(IDS_OPT_RESET_THEME_DESC), L"arrow_reset_20_regular",
                Str(IDS_OPT_RESET_ACTION),
                [](int)
                {
                    PFN_LNT_RESET_OPTIONS pReset =
                        ThemeEngine() ? (PFN_LNT_RESET_OPTIONS)GetProcAddress(ThemeEngine(), "LntThemeResetOptions")
                                      : NULL;

                    if (pReset)
                        pReset();
                }).Keywords = Str(IDS_OPT_OPTION_KEYWORDS);
}

static void
AddTaskbarLayout(PageBuilder &page)
{
    static const THEME_CHOICE Sides[] = {
        { LntPanelAlignLeft, IDS_OPT_SIDE_LEFT },
        { LntPanelAlignCenter, IDS_OPT_SIDE_CENTER },
        { LntPanelAlignRight, IDS_OPT_SIDE_RIGHT },
    };
    static const THEME_CHOICE Shapes[] = {
        { LntPanelLengthFill, IDS_OPT_SHAPE_FULL },
        { LntPanelLengthFit, IDS_OPT_SHAPE_FLOATING },
    };
    static const THEME_CHOICE Places[] = {
        { LntTrayJoined, IDS_OPT_TRAY_JOINED },
        { LntTrayRightCorner, IDS_OPT_TRAY_RIGHT },
        { LntTrayLeftCorner, IDS_OPT_TRAY_LEFT },
    };
    static const ULONG Heights[] = { 48, 52, 56, 60, 66, 72, 80, 88, 96 };
    std::vector<std::pair<ULONG, std::wstring>> Sizes, Columns, Rows;

    page.Group(Str(IDS_OPT_LAYOUT_GROUP));
    AddThemeOption(page, IDS_OPT_PANEL_ALIGN, IDS_OPT_PANEL_ALIGN_DESC, L"arrow_move_20_regular",
                   LntOptionPanelAlignment,
                   NamedChoices(Sides, _countof(Sides)));
    AddThemeOption(page, IDS_OPT_PANEL_SHAPE, IDS_OPT_PANEL_SHAPE_DESC, L"arrow_autofit_width_20_regular",
                   LntOptionPanelLength,
                   NamedChoices(Shapes, _countof(Shapes)));
    for (ULONG Height : Heights)
        Sizes.push_back({ Height, FormatOption(IDS_OPT_PIXELS, Height) });
    AddThemeOption(page, IDS_OPT_PANEL_HEIGHT, 0, L"resize_20_regular", LntOptionPanelHeight, Sizes);
    AddThemeOption(page, IDS_OPT_TRAY_PLACE, IDS_OPT_TRAY_PLACE_DESC, L"panel_bottom_20_regular",
                   LntOptionTrayPlacement,
                   NamedChoices(Places, _countof(Places)));
    AddThemeReset(page);

    page.Group(Str(IDS_OPT_START_GROUP));
    for (ULONG Count = LNT_START_COLUMNS_MIN; Count <= LNT_START_COLUMNS_MAX; Count++)
        Columns.push_back({ Count, Printf(L"%lu", Count) });
    for (ULONG Count = LNT_START_ROWS_MIN; Count <= LNT_START_ROWS_MAX; Count++)
        Rows.push_back({ Count, Printf(L"%lu", Count) });
    AddThemeOption(page, IDS_OPT_START_COLUMNS, 0, L"column_triple_20_regular", LntOptionStartColumns, Columns);
    AddThemeOption(page, IDS_OPT_START_ROWS, 0, L"grid_20_regular", LntOptionStartRows, Rows);
}

static void
RestoreDefaultVisualStyle()
{
    WCHAR Windows[MAX_PATH];

    if (IsThemeActive() || !GetWindowsDirectoryW(Windows, _countof(Windows)))
        return;
    SetSystemVisualStyle((std::wstring(Windows) + L"\\Resources\\Themes\\Aero\\aero.msstyles").c_str(),
                         L"Normal Color", L"Normal Size", 0);
}

static void
ApplyThemeChoice(int Index, const std::vector<std::wstring> &Ids)
{
    PFN_LNT_APPLY_GLOBAL pApplySystem =
        ThemeEngine() ? (PFN_LNT_APPLY_GLOBAL)GetProcAddress(ThemeEngine(), "LntThemeApplySystemTheme") : NULL;

    if (pApplySystem)
    {
        if (Index == 1)
            pApplySystem(NULL);
        else if (Index == 0 || Index - 2 >= (int)Ids.size())
            pApplySystem(L"");
        else
            pApplySystem(Ids[Index - 2].c_str());
        return;
    }

    PFN_LNT_APPLY_GLOBAL pApply =
        ThemeEngine() ? (PFN_LNT_APPLY_GLOBAL)GetProcAddress(ThemeEngine(), "LntThemeApplyGlobalTheme") : NULL;
    PFN_LNT_CLEAR pClear = ThemeEngine() ? (PFN_LNT_CLEAR)GetProcAddress(ThemeEngine(), "LntThemeClearSelection") : NULL;

    if (Index == 1)
    {
        if (pClear)
            pClear();
        if (IsThemeActive())
            SetSystemVisualStyle(NULL, NULL, NULL, 0);
        return;
    }
    RestoreDefaultVisualStyle();
    if (Index == 0 || Index - 2 >= (int)Ids.size())
    {
        if (pClear)
            pClear();
        return;
    }
    if (pApply)
        pApply(Ids[Index - 2].c_str());
}

static void
AddThemeChoice(PageBuilder &page, ThemeList Themes)
{
    std::vector<std::wstring> Options, Ids;
    std::wstring Current = ThemeSelection(LNT_THEME_VALUE_GLOBAL);
    int Selected = IsThemeActive() ? 0 : 1;

    std::stable_partition(Themes.begin(), Themes.end(), [](const std::pair<std::wstring, std::wstring> &Theme) {
        return lstrcmpiW(Theme.first.c_str(), L"org.libernt.default") != 0;
    });
    Options.push_back(Str(IDS_THEME_LIBERNT));
    Options.push_back(Str(IDS_THEME_CLASSIC));
    for (size_t i = 0; i < Themes.size(); i++)
    {
        Options.push_back(Themes[i].second);
        Ids.push_back(Themes[i].first);
        if (Selected == 0 && !lstrcmpiW(Current.c_str(), Themes[i].first.c_str()))
            Selected = (int)i + 2;
    }
    page.Choice(Str(IDS_THEME), Str(IDS_THEME_DESC), L"paint_brush_20_regular", Options, Selected,
                [Ids](int index) { ApplyThemeChoice(index, Ids); }).Keywords = Str(IDS_THEME_KEYWORDS);
}

static void
AddThemeMode(PageBuilder &page, const std::vector<std::wstring> &Names)
{
    PFN_LNT_MODE_THEME pMode =
        ThemeEngine() ? (PFN_LNT_MODE_THEME)GetProcAddress(ThemeEngine(), "LntThemeGetModeTheme") : NULL;
    WCHAR Light[MAX_PATH], Dark[MAX_PATH];

    if (!pMode || pMode(FALSE, Light, _countof(Light)) != S_OK || pMode(TRUE, Dark, _countof(Dark)) != S_OK)
        return;
    std::vector<std::wstring> Ids;

    Ids.push_back(Light);
    Ids.push_back(Dark);

    page.Choice(Str(IDS_THEME_MODE), std::wstring(), L"dark_theme_20_regular", Names,
                !lstrcmpiW(ThemeSelection(LNT_THEME_VALUE_GLOBAL).c_str(), Dark) ? 1 : 0,
                [Ids](int index)
                {
                    PFN_LNT_APPLY_GLOBAL pApply =
                        (PFN_LNT_APPLY_GLOBAL)GetProcAddress(ThemeEngine(), "LntThemeApplyGlobalTheme");

                    if (pApply && index >= 0 && index < (int)Ids.size())
                        pApply(Ids[index].c_str());
                }).Keywords = Str(IDS_MODE_KEYWORDS);
}

static void
AddPartChoice(PageBuilder &page, UINT Title, UINT Detail, LPCWSTR Icon, std::vector<PartOption> Parts, int Selected,
              bool Enabled)
{
    std::vector<std::wstring> Options;

    for (const PartOption &Part : Parts)
        Options.push_back(Part.Name);
    SettingRow &Row = page.Choice(Str(Title), Str(Detail), Icon, Options, Selected,
                                  [Parts](int index)
                                  {
                                      PFN_LNT_SET_PART pSet =
                                          ThemeEngine() ? (PFN_LNT_SET_PART)GetProcAddress(ThemeEngine(),
                                                                                           "LntThemeSetPart")
                                                        : NULL;

                                      if (pSet && index >= 0 && index < (int)Parts.size())
                                          pSet(Parts[index].Kind,
                                               Parts[index].Id.empty() ? NULL : Parts[index].Id.c_str());
                                  });
    Row.Enabled = Enabled;
    Row.Keywords = Str(IDS_THEME_KEYWORDS);
}

static void
AddThemePart(PageBuilder &page, UINT Title, UINT Detail, LPCWSTR Icon, LNT_THEME_KIND Kind, LPCWSTR Value,
             const ThemeList &Themes, bool Enabled, UINT Unset = IDS_PART_DEFAULT)
{
    std::vector<PartOption> Parts;
    std::wstring Current = ThemeSelection(Value);
    int Selected = Current.empty() ? 0 : -1;

    Parts.push_back({ Kind, std::wstring(), Str(Unset) });
    for (const auto &Theme : Themes)
    {
        if (Selected < 0 && !lstrcmpiW(Current.c_str(), Theme.first.c_str()))
            Selected = (int)Parts.size();
        Parts.push_back({ Kind, Theme.first, Theme.second });
    }
    if (Selected < 0)
    {
        Selected = (int)Parts.size();
        Parts.push_back({ Kind, Current, Current });
    }
    AddPartChoice(page, Title, Detail, Icon, Parts, Selected, Enabled);
}

void
BuildPersonalization(PageBuilder &page)
{
    std::vector<std::wstring> modes;
    ThemeList Themes[LntThemeKindLayout + 1];
    PFN_LNT_ENUM_THEMES pEnum =
        ThemeEngine() ? (PFN_LNT_ENUM_THEMES)GetProcAddress(ThemeEngine(), "LntThemeEnumThemes") : NULL;
    DWORD effects = DWM_EFFECT_ALL;
    bool dark = DwmSettingsReadColorScheme() == DWM_COLOR_SCHEME_DARK;
    bool themed = page.Indexing || IsThemeActive();
    bool schemed = !page.Indexing && !ThemeSelection(LNT_THEME_VALUE_COLORS).empty();
    std::wstring wallpaper = page.Indexing ? std::wstring() : CurrentWallpaper();

    if (!page.Indexing)
        DwmSettingsRead(&effects);
    if (pEnum)
        pEnum(CollectTheme, Themes);
    modes.push_back(Str(IDS_LIGHT));
    modes.push_back(Str(IDS_DARK));
    page.Group(Str(IDS_THEMES));
    AddThemeChoice(page, Themes[LntThemeKindGlobal]);
    if (page.Indexing || (themed && ThemeSelection(LNT_THEME_VALUE_GLOBAL).empty()))
    {
        SettingRow &mode = page.Choice(Str(IDS_THEME_MODE), std::wstring(), L"dark_theme_20_regular", modes,
                                       dark ? 1 : 0, [](int index) { SetDarkMode(index == 1); });
        mode.Enabled = !schemed;
        mode.Keywords = Str(IDS_MODE_KEYWORDS);
    }
    else if (themed)
    {
        AddThemeMode(page, modes);
    }

    page.Group(Str(IDS_COLOR));
    {
        bool accentSchemed = schemed && SchemeOwnsAccent();

        AddAccentChoice(page, themed && !accentSchemed, accentSchemed);
    }

    page.Group(Str(IDS_OPT_LOOK_GROUP));
    AddThemeLookOptions(page);
    AddThemeReset(page);

    page.Group(Str(IDS_PAGE_BACKGROUND));
    {
        SettingRow &background = page.Navigate(Str(IDS_PAGE_BACKGROUND), Str(IDS_BACKGROUND_DESC), L"image_20_regular",
                                               PageId::Background);
        background.Keywords = Str(IDS_BACKGROUND_KEYWORDS);
        if (!page.Indexing)
        {
            std::wstring name = wallpaper.empty() ? Str(IDS_SOLID_COLOR) : PathFindFileNameW(wallpaper.c_str());
            if (!wallpaper.empty() && name.rfind(L'.') != std::wstring::npos)
                name.erase(name.rfind(L'.'));
            background.Value = name;
        }
    }

    page.Group(Str(IDS_VISUAL_EFFECTS));
    page.Toggle(Str(IDS_TRANSPARENCY), Str(IDS_TRANSPARENCY_DESC), L"window_apps_20_regular",
                (effects & DWM_EFFECT_ACRYLIC) != 0, [](int on) { SetEffect(DWM_EFFECT_ACRYLIC, on != 0); });
    page.Toggle(Str(IDS_ANIMATIONS), Str(IDS_ANIMATIONS_DESC), L"slide_text_20_regular",
                (effects & DWM_EFFECT_ANIMATIONS) != 0, [](int on) { SetEffect(DWM_EFFECT_ANIMATIONS, on != 0); });
    page.Toggle(Str(IDS_SHADOWS), Str(IDS_SHADOWS_DESC), L"window_multiple_20_regular",
                (effects & DWM_EFFECT_SHADOWS) != 0, [](int on) { SetEffect(DWM_EFFECT_SHADOWS, on != 0); });
    page.Toggle(Str(IDS_CONTENT_BLUR), Str(IDS_CONTENT_BLUR_DESC), L"window_apps_20_regular",
                (effects & DWM_EFFECT_CONTENT_BLUR) != 0, [](int on) { SetEffect(DWM_EFFECT_CONTENT_BLUR, on != 0); });

    page.Group(Str(IDS_TASKBAR_DESKTOP));
    if (pEnum)
        AddThemePart(page, IDS_TASKBAR_STYLE, IDS_TASKBAR_STYLE_DESC, L"panel_bottom_20_regular", LntThemeKindLayout,
                     LNT_THEME_VALUE_LAYOUT, Themes[LntThemeKindLayout], true, IDS_FOLLOW_THEME);
    page.Navigate(Str(IDS_PAGE_TASKBAR), Str(IDS_TASKBAR_DESC), L"panel_bottom_20_regular", PageId::Taskbar);

    page.Group();
    page.Navigate(Str(IDS_PAGE_LOCKSCREEN), Str(IDS_LOCKSCREEN_DESC), L"lock_closed_20_regular", PageId::LockScreen)
        .Keywords = Str(IDS_LOCKSCREEN_KEYWORDS);
    page.Navigate(Str(IDS_PAGE_FONTS), Str(IDS_FONTS_DESC), L"text_font_20_regular", PageId::Fonts);
}

struct WallpaperStyle
{
    UINT Name;
    LPCWSTR Style;
    LPCWSTR Tile;
    DESKTOP_WALLPAPER_POSITION Position;
};

static const WallpaperStyle WallpaperStyles[] =
{
    { IDS_FIT_FILL, L"10", L"0", DWPOS_FILL },
    { IDS_FIT_FIT, L"6", L"0", DWPOS_FIT },
    { IDS_FIT_STRETCH, L"2", L"0", DWPOS_STRETCH },
    { IDS_FIT_TILE, L"0", L"1", DWPOS_TILE },
    { IDS_FIT_CENTER, L"0", L"0", DWPOS_CENTER },
    { IDS_FIT_SPAN, L"22", L"0", DWPOS_SPAN },
};

static bool ShowAllWallpapers;

static std::wstring
CurrentWallpaper()
{
    WCHAR path[MAX_PATH] = L"";

    SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(path), path, 0);
    return path;
}

static void RefreshWallpaperAccent();

static IDesktopWallpaper *
DesktopWallpaperObject()
{
    IDesktopWallpaper *wallpaper = NULL;

    if (FAILED(CoCreateInstance(CLSID_DesktopWallpaper, NULL, CLSCTX_ALL, IID_PPV_ARG(IDesktopWallpaper, &wallpaper))))
        return NULL;
    return wallpaper;
}

static void
SetWallpaper(HWND owner, const std::wstring &path)
{
    IDesktopWallpaper *wallpaper = DesktopWallpaperObject();
    HRESULT hr = wallpaper ? wallpaper->SetWallpaper(NULL, path.c_str()) : REGDB_E_CLASSNOTREG;

    if (wallpaper)
        wallpaper->Release();
    if (FAILED(hr))
        ShowError(owner, HRESULT_FACILITY(hr) == FACILITY_WIN32 ? HRESULT_CODE(hr) : (DWORD)hr);
    else
        RefreshWallpaperAccent();
}

static bool
SlideshowActive()
{
    IDesktopWallpaper *wallpaper = DesktopWallpaperObject();
    DESKTOP_SLIDESHOW_STATE state = (DESKTOP_SLIDESHOW_STATE)0;
    bool active = wallpaper && SUCCEEDED(wallpaper->GetStatus(&state)) && (state & DSS_SLIDESHOW);

    if (wallpaper)
        wallpaper->Release();
    return active;
}

static void
StartSlideshow(HWND owner, const std::wstring &folder)
{
    IDesktopWallpaper *wallpaper = DesktopWallpaperObject();
    IShellItem *item = NULL;
    IShellItemArray *items = NULL;
    HRESULT hr = wallpaper ? S_OK : REGDB_E_CLASSNOTREG;

    if (SUCCEEDED(hr))
        hr = SHCreateItemFromParsingName(folder.c_str(), NULL, IID_PPV_ARG(IShellItem, &item));
    if (SUCCEEDED(hr))
        hr = SHCreateShellItemArrayFromShellItem(item, IID_PPV_ARG(IShellItemArray, &items));
    if (SUCCEEDED(hr))
        hr = wallpaper->SetSlideshow(items);
    if (items)
        items->Release();
    if (item)
        item->Release();
    if (wallpaper)
        wallpaper->Release();
    if (FAILED(hr))
        ShowError(owner, HRESULT_FACILITY(hr) == FACILITY_WIN32 ? HRESULT_CODE(hr) : (DWORD)hr);
    else
        RefreshWallpaperAccent();
}

static bool
LockScreenUsesWallpaper()
{
    DWORD value = 1, size = sizeof(value);

    RegGetValueW(HKEY_CURRENT_USER, PERSONALIZATION_KEY, L"LockScreenUsesWallpaper", RRF_RT_REG_DWORD, NULL, &value, &size);
    return value != 0;
}

static HBITMAP
Thumbnail(const std::wstring &path, int size)
{
    IShellItemImageFactory *factory = NULL;
    HBITMAP bitmap = NULL;
    SIZE extent = { size, size };

    if (SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), NULL, IID_PPV_ARG(IShellItemImageFactory, &factory))))
    {
        if (FAILED(factory->GetImage(extent, SIIGBF_BIGGERSIZEOK, &bitmap)))
            bitmap = NULL;
        factory->Release();
    }
    return bitmap;
}

static void
CollectImages(const std::wstring &folder, int depth, std::vector<std::wstring> &images)
{
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((folder + L"\\*").c_str(), &data);

    if (find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        std::wstring path = folder + L"\\" + data.cFileName;
        LPCWSTR extension = PathFindExtensionW(data.cFileName);
        if (data.cFileName[0] == L'.')
            continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (depth > 0)
                CollectImages(path, depth - 1, images);
            continue;
        }
        if (!lstrcmpiW(extension, L".jpg") || !lstrcmpiW(extension, L".jpeg") || !lstrcmpiW(extension, L".png") ||
            !lstrcmpiW(extension, L".bmp"))
            images.push_back(path);
    } while (FindNextFileW(find, &data) && images.size() < 48);
    FindClose(find);
}

static const COLORREF BackgroundColors[] =
{
    RGB(0x00, 0x00, 0x00), RGB(0x20, 0x20, 0x20), RGB(0x00, 0x2B, 0x55), RGB(0x00, 0x63, 0xB1),
    RGB(0x00, 0x78, 0x73), RGB(0x10, 0x7C, 0x10), RGB(0x5C, 0x2D, 0x91), RGB(0x88, 0x17, 0x98),
    RGB(0xC3, 0x00, 0x52), RGB(0xCA, 0x50, 0x10), RGB(0x76, 0x76, 0x76), RGB(0x3A, 0x6E, 0xA5),
};

static const UINT BackgroundColorNames[] =
{
    IDS_COLOR_BLACK, IDS_COLOR_GRAPHITE, IDS_COLOR_NAVY, IDS_COLOR_BLUE, IDS_COLOR_TEAL, IDS_COLOR_GREEN,
    IDS_COLOR_PURPLE, IDS_COLOR_ORCHID, IDS_COLOR_RUBY, IDS_COLOR_ORANGE, IDS_COLOR_GRAY, IDS_COLOR_STEEL,
};

static void
SetBackgroundColor(COLORREF color)
{
    INT element = COLOR_DESKTOP;

    SetSysColors(1, &element, &color);
    WriteString(HKEY_CURRENT_USER, L"Control Panel\\Colors", L"Background",
                Printf(L"%u %u %u", GetRValue(color), GetGValue(color), GetBValue(color)));
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)L"", SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    RefreshWallpaperAccent();
}

static bool
BrowseImage(HWND owner, std::wstring &path)
{
    WCHAR file[MAX_PATH] = L"";
    std::wstring filter = Str(IDS_IMAGE_FILTER);
    OPENFILENAMEW ofn = { sizeof(ofn) };

    std::replace(filter.begin(), filter.end(), L'|', L'\0');
    filter.push_back(L'\0');
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = file;
    ofn.nMaxFile = _countof(file);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn))
        return false;
    path = file;
    return true;
}

void
BuildBackground(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    std::wstring wallpaper = page.Indexing ? std::wstring() : CurrentWallpaper(), style, tile, folder;
    std::vector<std::wstring> kinds, fits, colors, images, names;
    bool picture = !wallpaper.empty(), slideshow = !page.Indexing && SlideshowActive();
    int fit = -1, colorIndex = -1, current = -1, kind = slideshow ? 2 : picture ? 0 : 1;
    WCHAR windows[MAX_PATH];

    page.Width = 1032;
    if (!page.Indexing && GetWindowsDirectoryW(windows, _countof(windows)))
    {
        std::vector<std::wstring> found;

        folder = std::wstring(windows) + L"\\Web\\Wallpaper";
        CollectImages(folder, 2, found);
        std::sort(found.begin(), found.end(), [](const std::wstring &a, const std::wstring &b)
                  { return lstrcmpiW(PathFindFileNameW(a.c_str()), PathFindFileNameW(b.c_str())) < 0; });
        for (const std::wstring &path : found)
        {
            std::wstring name = PathFindFileNameW(path.c_str());
            size_t same;

            name = name.substr(0, name.rfind(L'.'));
            for (same = 0; same < names.size() && lstrcmpiW(names[same].c_str(), name.c_str()); same++)
                ;
            if (same == names.size())
            {
                names.push_back(name);
                images.push_back(path);
            }
            else if (!lstrcmpiW(path.c_str(), wallpaper.c_str()))
                images[same] = path;
        }
        for (size_t i = 0; i < images.size(); i++)
        {
            if (!lstrcmpiW(images[i].c_str(), wallpaper.c_str()))
                current = (int)i;
        }
    }

    page.Group().Panel = true;
    {
        std::wstring title, detail;

        if (picture)
        {
            title = current >= 0 ? names[current] : std::wstring(PathFindFileNameW(wallpaper.c_str()));
            if (current < 0)
                title = title.substr(0, title.rfind(L'.'));
            detail = current >= 0 ? Str(IDS_WALLPAPER_HINT) : wallpaper;
        }
        else
        {
            title = Str(IDS_SOLID_COLOR);
            detail = Str(IDS_NO_PICTURE);
        }
        SettingRow &hero = page.Hero(title, detail, L"image_20_regular");
        if (picture && !page.Indexing)
            hero.Picture = Thumbnail(wallpaper, 512);
        hero.Colors.push_back(GetSysColor(COLOR_DESKTOP));
    }
    kinds.push_back(Str(IDS_PICTURE));
    kinds.push_back(Str(IDS_SOLID_COLOR));
    kinds.push_back(Str(IDS_SLIDESHOW));
    {
        SettingRow &row = page.Choice(Str(IDS_SHOW_AS), std::wstring(), L"image_20_regular", kinds, kind,
                                      [host, images, folder, wallpaper](int index)
                                      {
                                          if (index == 1)
                                          {
                                              SetWallpaper(host->Window(), std::wstring());
                                              SetBackgroundColor(GetSysColor(COLOR_DESKTOP));
                                          }
                                          else if (index == 2)
                                              StartSlideshow(host->Window(), folder);
                                          else if (!wallpaper.empty())
                                              SetWallpaper(host->Window(), wallpaper);
                                          else if (!images.empty())
                                              SetWallpaper(host->Window(), images[0]);
                                          else
                                          {
                                              std::wstring path;
                                              if (BrowseImage(host->Window(), path))
                                                  SetWallpaper(host->Window(), path);
                                          }
                                      });
        row.Style = ChoiceStyle::Segmented;
        row.Padding = 14;
    }
    if (picture || page.Indexing)
    {
        style = ReadString(HKEY_CURRENT_USER, DESKTOP_KEY, L"WallpaperStyle");
        tile = ReadString(HKEY_CURRENT_USER, DESKTOP_KEY, L"TileWallpaper");
        for (UINT i = 0; i < _countof(WallpaperStyles); i++)
        {
            fits.push_back(Str(WallpaperStyles[i].Name));
            if (style == WallpaperStyles[i].Style && (tile.empty() ? L"0" : tile) == WallpaperStyles[i].Tile)
                fit = (int)i;
        }
        SettingRow &row = page.Choice(Str(IDS_FIT_SHORT), Str(IDS_FIT_DESC), L"image_edit_20_regular", fits, fit,
                                      [host, wallpaper](int index)
                                      {
                                          WriteString(HKEY_CURRENT_USER, DESKTOP_KEY, L"WallpaperStyle", WallpaperStyles[index].Style);
                                          WriteString(HKEY_CURRENT_USER, DESKTOP_KEY, L"TileWallpaper", WallpaperStyles[index].Tile);
                                          if (!SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (PVOID)wallpaper.c_str(),
                                                                     SPIF_UPDATEINIFILE | SPIF_SENDCHANGE))
                                              ShowError(host->Window(), GetLastError());
                                      });
        row.Style = ChoiceStyle::Segmented;
        row.Padding = 12;
    }
    page.Button(Str(IDS_BROWSE_PHOTOS_BUTTON), Str(IDS_BROWSE_PHOTOS_DESC), L"folder_open_20_regular",
                Str(IDS_BROWSE_PHOTOS_BUTTON),
                [host](int)
                {
                    std::wstring path;
                    if (BrowseImage(host->Window(), path))
                        SetWallpaper(host->Window(), path);
                });
    {
        SettingRow &row = page.Toggle(Str(IDS_LOCKSCREEN_TOO), std::wstring(), L"lock_closed_20_regular",
                                      page.Indexing || LockScreenUsesWallpaper(),
                                      [](int on)
                                      {
                                          DWORD value = on ? 1 : 0;

                                          RegSetKeyValueW(HKEY_CURRENT_USER, PERSONALIZATION_KEY, L"LockScreenUsesWallpaper",
                                                          REG_DWORD, &value, sizeof(value));
                                      });
        row.Checkbox = true;
        row.Flow = true;
    }

    if (!images.empty() || page.Indexing)
    {
        SettingGroup &group = page.Group(Str(IDS_PICK_WALLPAPER));
        group.Heading = true;
        SettingRow &gallery = page.Choice(Str(IDS_GALLERY), Str(IDS_FROM_THIS_PC), NULL, names, current,
                                          [host, images](int index)
                                          {
                                              if (index >= 0 && index < (int)images.size())
                                                  SetWallpaper(host->Window(), images[index]);
                                          });
        gallery.Style = ChoiceStyle::Gallery;
        gallery.Action = Str(IDS_ADD_PHOTO);
        gallery.Actions.push_back(ShowAllWallpapers ? Str(IDS_SHOW_LESS) : Format(IDS_SHOW_ALL, (UINT)images.size()));
        gallery.Lines = 2;
        gallery.Checked = ShowAllWallpapers;
        gallery.Invoke = [host](int action)
        {
            std::wstring path;

            if (action == 1)
                ShowAllWallpapers = !ShowAllWallpapers;
            else if (BrowseImage(host->Window(), path))
                SetWallpaper(host->Window(), path);
        };
        if (!page.Indexing)
        {
            for (size_t i = 0; i < images.size(); i++)
                gallery.Pictures.push_back(Thumbnail(images[i], 256));
        }
    }
    if (!picture || page.Indexing)
    {
        COLORREF color = GetSysColor(COLOR_DESKTOP);
        for (UINT i = 0; i < _countof(BackgroundColors); i++)
        {
            colors.push_back(Str(BackgroundColorNames[i]));
            if (BackgroundColors[i] == color)
                colorIndex = (int)i;
        }
        if (colorIndex < 0)
        {
            colors.push_back(Printf(L"RGB(%u, %u, %u)", GetRValue(color), GetGValue(color), GetBValue(color)));
            colorIndex = (int)colors.size() - 1;
        }
        page.Group();
        page.Choice(Str(IDS_BACKGROUND_COLOR), std::wstring(), L"color_20_regular", colors, colorIndex,
                    [](int index)
                    {
                        if (index < (int)_countof(BackgroundColors))
                            SetBackgroundColor(BackgroundColors[index]);
                    });
    }
}

#define ACCENT_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent"

static const COLORREF AccentColors[] =
{
    RGB(0, 113, 224), RGB(87, 88, 223), RGB(137, 73, 208), RGB(203, 53, 134), RGB(212, 47, 52),
    RGB(216, 90, 0), RGB(198, 131, 0), RGB(0, 141, 60), RGB(0, 136, 131), RGB(93, 100, 111),
};

static const COLORREF AccentDarkColors[] =
{
    RGB(121, 186, 255), RGB(161, 173, 255), RGB(201, 160, 255), RGB(252, 143, 193), RGB(255, 144, 136),
    RGB(250, 157, 107), RGB(223, 174, 100), RGB(127, 204, 144), RGB(120, 200, 194), RGB(178, 184, 193),
};

static const UINT AccentNames[] =
{
    IDS_ACCENT_AZURE, IDS_ACCENT_INDIGO, IDS_ACCENT_VIOLET, IDS_ACCENT_PINK, IDS_ACCENT_RED, IDS_ACCENT_ORANGE,
    IDS_ACCENT_AMBER, IDS_ACCENT_GREEN, IDS_ACCENT_TEAL, IDS_ACCENT_GRAPHITE,
};

C_ASSERT(_countof(AccentColors) == _countof(AccentDarkColors) && _countof(AccentColors) == _countof(AccentNames));

static COLORREF
MixColor(COLORREF color, COLORREF with, UINT percent)
{
    return RGB((GetRValue(color) * (100 - percent) + GetRValue(with) * percent + 50) / 100,
               (GetGValue(color) * (100 - percent) + GetGValue(with) * percent + 50) / 100,
               (GetBValue(color) * (100 - percent) + GetBValue(with) * percent + 50) / 100);
}

#define ACCENT_SWATCH_WALLPAPER SWATCH_CONIC
#define ACCENT_MODE_VALUE L"AccentMode"

static bool
WallpaperAccent(COLORREF *accent, COLORREF *dark)
{
    typedef HRESULT(WINAPI * PFN_WALLPAPER_ACCENT)(COLORREF *, COLORREF *);
    PFN_WALLPAPER_ACCENT pAccent =
        ThemeEngine() ? (PFN_WALLPAPER_ACCENT)GetProcAddress(ThemeEngine(), "LntThemeGetWallpaperAccent") : NULL;

    return pAccent && pAccent(accent, dark) == S_OK;
}

static void
WriteAccentPalette(COLORREF accent, COLORREF dark)
{
    static const UINT Mix[] = { 70, 45, 20, 0, 15, 45, 70 };
    BYTE palette[32];
    HKEY key;

    ZeroMemory(palette, sizeof(palette));
    for (UINT i = 0; i < 8; i++)
    {
        COLORREF color = accent;

        if (i == 1)
            color = dark;
        else if (i < 3)
            color = MixColor(color, RGB(0xFF, 0xFF, 0xFF), Mix[i]);
        else if (i > 3 && i < 7)
            color = MixColor(color, RGB(0x00, 0x00, 0x00), Mix[i]);
        palette[i * 4] = GetRValue(color);
        palette[i * 4 + 1] = GetGValue(color);
        palette[i * 4 + 2] = GetBValue(color);
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, ACCENT_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(key, L"AccentPalette", 0, REG_BINARY, palette, sizeof(palette));
    RegCloseKey(key);
    if (!SchemeOwnsAccent())
    {
        std::wstring global = ThemeSelection(LNT_THEME_VALUE_GLOBAL);
        PFN_LNT_APPLY_GLOBAL pApply =
            ThemeEngine() ? (PFN_LNT_APPLY_GLOBAL)GetProcAddress(ThemeEngine(), "LntThemeApplyGlobalTheme") : NULL;

        if (!global.empty() && pApply)
            pApply(global.c_str());
    }
    BroadcastSetting(L"ImmersiveColorSet");
}

static bool
WallpaperAccentMode()
{
    WCHAR mode[32] = L"";
    DWORD size = sizeof(mode);

    return RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, ACCENT_MODE_VALUE, RRF_RT_REG_SZ, NULL, mode, &size) ==
               ERROR_SUCCESS && !lstrcmpiW(mode, L"wallpaper");
}

static void
SetAccentChoice(int choice)
{
    COLORREF accent, dark;

    if (choice == 0)
    {
        if (!WallpaperAccent(&accent, &dark))
            return;
        WriteString(HKEY_CURRENT_USER, LNT_THEME_KEY, ACCENT_MODE_VALUE, L"wallpaper");
    }
    else if (choice > 0 && choice <= (int)_countof(AccentColors))
    {
        accent = AccentColors[choice - 1];
        dark = AccentDarkColors[choice - 1];
        RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, ACCENT_MODE_VALUE);
    }
    else
    {
        return;
    }
    WriteAccentPalette(accent, dark);
}

static void
RefreshWallpaperAccent()
{
    if (WallpaperAccentMode())
        SetAccentChoice(0);
}

static int
CurrentAccent()
{
    BYTE palette[32];
    DWORD size = sizeof(palette);

    if (WallpaperAccentMode())
        return 0;
    if (RegGetValueW(HKEY_CURRENT_USER, ACCENT_KEY, L"AccentPalette", RRF_RT_REG_BINARY, NULL, palette, &size) !=
            ERROR_SUCCESS || size < sizeof(palette))
        return 1;
    for (UINT i = 0; i < _countof(AccentColors); i++)
    {
        if (RGB(palette[12], palette[13], palette[14]) == AccentColors[i])
            return (int)i + 1;
    }
    return -1;
}

static std::vector<std::wstring>
AccentChoiceNames()
{
    std::vector<std::wstring> names(1, Str(IDS_ACCENT_WALLPAPER));

    for (UINT i = 0; i < _countof(AccentNames); i++)
        names.push_back(Str(AccentNames[i]));
    return names;
}

static void
AddAccentChoice(PageBuilder &page, bool enabled, bool schemed)
{
    std::vector<std::wstring> names = AccentChoiceNames();
    int current = page.Indexing ? 0 : CurrentAccent();
    SettingRow *row;

    row = &page.Choice(Str(IDS_ACCENT_COLOR), Str(schemed ? IDS_ACCENT_SCHEME : IDS_ACCENT_COLOR_DESC),
                       L"color_20_regular", names, current, [](int index) { SetAccentChoice(index); });
    row->Style = ChoiceStyle::Swatches;
    row->Colors.assign(1, ACCENT_SWATCH_WALLPAPER);
    row->Colors.insert(row->Colors.end(), AccentColors, AccentColors + _countof(AccentColors));
    row->Enabled = enabled;
    row->Keywords = Str(IDS_COLORS_KEYWORDS);
}

void
BuildColors(PageBuilder &page)
{
    std::vector<std::wstring> names = AccentChoiceNames();
    int current = page.Indexing ? 0 : CurrentAccent();

    if (current < 0)
    {
        names.push_back(Str(IDS_ACCENT_CUSTOM));
        current = (int)names.size() - 1;
    }
    page.Group();
    page.Choice(Str(IDS_ACCENT_COLOR), Str(IDS_ACCENT_COLOR_DESC), L"color_20_regular", names, current,
                [](int index) { SetAccentChoice(index); }).Keywords = Str(IDS_COLORS_KEYWORDS);
}

struct ScreenSaver
{
    std::wstring Path;
    std::wstring Name;
};

static std::vector<ScreenSaver>
ScreenSavers()
{
    std::vector<ScreenSaver> savers;
    WCHAR directory[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE find;

    if (!GetSystemDirectoryW(directory, _countof(directory)))
        return savers;
    find = FindFirstFileW((std::wstring(directory) + L"\\*.scr").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return savers;
    do
    {
        ScreenSaver saver;
        WCHAR name[256];
        HMODULE module;

        saver.Path = std::wstring(directory) + L"\\" + data.cFileName;
        saver.Name = data.cFileName;
        saver.Name.erase(saver.Name.rfind(L'.'));
        module = LoadLibraryExW(saver.Path.c_str(), NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (module)
        {
            if (LoadStringW(module, 1, name, _countof(name)) > 0)
                saver.Name = name;
            FreeLibrary(module);
        }
        savers.push_back(saver);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    std::sort(savers.begin(), savers.end(),
              [](const ScreenSaver &a, const ScreenSaver &b) { return lstrcmpiW(a.Name.c_str(), b.Name.c_str()) < 0; });
    return savers;
}

static const UINT ScreenSaverMinutes[] = { 1, 2, 3, 5, 10, 15, 20, 30, 45, 60 };

static void
SetScreenSaver(const std::wstring &path)
{
    if (path.empty())
    {
        HKEY key;

        if (RegOpenKeyExW(HKEY_CURRENT_USER, DESKTOP_KEY, 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS)
        {
            RegDeleteValueW(key, L"SCRNSAVE.EXE");
            RegCloseKey(key);
        }
    }
    else
    {
        WriteString(HKEY_CURRENT_USER, DESKTOP_KEY, L"SCRNSAVE.EXE", path);
    }
    SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, !path.empty(), NULL, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

void
BuildLockScreen(PageBuilder &page)
{
    std::vector<ScreenSaver> savers;
    std::vector<std::wstring> names, waits;
    std::wstring current;
    BOOL active = FALSE, secure = FALSE;
    UINT timeout = 600;
    int selected = 0, wait = 0;

    if (!page.Indexing)
    {
        savers = ScreenSavers();
        current = ReadString(HKEY_CURRENT_USER, DESKTOP_KEY, L"SCRNSAVE.EXE");
        SystemParametersInfoW(SPI_GETSCREENSAVEACTIVE, 0, &active, 0);
        SystemParametersInfoW(SPI_GETSCREENSAVETIMEOUT, 0, &timeout, 0);
        SystemParametersInfoW(SPI_GETSCREENSAVESECURE, 0, &secure, 0);
    }
    names.push_back(Str(IDS_NONE));
    for (size_t i = 0; i < savers.size(); i++)
    {
        names.push_back(savers[i].Name);
        if (active && !lstrcmpiW(savers[i].Path.c_str(), current.c_str()))
            selected = (int)i + 1;
    }
    for (UINT i = 0; i < _countof(ScreenSaverMinutes); i++)
    {
        waits.push_back(Format(ScreenSaverMinutes[i] == 1 ? IDS_MINUTE : IDS_MINUTES, (ULONG)ScreenSaverMinutes[i]));
        if (ScreenSaverMinutes[i] * 60 <= timeout)
            wait = (int)i;
    }

    page.Group(Str(IDS_SCREEN_SAVER));
    page.Choice(Str(IDS_SCREEN_SAVER), Str(IDS_SCREEN_SAVER_DESC), L"desktop_20_regular", names, selected,
                [savers](int index)
                {
                    SetScreenSaver(index > 0 && index <= (int)savers.size() ? savers[index - 1].Path : std::wstring());
                }).Keywords = Str(IDS_LOCKSCREEN_KEYWORDS);
    if (selected == 0)
        return;
    page.Choice(Str(IDS_SCREEN_SAVER_WAIT), Str(IDS_SCREEN_SAVER_WAIT_DESC), L"clock_20_regular", waits, wait,
                [](int index)
                {
                    SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, ScreenSaverMinutes[index] * 60, NULL,
                                          SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
                });
    page.Toggle(Str(IDS_SCREEN_SAVER_SECURE), Str(IDS_SCREEN_SAVER_SECURE_DESC), L"lock_closed_20_regular",
                secure != FALSE,
                [](int on)
                {
                    SystemParametersInfoW(SPI_SETSCREENSAVESECURE, on != 0, NULL, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
                });
    page.Button(Str(IDS_PREVIEW), Str(IDS_SCREEN_SAVER_PREVIEW_DESC), L"desktop_20_regular", Str(IDS_PREVIEW),
                [current](int) { Launch(current.c_str(), L"/s"); });
}

static void
SetTaskbarValue(LPCWSTR key, LPCWSTR value, DWORD data)
{
    WriteDword(HKEY_CURRENT_USER, key, value, data);
    BroadcastSetting(L"TraySettings");
}

static void
AddTaskbarToggle(PageBuilder &page, UINT title, UINT detail, LPCWSTR icon, LPCWSTR key, LPCWSTR value,
                 DWORD fallback, bool invert)
{
    DWORD data = ReadDword(HKEY_CURRENT_USER, key, value, fallback);
    std::wstring keyText = key, valueText = value;

    page.Toggle(Str(title), detail ? Str(detail) : std::wstring(), icon, invert ? data == 0 : data != 0,
                [keyText, valueText, invert](int on)
                {
                    SetTaskbarValue(keyText.c_str(), valueText.c_str(), invert ? !on : (on != 0));
                });
}

void
BuildTaskbar(PageBuilder &page)
{
    APPBARDATA bar = { sizeof(bar) };
    std::vector<std::wstring> places;
    UINT_PTR state;
    DWORD place;

    bar.hWnd = FindWindowW(L"Shell_TrayWnd", NULL);
    state = page.Indexing ? 0 : SHAppBarMessage(ABM_GETSTATE, &bar);
    AddTaskbarLayout(page);

    page.Group(Str(IDS_TASKBAR_BEHAVIORS));
    page.Toggle(Str(IDS_AUTOHIDE), Str(IDS_AUTOHIDE_DESC), L"panel_bottom_20_regular", (state & ABS_AUTOHIDE) != 0,
                [state](int on)
                {
                    APPBARDATA bar = { sizeof(bar) };
                    bar.hWnd = FindWindowW(L"Shell_TrayWnd", NULL);
                    bar.lParam = on ? (state | ABS_AUTOHIDE) : (state & ~ABS_AUTOHIDE);
                    SHAppBarMessage(ABM_SETSTATE, &bar);
                }).Enabled = page.Indexing || bar.hWnd != NULL;
    AddTaskbarToggle(page, IDS_SMALL_BUTTONS, 0, L"apps_20_regular", ADVANCED_KEY, L"TaskbarSmallIcons", 1, false);
    AddTaskbarToggle(page, IDS_COMBINE_BUTTONS, IDS_COMBINE_BUTTONS_DESC, L"window_multiple_20_regular", ADVANCED_KEY,
                     L"TaskbarGlomming", 0, false);
    AddTaskbarToggle(page, IDS_SHOW_DESKTOP_CORNER, IDS_SHOW_DESKTOP_CORNER_DESC, L"desktop_20_regular", ADVANCED_KEY,
                     L"TaskbarSd", 1, false);
    /* TODO: centre the taskbar buttons with the same TaskbarAl value */
    AddTaskbarToggle(page, IDS_START_CENTER, IDS_START_CENTER_DESC, L"panel_bottom_20_regular", ADVANCED_KEY,
                     L"TaskbarAl", 0, false);

    AddTaskbarToggle(page, IDS_TASKBAR_ALL_DISPLAYS, IDS_TASKBAR_ALL_DISPLAYS_DESC, L"desktop_20_regular", ADVANCED_KEY,
                     L"MMTaskbarEnabled", 1, false);
    places.push_back(Str(IDS_TASKBAR_APPS_ALL));
    places.push_back(Str(IDS_TASKBAR_APPS_MAIN_WINDOW));
    places.push_back(Str(IDS_TASKBAR_APPS_WINDOW));
    place = ReadDword(HKEY_CURRENT_USER, ADVANCED_KEY, L"MMTaskbarMode", 0);
    page.Choice(Str(IDS_TASKBAR_APPS_ON), Str(IDS_TASKBAR_APPS_ON_DESC), L"window_multiple_20_regular", places,
                place < places.size() ? (int)place : 0,
                [](int index) { SetTaskbarValue(ADVANCED_KEY, L"MMTaskbarMode", index); });

    page.Group(Str(IDS_SYSTEM_TRAY));
    AddTaskbarToggle(page, IDS_SHOW_SECONDS, 0, L"clock_20_regular", ADVANCED_KEY, L"ShowSeconds", 0, false);
    AddTaskbarToggle(page, IDS_HIDE_INACTIVE_ICONS, IDS_HIDE_INACTIVE_ICONS_DESC, L"apps_list_20_regular", EXPLORER_KEY,
                     L"EnableAutotray", 1, false);
}

static int CALLBACK
FontFamilyProc(const LOGFONTW *font, const TEXTMETRICW *metrics, DWORD type, LPARAM parameter)
{
    std::vector<std::pair<std::wstring, DWORD>> *families = (std::vector<std::pair<std::wstring, DWORD>> *)parameter;

    UNREFERENCED_PARAMETER(metrics);
    if (font->lfFaceName[0] == L'@')
        return 1;
    for (size_t i = 0; i < families->size(); i++)
    {
        if (!lstrcmpiW((*families)[i].first.c_str(), font->lfFaceName))
            return 1;
    }
    families->push_back(std::make_pair(std::wstring(font->lfFaceName), type));
    return 1;
}

static void
InstallFont(HWND owner)
{
    WCHAR file[MAX_PATH] = L"", fonts[MAX_PATH];
    std::wstring filter = Str(IDS_FONT_FILTER), target, name;
    OPENFILENAMEW ofn = { sizeof(ofn) };

    std::replace(filter.begin(), filter.end(), L'|', L'\0');
    filter.push_back(L'\0');
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = file;
    ofn.nMaxFile = _countof(file);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&ofn) || FAILED(SHGetFolderPathW(NULL, CSIDL_FONTS, NULL, SHGFP_TYPE_CURRENT, fonts)))
        return;
    target = std::wstring(fonts) + L"\\" + PathFindFileNameW(file);
    if (!CopyFileW(file, target.c_str(), TRUE) && GetLastError() != ERROR_FILE_EXISTS)
    {
        ShowError(owner, GetLastError());
        return;
    }
    if (!AddFontResourceW(target.c_str()))
    {
        ShowError(owner, ERROR_INVALID_DATA);
        return;
    }
    name = PathFindFileNameW(file);
    name = name.substr(0, name.find_last_of(L'.')) + L" (TrueType)";
    if (!WriteString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", name.c_str(),
                     PathFindFileNameW(file)))
        ShowError(owner, ERROR_ACCESS_DENIED);
    SendMessageTimeoutW(HWND_BROADCAST, WM_FONTCHANGE, 0, 0, SMTO_ABORTIFHUNG, 2000, NULL);
}

void
BuildFonts(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    std::vector<std::pair<std::wstring, DWORD>> families;
    LOGFONTW query = { };
    HDC dc;

    page.Group();
    page.Button(Str(IDS_INSTALL_FONT), Str(IDS_INSTALL_FONT_DESC), L"add_circle_20_regular", Str(IDS_BROWSE),
                [host](int) { InstallFont(host->Window()); });
    page.Link(Str(IDS_FONTS_FOLDER), Str(IDS_FONTS_FOLDER_DESC), L"folder_open_20_regular",
              [](int)
              {
                  WCHAR path[MAX_PATH];
                  if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_FONTS, NULL, SHGFP_TYPE_CURRENT, path)))
                      ShellExecuteW(NULL, L"open", path, NULL, NULL, SW_SHOWNORMAL);
              });
    if (page.Indexing)
        return;
    dc = GetDC(NULL);
    query.lfCharSet = DEFAULT_CHARSET;
    EnumFontFamiliesExW(dc, &query, FontFamilyProc, (LPARAM)&families, 0);
    ReleaseDC(NULL, dc);
    std::sort(families.begin(), families.end(), [](const std::pair<std::wstring, DWORD> &a,
                                                   const std::pair<std::wstring, DWORD> &b)
              { return lstrcmpiW(a.first.c_str(), b.first.c_str()) < 0; });
    page.Group(Format(IDS_FONT_COUNT, (UINT)families.size()));
    for (size_t i = 0; i < families.size(); i++)
    {
        UINT type = (families[i].second & TRUETYPE_FONTTYPE) ? IDS_FONT_TRUETYPE :
                    ((families[i].second & RASTER_FONTTYPE) ? IDS_FONT_RASTER : IDS_FONT_VECTOR);
        page.Info(families[i].first, Str(type), L"text_font_20_regular");
    }
}
