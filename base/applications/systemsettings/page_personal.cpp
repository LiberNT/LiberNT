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
#include <libernt/lntspi.h>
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
        { LntSurfaceTintOff, IDS_OPT_OFF },
        { LntSurfaceTintAzure, IDS_OPT_TINT_AZURE },
        { LntSurfaceTintIndigo, IDS_OPT_TINT_INDIGO },
        { LntSurfaceTintViolet, IDS_OPT_TINT_VIOLET },
        { LntSurfaceTintPink, IDS_OPT_TINT_PINK },
        { LntSurfaceTintRed, IDS_OPT_TINT_RED },
        { LntSurfaceTintOrange, IDS_OPT_TINT_ORANGE },
        { LntSurfaceTintAmber, IDS_OPT_TINT_AMBER },
        { LntSurfaceTintGreen, IDS_OPT_TINT_GREEN },
        { LntSurfaceTintTeal, IDS_OPT_TINT_TEAL },
    };
    static const THEME_CHOICE Blurs[] = {
        { 0, IDS_OPT_OFF },
        { 50, IDS_OPT_SOFT },
        { LNT_BLUR_STRENGTH_MAX, IDS_OPT_STRONG },
    };
    static const THEME_CHOICE Speeds[] = {
        { 50, IDS_OPT_ANIMATION_FAST },
        { 100, IDS_OPT_ANIMATION_NORMAL },
        { 200, IDS_OPT_ANIMATION_SLOW },
    };
    static_assert(_countof(Tints) == LntSurfaceTintCount, "Every surface tint needs a name");

    AddThemeOption(page, IDS_OPT_SURFACE_TINT, IDS_OPT_SURFACE_TINT_DESC, L"color_20_regular", LntOptionSurfaceTint,
                   NamedChoices(Tints, _countof(Tints)));
    AddThemeOption(page, IDS_OPT_BLUR_STRENGTH, IDS_OPT_BLUR_STRENGTH_DESC, L"window_apps_20_regular",
                   LntOptionBlurStrength, NamedChoices(Blurs, _countof(Blurs)));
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

static SettingRow &
AddThemeChoice(PageBuilder &page, ThemeList Themes, std::vector<std::wstring> *Known = NULL)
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
    if (Known)
        *Known = Ids;
    SettingRow &Row = page.Choice(Str(IDS_THEME), Str(IDS_THEME_DESC), L"paint_brush_20_regular", Options, Selected,
                                  [Ids](int index) { ApplyThemeChoice(index, Ids); });
    Row.Keywords = Str(IDS_THEME_KEYWORDS);
    return Row;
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

static void
AddTransparency(PageBuilder &page, DWORD Effects)
{
    page.Toggle(Str(IDS_TRANSPARENCY), Str(IDS_TRANSPARENCY_DESC), L"window_apps_20_regular",
                (Effects & DWM_EFFECT_ACRYLIC) != 0, [](int on) { SetEffect(DWM_EFFECT_ACRYLIC, on != 0); });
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
    page.Navigate(Str(IDS_THEMES), Str(IDS_THEMES_DESC), L"paint_brush_20_regular", PageId::Themes).Keywords =
        Str(IDS_THEME_KEYWORDS);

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
    AddTransparency(page, effects);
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

struct PreviewColors
{
    COLORREF Desktop;
    COLORREF Panel;
    COLORREF Title;
    COLORREF View;
    COLORREF Text;
    COLORREF Accent;
};

static COLORREF
MixColors(COLORREF From, COLORREF To, int Percent)
{
    return RGB(GetRValue(From) + (GetRValue(To) - GetRValue(From)) * Percent / 100,
               GetGValue(From) + (GetGValue(To) - GetGValue(From)) * Percent / 100,
               GetBValue(From) + (GetBValue(To) - GetBValue(From)) * Percent / 100);
}

/* Id: a global theme, an empty string for LiberNT's own look, or NULL for Classic.
 * Active: that theme is in use, so take its colours with the accent the user has. */
static PreviewColors
ThemePreviewColors(LPCWSTR Id, bool Active = false)
{
    typedef HRESULT(WINAPI *PFN_LOAD)(PCWSTR, HLNTCOLORS *);
    typedef HRESULT(WINAPI *PFN_LOAD_ACTIVE)(HLNTCOLORS *);
    typedef VOID(WINAPI *PFN_CLOSE)(HLNTCOLORS);
    typedef HRESULT(WINAPI *PFN_COLOR)(HLNTCOLORS, LNT_COLOR_SET, LNT_COLOR_STATE, LNT_COLOR_ROLE, COLORREF *);
    typedef HRESULT(WINAPI *PFN_WM_COLOR)(HLNTCOLORS, LNT_WM_COLOR, COLORREF *);
    static const PreviewColors Classic = { RGB(0x3A, 0x6E, 0xA5), RGB(0xD4, 0xD0, 0xC8), RGB(0x0A, 0x24, 0x6A),
                                           RGB(0xFF, 0xFF, 0xFF), RGB(0, 0, 0), RGB(0x0A, 0x24, 0x6A) };
    static const PreviewColors Light = { RGB(0x9C, 0xC3, 0xEC), RGB(0xF3, 0xF3, 0xF3), RGB(0xF3, 0xF3, 0xF3),
                                         RGB(0xFF, 0xFF, 0xFF), RGB(0x1B, 0x1B, 0x1B), RGB(0x00, 0x5F, 0xB8) };
    static const PreviewColors Dark = { RGB(0x1F, 0x3A, 0x5C), RGB(0x20, 0x20, 0x20), RGB(0x20, 0x20, 0x20),
                                        RGB(0x2B, 0x2B, 0x2B), RGB(0xFF, 0xFF, 0xFF), RGB(0x60, 0xCD, 0xFF) };
    HMODULE Engine = ThemeEngine();
    PFN_LOAD pLoad = Engine ? (PFN_LOAD)GetProcAddress(Engine, "LntThemeLoadGlobalColorScheme") : NULL;
    PFN_LOAD_ACTIVE pActive = Engine ? (PFN_LOAD_ACTIVE)GetProcAddress(Engine, "LntThemeLoadActiveColorScheme") : NULL;
    PFN_CLOSE pClose = Engine ? (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseColorScheme") : NULL;
    PFN_COLOR pColor = Engine ? (PFN_COLOR)GetProcAddress(Engine, "LntThemeGetSchemeColor") : NULL;
    PFN_WM_COLOR pWmColor = Engine ? (PFN_WM_COLOR)GetProcAddress(Engine, "LntThemeGetWmColor") : NULL;
    PreviewColors Colors = DwmSettingsReadColorScheme() == DWM_COLOR_SCHEME_DARK ? Dark : Light;
    HLNTCOLORS Scheme = NULL;

    if (!Id)
        return Classic;
    if (!*Id || !pLoad || !pActive || !pClose || !pColor || !pWmColor ||
        FAILED(Active ? pActive(&Scheme) : pLoad(Id, &Scheme)) || !Scheme)
        return Colors;
    pColor(Scheme, LntColorSetWindow, LntColorStateActive, LntBackgroundNormal, &Colors.Panel);
    Colors.Title = Colors.Panel;
    pWmColor(Scheme, LntWmActiveBackground, &Colors.Title);
    pColor(Scheme, LntColorSetView, LntColorStateActive, LntBackgroundNormal, &Colors.View);
    pColor(Scheme, LntColorSetView, LntColorStateActive, LntForegroundNormal, &Colors.Text);
    pColor(Scheme, LntColorSetSelection, LntColorStateActive, LntBackgroundNormal, &Colors.Accent);
    Colors.Desktop = MixColors(Colors.Panel, Colors.Accent, 35);
    pClose(Scheme);
    return Colors;
}

struct PreviewShape
{
    LNT_THEME_PREVIEW Theme;
    bool Classic;
    bool Aero;
};

/* Id: as for ThemePreviewColors */
static PreviewShape
ThemePreviewShape(LPCWSTR Id)
{
    typedef HRESULT(WINAPI *PFN_PREVIEW)(PCWSTR, PLNT_THEME_PREVIEW);
    PFN_PREVIEW pPreview =
        ThemeEngine() ? (PFN_PREVIEW)GetProcAddress(ThemeEngine(), "LntThemeGetGlobalPreview") : NULL;
    PreviewShape Shape = {};

    Shape.Classic = !Id;
    if (Id && *Id && pPreview && pPreview(Id, &Shape.Theme) == S_OK)
        return Shape;
    Shape.Theme.Shadow = !Shape.Classic;
    Shape.Aero = !Shape.Classic;
    return Shape;
}

/* Draws the parts of the desktop in a theme's picture, in units of a 400 pixel wide screen */
class PreviewCanvas
{
public:
    PreviewCanvas(Gdiplus::Graphics &Graphics) : m_Graphics(Graphics)
    {
    }

    void Box(float X, float Y, float Width, float Height, COLORREF Color, float Radius = 0.0f, BYTE Alpha = 255)
    {
        Gdiplus::SolidBrush Brush(Paint(Color, Alpha));

        if (Radius <= 0.0f)
        {
            m_Graphics.FillRectangle(&Brush, X, Y, Width, Height);
            return;
        }
        Gdiplus::GraphicsPath Path(Gdiplus::FillModeAlternate);

        Round(Path, X, Y, Width, Height, Radius);
        m_Graphics.FillPath(&Brush, &Path);
    }

    void Frame(float X, float Y, float Width, float Height, COLORREF Color, float Radius = 0.0f, float Thick = 1.0f)
    {
        Gdiplus::Pen Pen(Paint(Color, 255), Thick);
        Gdiplus::GraphicsPath Path(Gdiplus::FillModeAlternate);

        Round(Path, X + Thick / 2, Y + Thick / 2, Width - Thick, Height - Thick, Radius);
        m_Graphics.DrawPath(&Pen, &Path);
    }

    void Line(float X1, float Y1, float X2, float Y2, COLORREF Color, float Thick = 1.6f)
    {
        Gdiplus::Pen Pen(Paint(Color, 255), Thick);

        m_Graphics.DrawLine(&Pen, X1, Y1, X2, Y2);
    }

    /* A raised or sunken edge of the Classic look */
    void Edge(float X, float Y, float Width, float Height, bool Raised)
    {
        const COLORREF Light = RGB(255, 255, 255), Dark = RGB(0x70, 0x6C, 0x64);

        Box(X, Y, Width, 1.5f, Raised ? Light : Dark);
        Box(X, Y, 1.5f, Height, Raised ? Light : Dark);
        Box(X, Y + Height - 1.5f, Width, 1.5f, Raised ? Dark : Light);
        Box(X + Width - 1.5f, Y, 1.5f, Height, Raised ? Dark : Light);
    }

    void Folder(float X, float Y, float Size)
    {
        Box(X, Y + Size * 0.12f, Size * 0.5f, Size * 0.4f, RGB(0xE0, 0x9A, 0x12), Size * 0.1f);
        Box(X, Y + Size * 0.26f, Size, Size * 0.62f, RGB(0xFF, 0xC0, 0x33), Size * 0.1f);
    }

    void Terminal(float X, float Y, float Size)
    {
        Box(X, Y + Size * 0.08f, Size, Size * 0.84f, RGB(0x4A, 0x4A, 0x4A), Size * 0.14f);
        Line(X + Size * 0.22f, Y + Size * 0.3f, X + Size * 0.44f, Y + Size * 0.5f, RGB(255, 255, 255), Size * 0.1f);
        Line(X + Size * 0.44f, Y + Size * 0.5f, X + Size * 0.22f, Y + Size * 0.7f, RGB(255, 255, 255), Size * 0.1f);
        Line(X + Size * 0.52f, Y + Size * 0.7f, X + Size * 0.8f, Y + Size * 0.7f, RGB(255, 255, 255), Size * 0.1f);
    }

    void Logo(float X, float Y, float Size, COLORREF Color, COLORREF Back)
    {
        Frame(X + Size * 0.28f, Y, Size * 0.72f, Size * 0.72f, Color, 0.0f, Size * 0.17f);
        Box(X, Y + Size * 0.28f, Size * 0.72f, Size * 0.72f, Back);
        Frame(X, Y + Size * 0.28f, Size * 0.72f, Size * 0.72f, Color, 0.0f, Size * 0.17f);
    }

    void Clip(float X, float Y, float Width, float Height, float Radius)
    {
        Gdiplus::GraphicsPath Path(Gdiplus::FillModeAlternate);

        Round(Path, X, Y, Width, Height, Radius);
        m_Graphics.SetClip(&Path);
    }

    void Unclip()
    {
        m_Graphics.ResetClip();
    }

private:
    static Gdiplus::Color Paint(COLORREF Color, BYTE Alpha)
    {
        return Gdiplus::Color(Alpha, GetRValue(Color), GetGValue(Color), GetBValue(Color));
    }

    static void Round(Gdiplus::GraphicsPath &Path, float X, float Y, float Width, float Height, float Radius)
    {
        float Size = min(Radius * 2.0f, min(Width, Height));

        if (Size <= 0.0f)
        {
            Path.AddRectangle(Gdiplus::RectF(X, Y, Width, Height));
            return;
        }
        Path.AddArc(X, Y, Size, Size, 180.0f, 90.0f);
        Path.AddArc(X + Width - Size, Y, Size, Size, 270.0f, 90.0f);
        Path.AddArc(X + Width - Size, Y + Height - Size, Size, Size, 0.0f, 90.0f);
        Path.AddArc(X, Y + Height - Size, Size, Size, 90.0f, 90.0f);
        Path.CloseFigure();
    }

    Gdiplus::Graphics &m_Graphics;
};

static bool
IsDarkColor(COLORREF Color)
{
    return GetRValue(Color) * 299 + GetGValue(Color) * 587 + GetBValue(Color) * 114 < 128000;
}

static void
DrawPreviewCaption(PreviewCanvas &Canvas, const PreviewColors &Colors, const PreviewShape &Shape, float Right, float Top,
                   float Height)
{
    COLORREF Glyph = IsDarkColor(Colors.Title) ? RGB(255, 255, 255) : RGB(0x20, 0x20, 0x20);
    float Middle = Top + Height / 2;

    if (Shape.Classic)
    {
        for (int i = 0; i < 3; i++)
        {
            float X = Right - 20 - (2 - i) * 17 - (i < 2 ? 2 : 0), Y = Middle - 7;

            Canvas.Box(X, Y, 16, 14, Colors.Panel);
            Canvas.Edge(X, Y, 16, 14, true);
            if (i == 0)
                Canvas.Line(X + 4, Y + 10, X + 10, Y + 10, 0, 2);
            else if (i == 1)
                Canvas.Frame(X + 4, Y + 3, 8, 7, 0, 0, 1.5f);
            else
            {
                Canvas.Line(X + 5, Y + 4, X + 11, Y + 10, 0);
                Canvas.Line(X + 11, Y + 4, X + 5, Y + 10, 0);
            }
        }
        return;
    }
    if (Shape.Aero || Shape.Theme.Caption == LntCaptionOxygen)
    {
        COLORREF Button = MixColors(Colors.Title, IsDarkColor(Colors.Title) ? RGB(255, 255, 255) : RGB(0, 0, 0), 22);

        Canvas.Box(Right - 78, Top, 22, 14, Button);
        Canvas.Box(Right - 55, Top, 22, 14, Button);
        Canvas.Box(Right - 32, Top, 26, 14, RGB(0xC4, 0x32, 0x2B));
        Canvas.Line(Right - 71, Top + 9, Right - 63, Top + 9, RGB(255, 255, 255), 2);
        Canvas.Frame(Right - 48, Top + 4, 8, 7, RGB(255, 255, 255), 0, 1.6f);
        Canvas.Line(Right - 22, Top + 4, Right - 16, Top + 10, RGB(255, 255, 255), 1.8f);
        Canvas.Line(Right - 16, Top + 4, Right - 22, Top + 10, RGB(255, 255, 255), 1.8f);
        return;
    }
    if (Shape.Theme.Caption == LntCaptionBreeze)
    {
        for (int i = 0; i < 2; i++)
        {
            float X = Right - 54 + i * 19, Tip = i ? -2.5f : 2.5f;

            Canvas.Line(X - 5, Middle - Tip, X, Middle + Tip, Glyph);
            Canvas.Line(X, Middle + Tip, X + 5, Middle - Tip, Glyph);
        }
    }
    else
    {
        Canvas.Line(Right - 64, Middle, Right - 55, Middle, Glyph);
        Canvas.Frame(Right - 42, Middle - 4.5f, 9, 9, Glyph, 0, 1.5f);
    }
    Canvas.Line(Right - 20, Middle - 4.5f, Right - 11, Middle + 4.5f, Glyph);
    Canvas.Line(Right - 11, Middle - 4.5f, Right - 20, Middle + 4.5f, Glyph);
}

static void
DrawPreviewWindow(PreviewCanvas &Canvas, const PreviewColors &Colors, const PreviewShape &Shape, float Left, float Top,
                  float Width, float Height)
{
    const bool Plain = !Shape.Classic && !Shape.Aero && Shape.Theme.Caption == LntCaptionPlain;
    const bool Solid = Shape.Classic || (!Shape.Aero && !Shape.Theme.HasShellColors);
    const float Radius = Shape.Classic ? 0.0f : Shape.Theme.CornerRadius ? Shape.Theme.CornerRadius * 0.75f : 5.0f;
    const float Caption = Shape.Classic ? 22.0f : 26.0f, Side = 84.0f, Field = Plain ? 8.0f : Shape.Classic ? 0.0f : 2.0f;
    const float Row = Plain ? 4.0f : Shape.Classic ? 0.0f : 2.0f;
    const COLORREF Line = MixColors(Colors.View, Colors.Text, 45);
    const COLORREF Accents[] = { RGB(0x2B, 0x88, 0xD8), RGB(0x2E, 0xA0, 0x6B), RGB(0xE0, 0x6C, 0x3C), RGB(0x8A, 0x5C, 0xD0) };
    COLORREF Sidebar = Shape.Classic || Shape.Theme.HasShellColors ? Colors.Panel : Colors.View;
    COLORREF Selected = Solid ? Colors.Accent : MixColors(Sidebar, Colors.Text, 14);
    float Body = Top + Caption, Bottom = Top + Height, X = Left + Side;

    if (Shape.Theme.HasShellColors)
    {
        Sidebar = Shape.Theme.Glass ? MixColors(Shape.Theme.Window, Colors.Desktop, 55) : Shape.Theme.Window;
        Selected = Shape.Theme.Glass ? MixColors(Sidebar, Colors.Text, 14) : Shape.Theme.Selected;
    }
    if (Shape.Theme.Shadow)
    {
        for (int i = 5; i > 0; i--)
            Canvas.Box(Left - i, Top - i + 3, Width + i * 2, Height + i * 2, 0, Radius + i, 14);
    }
    Canvas.Box(Left - 1, Top - 1, Width + 2, Height + 2, MixColors(Colors.Panel, Colors.Text, Shape.Classic ? 45 : 22),
               Radius > 0 ? Radius + 1 : 0);
    Canvas.Clip(Left, Top, Width, Height, Radius);
    Canvas.Box(Left, Top, Width, Height, Colors.View);
    Canvas.Box(Left, Top, Width, Caption, Colors.Title);
    if (Shape.Classic)
        Canvas.Edge(Left, Top, Width, Height, true);
    Canvas.Box(Left + (Shape.Classic ? 2 : 0), Body, Side, Height - Caption - (Shape.Classic ? 2 : 0), Sidebar);
    if (Shape.Theme.Glass)
        Canvas.Box(Left, Top, Side, Caption, Sidebar);
    Canvas.Folder(Left + 9, Top + Caption / 2 - 6, 12);
    Canvas.Box(Left + 26, Top + Caption / 2 - 2.5f, 42, 5,
               IsDarkColor(Shape.Theme.Glass ? Sidebar : Colors.Title) ? RGB(255, 255, 255) : RGB(0x40, 0x40, 0x40), 2.5f);
    DrawPreviewCaption(Canvas, Colors, Shape, Left + Width, Top, Caption);

    for (int i = 0; i < 4; i++)
    {
        float Y = Body + 7 + i * 22;

        if (Y + 18 > Bottom)
            break;
        if (i == 1)
            Canvas.Box(Left + 5, Y, Side - 10, 18, Selected, Row);
        Canvas.Box(Left + 11, Y + 4, 10, 10, Accents[i], 2);
        Canvas.Box(Left + 27, Y + 6.5f, i % 2 ? 34.0f : 42.0f, 5,
                   i == 1 && Solid ? (IsDarkColor(Colors.Accent) ? RGB(255, 255, 255) : RGB(0x20, 0x20, 0x20)) :
                                     MixColors(Sidebar, Colors.Text, 60), 2.5f);
    }

    Canvas.Box(X + 12, Body + 8, Width - Side - 24, 17, MixColors(Colors.View, Colors.Text, Shape.Classic ? 0 : 6), Field);
    if (Shape.Classic)
        Canvas.Edge(X + 12, Body + 8, Width - Side - 24, 17, false);
    else
        Canvas.Frame(X + 12, Body + 8, Width - Side - 24, 17, MixColors(Colors.View, Colors.Text, 18), Field);
    Canvas.Box(X + 21, Body + 14, 58, 5, MixColors(Colors.View, Colors.Text, 32), 2.5f);
    for (int i = 0; Body + 33 + i * 19 + 14 < Bottom - 30; i++)
    {
        float Y = Body + 33 + i * 19;

        Canvas.Folder(X + 14, Y, 14);
        Canvas.Box(X + 35, Y + 5, i % 2 ? 48.0f : 66.0f, 5, Line, 2.5f);
        Canvas.Box(X + Width - Side - 62, Y + 5, 40, 5, MixColors(Colors.View, Colors.Text, 25), 2.5f);
    }
    if (Shape.Classic)
    {
        Canvas.Box(X + 14, Bottom - 24, 13, 13, Colors.View);
        Canvas.Edge(X + 14, Bottom - 24, 13, 13, false);
        Canvas.Line(X + 17, Bottom - 18, X + 20, Bottom - 15, Colors.Text, 2);
        Canvas.Line(X + 20, Bottom - 15, X + 25, Bottom - 21, Colors.Text, 2);
    }
    else
    {
        Canvas.Box(X + 14, Bottom - 25, 28, 14, Colors.Accent, 7);
        Canvas.Box(X + 30, Bottom - 23, 10, 10, IsDarkColor(Colors.Accent) ? RGB(255, 255, 255) : RGB(0x20, 0x20, 0x20), 5);
    }
    {
        float Wide = 56, Left2 = Left + Width - Wide - 12, Y = Bottom - 27;
        COLORREF Face = Shape.Classic ? Colors.Panel : Colors.Accent;

        Canvas.Box(Left2, Y, Wide, 18, Face, Plain ? (Shape.Theme.Glass ? 9.0f : 5.0f) : Field);
        if (Shape.Classic)
            Canvas.Edge(Left2, Y, Wide, 18, true);
        Canvas.Box(Left2 + 13, Y + 6.5f, Wide - 26, 5, IsDarkColor(Face) ? RGB(255, 255, 255) : RGB(0x20, 0x20, 0x20), 2.5f);
    }
    Canvas.Unclip();
}

static void
DrawPreviewTaskbar(PreviewCanvas &Canvas, const PreviewColors &Colors, const PreviewShape &Shape, float Width, float Height,
                   float Inset)
{
    const bool Oxygen = Shape.Theme.Caption == LntCaptionOxygen, Dock = Shape.Theme.Panel.LengthMode == LntPanelLengthFit;
    const LNT_PANEL_ALIGNMENT Align = Shape.Theme.Panel.Alignment;
    const float Tall = Shape.Classic ? 24.0f : Dock ? 34.0f : 30.0f, Top = Height - Tall, Icon = 16.0f;
    const float Step = Shape.Classic ? 0.0f : 32.0f, Y = Top + (Tall - Icon) / 2;
    COLORREF Bar = Oxygen ? RGB(0, 0, 0) : Shape.Theme.Glass ? MixColors(Colors.Panel, Colors.Desktop, 40) :
                   Shape.Theme.HasShellColors ? Shape.Theme.Window : Colors.Panel;
    COLORREF Ink = IsDarkColor(Bar) ? RGB(255, 255, 255) : RGB(0x30, 0x30, 0x30);
    float X = Inset + 12, Right = Width - Inset;

    Canvas.Box(0, Top, Width, Tall, Bar);
    Canvas.Box(0, Top, Width, 1, MixColors(Bar, Shape.Classic ? RGB(255, 255, 255) : Ink, Shape.Classic ? 100 : 14));
    if (Shape.Classic)
    {
        Canvas.Edge(Inset + 4, Top + 4, 44, 17, true);
        Canvas.Logo(Inset + 8, Top + 7, 11, RGB(0x00, 0x78, 0xC8), Bar);
        Canvas.Box(Inset + 23, Top + 10, 19, 5, Ink);
        for (int i = 0; i < 2; i++)
        {
            X = Inset + 54 + i * 80;
            Canvas.Box(X, Top + 4, 76, 17, MixColors(Bar, RGB(255, 255, 255), i ? 45 : 0));
            Canvas.Edge(X, Top + 4, 76, 17, !i);
            if (i)
                Canvas.Folder(X + 5, Top + 7, 11);
            else
                Canvas.Terminal(X + 5, Top + 7, 11);
            Canvas.Box(X + 21, Top + 10, 44, 5, Ink);
        }
        Canvas.Edge(Right - 70, Top + 4, 66, 17, false);
        Canvas.Box(Right - 62, Top + 8, 9, 9, RGB(0x2B, 0x88, 0xD8));
        Canvas.Box(Right - 44, Top + 10, 32, 5, Ink);
        return;
    }
    if (Dock && Align == LntPanelAlignCenter)
        X = (Width - Step * 2 - Icon) / 2;
    else if (Dock && Align == LntPanelAlignRight)
        X = Right - 100 - Step * 2 - Icon;
    Canvas.Logo(X, Y, Icon, Shape.Aero ? Ink : RGB(0x00, 0x78, 0xC8), Bar);
    for (int i = 1; i < 3; i++)
    {
        float At = X + Step * i;

        if (Shape.Aero)
            Canvas.Frame(At - 7, Top + 2, 30, Tall - 3, MixColors(Bar, Ink, 30));
        if (Shape.Aero || (i == 2 && !Dock && Shape.Theme.RunningDots == 0))
            Canvas.Box(At - 7, Top + 2, 30, Tall - 3, Shape.Aero || Oxygen ? Ink : Colors.Accent, 0, i == 2 ? 70 : 20);
        else if (i == 2)
            Canvas.Box(At - 6, Y - 6, 28, 28, Dock ? Ink : Colors.Accent, Dock ? 14.0f : 6.0f, Dock ? 45 : 35);
        if (i == 1)
            Canvas.Terminal(At, Y, Icon);
        else
            Canvas.Folder(At, Y, Icon);
        if (Dock)
            Canvas.Box(At + Icon / 2 - 1.5f, Height - 6, 3, 3, Ink, 1.5f);
        else if (Shape.Theme.RunningDots)
            Canvas.Box(At + (i == 2 ? 2.0f : 5.0f), Height - 4, i == 2 ? 12.0f : 6.0f, 3, i == 2 ? Colors.Accent : Ink, 1.5f);
    }
    Canvas.Frame(Right - 84, Top + Tall / 2 - 5, 12, 9, Ink, 1, 1.6f);
    Canvas.Box(Right - 64, Top + Tall / 2 - 2, 4, 5, Ink);
    Canvas.Line(Right - 60, Top + Tall / 2 - 5, Right - 60, Top + Tall / 2 + 6, Ink, 2);
    Canvas.Box(Right - 46, Top + Tall / 2 - 6, 34, 4, Ink, 2);
    Canvas.Box(Right - 40, Top + Tall / 2 + 2, 28, 4, Ink, 2);
}

/* A drawn desktop with a window and the taskbar in the theme's colours and shapes. Screen: larger, with the wallpaper. */
static HBITMAP
ThemePicture(PreviewColors Colors, const PreviewShape &Shape, bool Screen, HBITMAP Wallpaper)
{
    const int Width = Screen ? 492 : 400, Height = Screen ? 292 : 200;
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };
    HDC Dc = CreateCompatibleDC(NULL);
    PVOID Bits = NULL;
    HBITMAP Picture = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old;
    BITMAP Source;
    RECT All = { 0, 0, Width, Height };

    if (!Dc || !Picture)
    {
        if (Dc)
            DeleteDC(Dc);
        if (Picture)
            DeleteObject(Picture);
        return NULL;
    }
    /* Oxygen's title bar is glass: it takes its colour from what is behind it */
    if (Shape.Theme.Caption == LntCaptionOxygen)
        Colors.Title = MixColors(Colors.Panel, Colors.Desktop, 50);
    Old = SelectObject(Dc, Picture);
    SetDCBrushColor(Dc, Colors.Desktop);
    FillRect(Dc, &All, (HBRUSH)GetStockObject(DC_BRUSH));
    if (Wallpaper && GetObjectW(Wallpaper, sizeof(Source), &Source) && Source.bmWidth > 0 && Source.bmHeight)
    {
        HDC From = CreateCompatibleDC(Dc);
        int High = abs(Source.bmHeight), CropWidth = min(Source.bmWidth, (LONG)MulDiv(High, Width, Height));
        int CropHeight = min(High, MulDiv(Source.bmWidth, Height, Width));

        if (From)
        {
            HGDIOBJ Before = SelectObject(From, Wallpaper);

            SetStretchBltMode(Dc, HALFTONE);
            SetBrushOrgEx(Dc, 0, 0, NULL);
            StretchBlt(Dc, 0, 0, Width, Height, From, (Source.bmWidth - CropWidth) / 2, (High - CropHeight) / 2, CropWidth,
                       CropHeight, SRCCOPY);
            SelectObject(From, Before);
            DeleteDC(From);
        }
    }
    GdiFlush();
    {
        Gdiplus::Graphics Graphics(Dc);
        PreviewCanvas Canvas(Graphics);
        const float Scale = Width / 400.0f, High = Height / Scale;

        Graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        Graphics.ScaleTransform(Scale, Scale);
        DrawPreviewWindow(Canvas, Colors, Shape, 52, 16, 296, High - 64);
        /* The page cuts the sides off a tile that is narrower than its picture */
        DrawPreviewTaskbar(Canvas, Colors, Shape, 400, High, Screen ? 0.0f : 26.0f);
    }
    GdiFlush();
    for (int i = 0; i < Width * Height; i++)
        ((PULONG)Bits)[i] |= 0xFF000000;
    SelectObject(Dc, Old);
    DeleteDC(Dc);
    return Picture;
}

void
BuildThemes(PageBuilder &page)
{
    ThemeList Themes[LntThemeKindLayout + 1];
    PFN_LNT_ENUM_THEMES pEnum =
        ThemeEngine() ? (PFN_LNT_ENUM_THEMES)GetProcAddress(ThemeEngine(), "LntThemeEnumThemes") : NULL;
    std::wstring Current = ThemeSelection(LNT_THEME_VALUE_GLOBAL), Wallpaper, WallpaperName = Str(IDS_SOLID_COLOR);
    PreviewColors Colors = ThemePreviewColors(page.Indexing || IsThemeActive() ? Current.c_str() : NULL, true);
    LNTWINDOWSHADOW Shadow = { sizeof(Shadow) };
    ULONG_PTR Corners = (ULONG_PTR)GetPropW(GetDesktopWindow(), DWM_PROP_THEME_CORNER_RADIUS);
    DWORD Effects = DWM_EFFECT_ALL;
    std::vector<std::wstring> Ids;
    bool Shadows;

    if (!page.Indexing)
    {
        DwmSettingsRead(&Effects);
        Wallpaper = CurrentWallpaper();
    }
    if (!Wallpaper.empty())
    {
        WallpaperName = PathFindFileNameW(Wallpaper.c_str());
        WallpaperName = WallpaperName.substr(0, WallpaperName.rfind(L'.'));
    }
    if (!Corners)
        Corners = IsThemeActive() ? DWM_CORNER_RADIUS_96 : 0;
    Shadows = (Effects & DWM_EFFECT_SHADOWS) &&
              !(SystemParametersInfoW(SPI_GETLNTWINDOWSHADOW, 0, &Shadow, 0) && Shadow.bNone);
    if (pEnum)
        pEnum(CollectTheme, Themes);

    page.Group().Panel = true;
    {
        SettingRow &Hero = page.Hero(Str(IDS_CURRENT_THEME), std::wstring(), L"paint_brush_20_regular");

        Hero.Preview = true;
        if (!page.Indexing)
        {
            HBITMAP Image = Wallpaper.empty() ? NULL : Thumbnail(Wallpaper, 512);

            if (Wallpaper.empty())
                Colors.Desktop = GetSysColor(COLOR_DESKTOP);
            Hero.Picture = ThemePicture(Colors, ThemePreviewShape(IsThemeActive() ? Current.c_str() : NULL), true, Image);
            if (Image)
                DeleteObject(Image);
        }
    }
    page.Info(Str(IDS_PAGE_BACKGROUND), WallpaperName, L"image_20_regular");
    page.Info(Str(IDS_THEME_COLOR), Printf(L"#%02X%02X%02X", GetRValue(Colors.Accent), GetGValue(Colors.Accent),
                                           GetBValue(Colors.Accent)), L"color_20_regular");
    page.Info(Str(IDS_THEME_CORNERS), Format(IDS_PIXELS, (UINT)Corners), L"square_20_regular");
    page.Info(Str(IDS_THEME_SHADOWS), Str(Shadows ? IDS_ON : IDS_NONE), L"window_multiple_20_regular");

    page.Group(Str(IDS_CURRENT_THEME));
    {
        SettingRow &Gallery = AddThemeChoice(page, Themes[LntThemeKindGlobal], &Ids);

        Gallery.Style = ChoiceStyle::Gallery;
        Gallery.Icon = NULL;
        if (!page.Indexing)
        {
            Gallery.Pictures.push_back(ThemePicture(ThemePreviewColors(L""), ThemePreviewShape(L""), false, NULL));
            Gallery.Pictures.push_back(ThemePicture(ThemePreviewColors(NULL), ThemePreviewShape(NULL), false, NULL));
            for (const std::wstring &Id : Ids)
                Gallery.Pictures.push_back(
                    ThemePicture(ThemePreviewColors(Id.c_str()), ThemePreviewShape(Id.c_str()), false, NULL));
        }
    }

    page.Group(Str(IDS_VISUAL_EFFECTS));
    AddTransparency(page, Effects);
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
