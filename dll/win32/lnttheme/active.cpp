/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The KDE colour scheme and Plasma style the user selected
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <algorithm>
#include <cmath>

#include <winreg.h>

using namespace LntTheme;

bool
LntTheme::ReadSelection(PCWSTR Value, std::wstring &Name)
{
    WCHAR Buffer[MAX_PATH];
    DWORD Size = sizeof(Buffer), Type = 0;

    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, Value, RRF_RT_REG_SZ, &Type, Buffer, &Size) != ERROR_SUCCESS)
        return false;
    Name = Buffer;
    return !Name.empty() && Name.find_first_of(L"\\/:") == std::wstring::npos && Name != L"." && Name != L"..";
}

std::vector<std::wstring>
LntTheme::ThemeRoots(VOID)
{
    static const PCWSTR Templates[] = { L"%LOCALAPPDATA%\\KDE", L"%SystemRoot%\\Resources\\Themes\\KDE" };
    std::vector<std::wstring> Roots;

    for (auto Template : Templates)
    {
        WCHAR Path[MAX_PATH];
        DWORD Length = ExpandEnvironmentStringsW(Template, Path, ARRAYSIZE(Path));

        if (Length && Length <= ARRAYSIZE(Path) && !wcschr(Path, L'%'))
            Roots.push_back(Path);
    }
    return Roots;
}

bool
LntTheme::FindDirectory(const std::wstring &Relative, std::wstring &Path)
{
    for (const auto &Root : LntTheme::ThemeRoots())
    {
        DWORD Attributes;

        Path = Root + L"\\" + Relative;
        Attributes = GetFileAttributesW(Path.c_str());
        if (Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY))
            return true;
    }
    return false;
}

static bool
FindFile(const std::wstring &Relative, std::wstring &Path)
{
    for (const auto &Root : LntTheme::ThemeRoots())
    {
        Path = Root + L"\\" + Relative;
        if (FileExists(Path))
            return true;
    }
    return false;
}

extern "C" HRESULT WINAPI
LntThemeLoadActiveColorScheme(HLNTCOLORS *Colors)
{
    std::wstring Name, Path;

    if (!Colors)
        return E_INVALIDARG;
    *Colors = NULL;
    try
    {
        if (!ReadSelection(LNT_THEME_VALUE_COLORS, Name))
            return S_FALSE;
        if (!FindFile(L"color-schemes\\" + Name + L".colors", Path))
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    return LntThemeLoadColorScheme(Path.c_str(), Colors);
}

static COLORREF
MixColor(COLORREF Top, COLORREF Bottom, double Amount)
{
    return RGB((int)std::lround(GetRValue(Top) * Amount + GetRValue(Bottom) * (1 - Amount)),
               (int)std::lround(GetGValue(Top) * Amount + GetGValue(Bottom) * (1 - Amount)),
               (int)std::lround(GetBValue(Top) * Amount + GetBValue(Bottom) * (1 - Amount)));
}

extern "C" HRESULT WINAPI
LntThemeGetShellColors(PLNT_SHELL_COLORS Colors)
{
    static const struct
    {
        const char *Name;
        COLORREF LNT_SHELL_COLORS::*Field;
    } Fields[] = {
        { "Window", &LNT_SHELL_COLORS::Window }, { "Text", &LNT_SHELL_COLORS::Text },
        { "TextSecondary", &LNT_SHELL_COLORS::TextSecondary }, { "TextTertiary", &LNT_SHELL_COLORS::TextTertiary },
        { "TextDisabled", &LNT_SHELL_COLORS::TextDisabled }, { "SubtleHover", &LNT_SHELL_COLORS::SubtleHover },
        { "SubtlePressed", &LNT_SHELL_COLORS::SubtlePressed }, { "Selected", &LNT_SHELL_COLORS::Selected },
        { "Card", &LNT_SHELL_COLORS::Card }, { "CardHover", &LNT_SHELL_COLORS::CardHover },
        { "CardBorder", &LNT_SHELL_COLORS::CardBorder }, { "Divider", &LNT_SHELL_COLORS::Divider },
        { "ControlFill", &LNT_SHELL_COLORS::ControlFill }, { "ControlFillFocus", &LNT_SHELL_COLORS::ControlFillFocus },
        { "ControlStroke", &LNT_SHELL_COLORS::ControlStroke },
        { "ControlStrongStroke", &LNT_SHELL_COLORS::ControlStrongStroke }, { "Accent", &LNT_SHELL_COLORS::Accent },
        { "AccentText", &LNT_SHELL_COLORS::AccentText }, { "Glyph", &LNT_SHELL_COLORS::Glyph },
        { "CloseHover", &LNT_SHELL_COLORS::CloseHover }, { "CloseText", &LNT_SHELL_COLORS::CloseText },
        { "TabStrip", &LNT_SHELL_COLORS::TabStrip }, { "TabSelected", &LNT_SHELL_COLORS::TabSelected },
        { "ToolbarBand", &LNT_SHELL_COLORS::ToolbarBand }, { "Content", &LNT_SHELL_COLORS::Content },
        { "Link", &LNT_SHELL_COLORS::Link },
    };
    std::wstring Name, Path;
    HLNTCOLORS Scheme = NULL;
    COLORREF Window, Text, View, Button;
    Config Source;
    Color Value;
    HRESULT Result;

    if (!Colors)
        return E_INVALIDARG;
    try
    {
        if (!ReadSelection(LNT_THEME_VALUE_COLORS, Name) || Name.empty())
            return S_FALSE;
        if (!FindFile(L"color-schemes\\" + Name + L".colors", Path))
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        if ((Result = LntThemeLoadColorScheme(Path.c_str(), &Scheme)) != S_OK)
            return FAILED(Result) ? Result : E_FAIL;
        LntThemeGetSchemeColor(Scheme, LntColorSetWindow, LntColorStateActive, LntBackgroundNormal, &Window);
        LntThemeGetSchemeColor(Scheme, LntColorSetWindow, LntColorStateActive, LntForegroundNormal, &Text);
        LntThemeGetSchemeColor(Scheme, LntColorSetView, LntColorStateActive, LntBackgroundNormal, &View);
        LntThemeGetSchemeColor(Scheme, LntColorSetButton, LntColorStateActive, LntBackgroundNormal, &Button);
        Colors->Window = Colors->TabStrip = Window;
        Colors->Text = Colors->Glyph = Text;
        LntThemeGetSchemeColor(Scheme, LntColorSetWindow, LntColorStateActive, LntForegroundInactive,
                               &Colors->TextSecondary);
        Colors->TextTertiary = MixColor(Text, Window, 0.5);
        Colors->TextDisabled = MixColor(Text, Window, 0.4);
        Colors->SubtleHover = Colors->Selected = MixColor(Text, Window, 0.04);
        Colors->SubtlePressed = MixColor(Text, Window, 0.025);
        Colors->Card = Colors->ControlFillFocus = Colors->TabSelected = Colors->ToolbarBand = Colors->Content = View;
        Colors->CardHover = MixColor(Text, View, 0.03);
        Colors->CardBorder = MixColor(Text, Window, 0.06);
        Colors->Divider = MixColor(Text, Window, 0.08);
        Colors->ControlFill = Button;
        Colors->ControlStroke = MixColor(Text, Button, 0.08);
        Colors->ControlStrongStroke = Colors->TextSecondary;
        LntThemeGetSchemeColor(Scheme, LntColorSetSelection, LntColorStateActive, LntBackgroundNormal, &Colors->Accent);
        LntThemeGetSchemeColor(Scheme, LntColorSetSelection, LntColorStateActive, LntForegroundNormal,
                               &Colors->AccentText);
        LntThemeGetSchemeColor(Scheme, LntColorSetView, LntColorStateActive, LntForegroundLink, &Colors->Link);
        Colors->CloseHover = RGB(0xC4, 0x2B, 0x1C);
        Colors->CloseText = RGB(255, 255, 255);
        LntThemeCloseColorScheme(Scheme);
        if (Source.LoadFile(Path))
        {
            AccentShift Shift;

            if (LoadAccentShift(Source, Shift))
                ShiftConfigColors(Shift, Source);
            for (const auto &Entry : Fields)
            {
                if (Source.ColorValue("LiberNT:Shell", Entry.Name, Value))
                    Colors->*Entry.Field = ToColorRef(Value);
            }
        }
        Colors->Dark = GetRValue(Colors->Window) * 299 + GetGValue(Colors->Window) * 587 +
                       GetBValue(Colors->Window) * 114 < 128000;
        Colors->SpecSelection = Source.Boolean("LiberNT:Shell", "SpecSelection", false);
        Colors->SidebarWidth = (LONG)std::lround(Source.Number("LiberNT:Shell", "SidebarWidth", 248));
        Colors->CaptionHeight = (LONG)std::lround(Source.Number("LiberNT:Shell", "CaptionHeight", 48));
        Colors->PaneRadius = (LONG)std::lround(Source.Number("LiberNT:Shell", "PaneRadius", 8));
        Colors->CaptionGlass = Source.Boolean("LiberNT:Shell", "CaptionGlass", true);
        Colors->GlassTextContrast = (LONG)std::lround(Source.Number("LiberNT:Shell", "GlassTextContrast", 8));
        Colors->GlassTextContrast = Colors->GlassTextContrast < 0 ? 0 : (std::min)(Colors->GlassTextContrast, 32L);
        Colors->InputGlassFillOpacity = Colors->InputGlassStrokeOpacity = 0;
        if (Source.ColorValue("LiberNT:Shell", "InputGlassFill", Value))
        {
            Colors->InputGlassFill = ToColorRef(Value);
            Colors->InputGlassFillOpacity = (LONG)std::lround(Value.A * 255.0);
        }
        if (Source.ColorValue("LiberNT:Shell", "InputGlassStroke", Value))
        {
            Colors->InputGlassStroke = ToColorRef(Value);
            Colors->InputGlassStrokeOpacity = (LONG)std::lround(Value.A * 255.0);
        }
        Colors->SchemeSelection = !Source.HasGroup("LiberNT:Shell") && !Source.HasGroup("LiberNT:Accent");
        Colors->AccentFromSystem = Source.Boolean("LiberNT:Shell", "AccentFromSystem", false) ||
                                   Source.Boolean("LiberNT:Accent", "Follow", false);
        if (Source.Boolean("LiberNT:Shell", "AccentFromSystem", false))
        {
            BYTE Palette[32];
            DWORD Size = sizeof(Palette);
            const UINT AccentIndex = Colors->Dark ? 1 : 4, LinkIndex = Colors->Dark ? 0 : 5;

            if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                             L"AccentPalette", RRF_RT_REG_BINARY, NULL, Palette, &Size) == ERROR_SUCCESS &&
                Size == sizeof(Palette))
            {
                Colors->Accent = RGB(Palette[AccentIndex * 4], Palette[AccentIndex * 4 + 1], Palette[AccentIndex * 4 + 2]);
                Colors->Link = RGB(Palette[LinkIndex * 4], Palette[LinkIndex * 4 + 1], Palette[LinkIndex * 4 + 2]);
            }
            else
            {
                static const BYTE Default[32] = LNT_DEFAULT_ACCENT_PALETTE;

                Colors->Accent = RGB(Default[AccentIndex * 4], Default[AccentIndex * 4 + 1], Default[AccentIndex * 4 + 2]);
                Colors->Link = RGB(Default[LinkIndex * 4], Default[LinkIndex * 4 + 1], Default[LinkIndex * 4 + 2]);
            }
        }
        return S_OK;
    }
    catch (...)
    {
        if (Scheme)
            LntThemeCloseColorScheme(Scheme);
        return E_OUTOFMEMORY;
    }
}

extern "C" HRESULT WINAPI
LntThemeOpenActiveStyle(DWORD Flags, HLNTSTYLE *Style)
{
    std::wstring Name, Path;
    HLNTCOLORS Colors = NULL;
    HRESULT Result;

    if (!Style)
        return E_INVALIDARG;
    *Style = NULL;
    try
    {
        if (!ReadSelection(LNT_THEME_VALUE_STYLE, Name))
            return S_FALSE;
        if (!FindDirectory(L"plasma\\desktoptheme\\" + Name, Path))
            return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    if (FAILED(LntThemeLoadActiveColorScheme(&Colors)))
        Colors = NULL;
    Result = LntThemeOpenStyle(Path.c_str(), Colors, Flags, Style);
    if (SUCCEEDED(Result) && Colors && !(*Style)->OwnColors)
    {
        (*Style)->OwnColors = Colors;
        Colors = NULL;
    }
    LntThemeCloseColorScheme(Colors);
    return Result;
}

extern "C" HRESULT WINAPI
LntThemeGetActiveStyleColor(LNT_COLOR_SET Set, LNT_COLOR_ROLE Role, COLORREF *Color)
{
    HLNTSTYLE Style = NULL;
    HRESULT Result;

    if (!Color || (UINT)Set >= LntColorSetCount || (UINT)Role >= LntColorRoleCount)
        return E_INVALIDARG;
    Result = LntThemeOpenActiveStyle(0, &Style);
    if (Result != S_OK)
        return Result;
    Result = LntThemeGetSchemeColor(Style->Colors, Set, LntColorStateActive, Role, Color);
    LntThemeCloseStyle(Style);
    return Result;
}

extern "C" HRESULT WINAPI
LntThemeOpenActiveWidgets(HLNTWIDGETS *Widgets)
{
    std::wstring Name, Path;

    if (!Widgets)
        return E_INVALIDARG;
    *Widgets = NULL;
    try
    {
        if (!ReadSelection(LNT_THEME_VALUE_WIDGETS, Name))
            return S_FALSE;
        if (!FindDirectory(L"Kvantum\\" + Name, Path))
            return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    return LntThemeOpenWidgets(Path.c_str(), Widgets);
}
