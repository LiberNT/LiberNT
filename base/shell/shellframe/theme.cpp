/*
 * PROJECT:     LiberNT Shell Frame
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Light and dark palettes, accent color, DPI and fonts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shellframe.h"
#include <libernt/dwmframe.h>
#include <libernt/dwmsettings.h>
#include <libernt/lnttheme.h>
#include <uxtheme.h>
#include <vssym32.h>

namespace ShellFrame
{

static COLORREF
Blend(BYTE alpha, COLORREF fore, COLORREF back)
{
    return RGB((GetRValue(fore) * alpha + GetRValue(back) * (255 - alpha) + 127) / 255,
               (GetGValue(fore) * alpha + GetGValue(back) * (255 - alpha) + 127) / 255,
               (GetBValue(fore) * alpha + GetBValue(back) * (255 - alpha) + 127) / 255);
}

static COLORREF
AccentShade(int index, COLORREF fallback)
{
    BYTE palette[32];
    DWORD size = sizeof(palette);

    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                     L"AccentPalette", RRF_RT_REG_BINARY, NULL, palette, &size) == ERROR_SUCCESS &&
        size >= sizeof(palette))
    {
        const BYTE *entry = &palette[index * 4];
        return RGB(entry[0], entry[1], entry[2]);
    }
    return fallback;
}

COLORREF
AccentFromPalette(BOOL dark)
{
    return dark ? AccentShade(1, RGB(121, 186, 255)) : AccentShade(4, RGB(0, 96, 190));
}

COLORREF
SystemAccent(BOOL dark)
{
    return dark ? AccentShade(1, RGB(121, 186, 255)) : AccentShade(3, RGB(0, 113, 224));
}

COLORREF
AccentSubtle(COLORREF surface, BOOL dark, BOOL hot)
{
    const COLORREF accent = SystemAccent(dark);
    const UINT alpha = dark ? (hot ? 240 : 160) : (hot ? 180 : 120);

    return RGB((GetRValue(surface) * (1000 - alpha) + GetRValue(accent) * alpha + 500) / 1000,
               (GetGValue(surface) * (1000 - alpha) + GetGValue(accent) * alpha + 500) / 1000,
               (GetBValue(surface) * (1000 - alpha) + GetBValue(accent) * alpha + 500) / 1000);
}

Theme::Theme() :
    m_Dark(FALSE),
    m_FollowSystem(FALSE),
    m_DarkPreference(-1),
    m_HighContrast(FALSE),
    m_HighContrastDark(FALSE),
    m_Material(FALSE),
    m_MaterialDark(FALSE),
    m_ThemePalette(FALSE),
    m_ThemeDark(FALSE),
    m_SchemeSelection(FALSE),
    m_SpecSelection(FALSE),
    m_Flat(FALSE),
    m_SidebarWidth(248),
    m_CaptionHeight(48),
    m_PaneRadius(0),
    m_CaptionGlass(FALSE),
    m_MaterialKey(0),
    m_Dpi(96)
{
    ZeroMemory(&m_Colors, sizeof(m_Colors));
    ZeroMemory(m_Fonts, sizeof(m_Fonts));
}

Theme::~Theme()
{
    DestroyFonts();
}

BOOL
Theme::UpdateMaterial(HWND hwnd)
{
    BOOL active = hwnd && GetPropW(hwnd, DWM_PROP_CONTENT_BACKDROP) != NULL;
    COLORREF fill = active ? (COLORREF)((ULONG_PTR)GetPropW(hwnd, DWM_PROP_BACKDROP_COLOR) - 1) : 0;

    if (active == m_Material && (!active || fill == m_MaterialKey))
        return FALSE;
    m_Material = active;
    m_MaterialKey = fill;
    m_MaterialDark = active && GetRValue(fill) * 299 + GetGValue(fill) * 587 + GetBValue(fill) * 114 < 128000;
    BuildPalette();
    return TRUE;
}

void
Theme::Update(HWND hwnd)
{
    DWORD light = DwmSettingsReadColorScheme() == DWM_COLOR_SCHEME_LIGHT;
    HIGHCONTRASTW contrast = { sizeof(contrast) };
    COLORREF window;

    m_HighContrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
                     (contrast.dwFlags & HCF_HIGHCONTRASTON);
    if (contrast.lpszDefaultScheme)
        LocalFree(contrast.lpszDefaultScheme);
    window = GetSysColor(COLOR_WINDOW);
    m_HighContrastDark = GetRValue(window) * 299 + GetGValue(window) * 587 + GetBValue(window) * 114 < 128000;
    m_Dark = m_DarkPreference >= 0 ? m_DarkPreference != 0 : m_FollowSystem ? m_HighContrastDark : !light;
    BuildPalette();

    if (hwnd)
    {
        SetDpi(GetDpiForWindow(hwnd));
    }
    else
    {
        SetDpi(m_Dpi);
    }
}

BOOL
ThemeShellColors(LNT_SHELL_COLORS *Colors)
{
    typedef HRESULT(WINAPI * PFN_SHELL_COLORS)(PLNT_SHELL_COLORS);
    static PFN_SHELL_COLORS pShellColors;
    static BOOL Loaded;

    if (!Loaded)
    {
        HMODULE Engine = LoadLibraryW(L"lnttheme.dll");

        pShellColors = Engine ? (PFN_SHELL_COLORS)GetProcAddress(Engine, "LntThemeGetShellColors") : NULL;
        Loaded = TRUE;
    }
    return pShellColors && pShellColors(Colors) == S_OK;
}

int
ThemeSidebarInset()
{
    typedef LONG(WINAPI * PFN_SIDEBAR_INSET)(VOID);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_SIDEBAR_INSET pInset = Engine ? (PFN_SIDEBAR_INSET)GetProcAddress(Engine, "LntThemeGetSidebarInset") : NULL;
    int Inset = pInset ? pInset() : 0;

    if (Engine)
        FreeLibrary(Engine);
    return Inset;
}

bool
ThemePanelColors(struct ::_LNT_PANEL_COLORS *Colors)
{
    typedef HRESULT(WINAPI * PFN_PANEL_COLORS)(PLNT_PANEL_COLORS);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_PANEL_COLORS pColors = Engine ? (PFN_PANEL_COLORS)GetProcAddress(Engine, "LntThemeGetPanelColors") : NULL;
    bool Set = pColors && pColors(Colors) == S_OK;

    if (Engine)
        FreeLibrary(Engine);
    return Set;
}

UINT
ThemeGlassTextContrast()
{
    LNT_SHELL_COLORS Colors;

    return ThemeShellColors(&Colors) ? (UINT)Colors.GlassTextContrast : 8;
}

void
Theme::ReadFrameMetrics(const ::_LNT_SHELL_COLORS *Shell)
{
    HTHEME Settings;
    int Value;

    m_SidebarWidth = 248;
    m_CaptionHeight = 48;
    m_PaneRadius = 0;
    m_CaptionGlass = FALSE;
    if (Shell)
    {
        m_SidebarWidth = Shell->SidebarWidth;
        m_CaptionHeight = Shell->CaptionHeight;
        m_PaneRadius = Shell->PaneRadius;
        m_CaptionGlass = Shell->CaptionGlass;
        return;
    }
    if (!IsAppThemed() || !(Settings = OpenThemeData(NULL, L"LiberNTSettings")))
        return;
    if (SUCCEEDED(GetThemeMetric(Settings, NULL, 0, 0, TMT_WIDTH, &Value)) && Value > 0)
        m_SidebarWidth = Value;
    if (SUCCEEDED(GetThemeMetric(Settings, NULL, 0, 0, TMT_HEIGHT, &Value)) && Value > 0)
        m_CaptionHeight = Value;
    if (SUCCEEDED(GetThemeMetric(Settings, NULL, 0, 0, TMT_ROUNDCORNERWIDTH, &Value)) && Value >= 0)
        m_PaneRadius = Value;
    if (SUCCEEDED(GetThemeMetric(Settings, NULL, 0, 0, TMT_COMPOSITED, &Value)))
        m_CaptionGlass = Value != 0;
    CloseThemeData(Settings);
}

void
Theme::BuildPalette()
{
    COLORREF window, white = RGB(255, 255, 255), black = RGB(0, 0, 0);
    LNT_SHELL_COLORS Shell;

    Palette &c = m_Colors;
    m_ThemePalette = FALSE;
    c.InputGlassFillOpacity = c.InputGlassStrokeOpacity = 0;
    ReadFrameMetrics(NULL);
    if (m_HighContrast)
    {
        window = GetSysColor(COLOR_WINDOW);
        c.Window = c.TabStrip = c.TabSelected = c.ToolbarBand = c.Content = window;
        c.Card = c.CardHover = c.ControlFill = c.ControlFillFocus = window;
        c.SubtleHover = c.SubtlePressed = c.Selected = window;
        c.Text = c.TextSecondary = c.TextTertiary = c.Glyph = GetSysColor(COLOR_WINDOWTEXT);
        c.TextDisabled = GetSysColor(COLOR_GRAYTEXT);
        c.CardBorder = c.Divider = c.ControlStroke = c.ControlStrongStroke = GetSysColor(COLOR_WINDOWTEXT);
        c.Accent = c.CloseHover = GetSysColor(COLOR_HIGHLIGHT);
        c.AccentText = c.CloseText = GetSysColor(COLOR_HIGHLIGHTTEXT);
        c.Link = GetSysColor(COLOR_HOTLIGHT);
        return;
    }
    /* FIXME: a material backdrop is not combined with the palette of a theme */
    if (ThemeShellColors(&Shell))
    {
        ReadFrameMetrics(&Shell);
        c.Window = Shell.Window;
        c.Text = Shell.Text;
        c.TextSecondary = Shell.TextSecondary;
        c.TextTertiary = Shell.TextTertiary;
        c.TextDisabled = Shell.TextDisabled;
        c.SubtleHover = Shell.SubtleHover;
        c.SubtlePressed = Shell.SubtlePressed;
        c.Selected = Shell.Selected;
        c.Card = Shell.Card;
        c.CardHover = Shell.CardHover;
        c.CardBorder = Shell.CardBorder;
        c.Divider = Shell.Divider;
        c.ControlFill = Shell.ControlFill;
        c.ControlFillFocus = Shell.ControlFillFocus;
        c.ControlStroke = Shell.ControlStroke;
        c.ControlStrongStroke = Shell.ControlStrongStroke;
        c.Accent = Shell.Accent;
        c.AccentText = Shell.AccentText;
        c.Glyph = Shell.Glyph;
        c.CloseHover = Shell.CloseHover;
        c.CloseText = Shell.CloseText;
        c.TabStrip = Shell.TabStrip;
        c.TabSelected = Shell.TabSelected;
        c.ToolbarBand = Shell.ToolbarBand;
        c.Content = Shell.Content;
        c.Link = Shell.Link;
        c.InputGlassFill = Shell.InputGlassFill;
        c.InputGlassFillOpacity = (BYTE)Shell.InputGlassFillOpacity;
        c.InputGlassStroke = Shell.InputGlassStroke;
        c.InputGlassStrokeOpacity = (BYTE)Shell.InputGlassStrokeOpacity;
        m_ThemeDark = Shell.Dark;
        m_SchemeSelection = Shell.SchemeSelection;
        m_SpecSelection = Shell.SpecSelection;
        m_Flat = ThemeSidebarInset() > 0;
        m_ThemePalette = TRUE;
        return;
    }
    if (m_Dark)
    {
        window = RGB(32, 32, 32);
        c.Window = window;
        c.Text = white;
        c.TextSecondary = Blend(0xC5, white, window);
        c.TextTertiary = Blend(0x8B, white, window);
        c.TextDisabled = Blend(0x5D, white, window);
        c.SubtleHover = Blend(0x0F, white, window);
        c.SubtlePressed = Blend(0x0A, white, window);
        c.Selected = Blend(0x0F, white, window);
        c.Card = Blend(0x0D, white, window);
        c.CardHover = Blend(0x15, white, window);
        c.CardBorder = Blend(0x19, black, window);
        c.Divider = Blend(0x15, white, window);
        c.ControlFill = Blend(0x0F, white, window);
        c.ControlFillFocus = RGB(0x1F, 0x1F, 0x1F);
        c.ControlStroke = Blend(0x12, white, window);
        c.ControlStrongStroke = Blend(0x8B, white, window);
        c.Glyph = white;
        c.TabStrip = RGB(32, 32, 32);
        c.TabSelected = RGB(43, 43, 43);
        c.ToolbarBand = RGB(43, 43, 43);
        c.Content = RGB(25, 25, 25);
    }
    else
    {
        window = RGB(243, 243, 243);
        c.Window = window;
        c.Text = Blend(0xE4, black, window);
        c.TextSecondary = Blend(0x9E, black, window);
        c.TextTertiary = Blend(0x72, black, window);
        c.TextDisabled = Blend(0x5C, black, window);
        c.SubtleHover = Blend(0x09, black, window);
        c.SubtlePressed = Blend(0x06, black, window);
        c.Selected = Blend(0x09, black, window);
        c.Card = Blend(0xB3, white, window);
        c.CardHover = Blend(0x80, RGB(249, 249, 249), window);
        c.CardBorder = Blend(0x0F, black, window);
        c.Divider = Blend(0x14, black, window);
        c.ControlFill = Blend(0xB3, white, window);
        c.ControlFillFocus = white;
        c.ControlStroke = Blend(0x0F, black, window);
        c.ControlStrongStroke = Blend(0x72, black, window);
        c.Glyph = Blend(0xE4, black, window);
        c.TabStrip = RGB(232, 232, 232);
        c.TabSelected = RGB(248, 248, 248);
        c.ToolbarBand = RGB(248, 248, 248);
        c.Content = white;
    }
    c.Accent = AccentFromPalette(IsDark());
    c.AccentText = IsDark() ? black : white;
    c.Link = IsDark() ? AccentShade(0, RGB(179, 212, 246)) : AccentShade(5, RGB(0, 62, 123));
    c.CloseHover = RGB(0xC4, 0x2B, 0x1C);
    c.CloseText = white;

    if (m_Material)
    {
        COLORREF base = m_MaterialKey, ink = m_MaterialDark ? white : black;

        c.Text = m_MaterialDark ? white : Blend(0xE4, black, base);
        c.Glyph = c.Text;
        c.TextSecondary = Blend(m_MaterialDark ? 0xC5 : 0x9E, ink, base);
        c.TextTertiary = Blend(m_MaterialDark ? 0x8B : 0x72, ink, base);
        c.TextDisabled = Blend(0x5D, ink, base);
        c.SubtleHover = Blend(0x14, ink, base);
        c.SubtlePressed = Blend(0x0C, ink, base);
        c.Selected = Blend(0x14, ink, base);
        c.TabSelected = Blend(m_MaterialDark ? 0x14 : 0x80, white, base);
        c.Card = Blend(m_MaterialDark ? 0x0D : 0xB3, white, base);
        c.CardHover = Blend(m_MaterialDark ? 0x15 : 0xD0, white, base);
        c.CardBorder = Blend(0x19, ink, base);
        c.Divider = Blend(0x19, ink, base);
        c.ControlFill = Blend(m_MaterialDark ? 0x14 : 0xB3, white, base);
        c.ControlFillFocus = m_MaterialDark ? Blend(0xB3, RGB(0x1E, 0x1E, 0x1E), base) : white;
        c.ControlStroke = Blend(0x19, ink, base);
        c.ControlStrongStroke = Blend(0x8B, ink, base);
    }
}

void
Theme::SetDpi(UINT dpi)
{
    m_Dpi = dpi ? dpi : 96;
    DestroyFonts();
    CreateFonts();
}

void
Theme::CreateFonts()
{
    static const struct { int Height; int Weight; LPCWSTR Face; } Styles[] =
    {
        { 12, FW_NORMAL, L"Segoe UI Variable Text" },
        { 14, FW_NORMAL, L"Segoe UI Variable Text" },
        { 14, FW_SEMIBOLD, L"Segoe UI Semibold" },
        { 20, FW_SEMIBOLD, L"Segoe UI Semibold" },
        { 28, FW_SEMIBOLD, L"Segoe UI Semibold" },
    };

    for (int i = 0; i < (int)TextStyle::Count; i++)
    {
        m_Fonts[i] = CreateFontW(-Scale(Styles[i].Height), 0, 0, 0, Styles[i].Weight, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, m_FontQuality,
                                 DEFAULT_PITCH | FF_SWISS, Styles[i].Face);
    }
}

void
Theme::DestroyFonts()
{
    for (int i = 0; i < (int)TextStyle::Count; i++)
    {
        if (m_Fonts[i])
            DeleteObject(m_Fonts[i]);
        m_Fonts[i] = NULL;
    }
}

}
