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
    HRESULT Result;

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
    Result = LntThemeLoadColorScheme(Path.c_str(), Colors);
    if (Result == S_OK)
        TintScheme(*Colors);
    return Result;
}

static COLORREF
MixColor(COLORREF Top, COLORREF Bottom, double Amount)
{
    return RGB((int)std::lround(GetRValue(Top) * Amount + GetRValue(Bottom) * (1 - Amount)),
               (int)std::lround(GetGValue(Top) * Amount + GetGValue(Bottom) * (1 - Amount)),
               (int)std::lround(GetBValue(Top) * Amount + GetBValue(Bottom) * (1 - Amount)));
}

struct ShellColorSource
{
    std::wstring Path;
    WIN32_FILE_ATTRIBUTE_DATA File;
    BYTE Palette[32];
    DWORD PaletteSize;
    bool Tinted;
    ULONG Tint;

    bool Read(const std::wstring &Scheme)
    {
        Path = Scheme;
        PaletteSize = sizeof(Palette);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                         L"AccentPalette", RRF_RT_REG_BINARY, NULL, Palette, &PaletteSize) != ERROR_SUCCESS)
            PaletteSize = 0;
        Tint = 0;
        Tinted = ReadOption(LntOptionSurfaceTint, Tint);
        return GetFileAttributesExW(Path.c_str(), GetFileExInfoStandard, &File) != FALSE;
    }

    bool Same(const ShellColorSource &Other) const
    {
        return Path == Other.Path && !CompareFileTime(&File.ftLastWriteTime, &Other.File.ftLastWriteTime) &&
               File.nFileSizeLow == Other.File.nFileSizeLow && File.nFileSizeHigh == Other.File.nFileSizeHigh &&
               PaletteSize == Other.PaletteSize && !memcmp(Palette, Other.Palette, PaletteSize) &&
               Tinted == Other.Tinted && Tint == Other.Tint;
    }
};

static SRWLOCK ShellColorLock = SRWLOCK_INIT;
static ShellColorSource KnownSource;
static LNT_SHELL_COLORS KnownColors;

static bool
KnownShellColors(const ShellColorSource &Source, PLNT_SHELL_COLORS Colors)
{
    bool Known;

    AcquireSRWLockShared(&ShellColorLock);
    Known = Source.Same(KnownSource);
    if (Known)
        *Colors = KnownColors;
    ReleaseSRWLockShared(&ShellColorLock);
    return Known;
}

static void
RememberShellColors(ShellColorSource &Source, const LNT_SHELL_COLORS *Colors)
{
    AcquireSRWLockExclusive(&ShellColorLock);
    std::swap(KnownSource, Source);
    KnownColors = *Colors;
    ReleaseSRWLockExclusive(&ShellColorLock);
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
    static COLORREF LNT_SHELL_COLORS::*const Surfaces[] = {
        &LNT_SHELL_COLORS::Window, &LNT_SHELL_COLORS::Card, &LNT_SHELL_COLORS::CardHover,
        &LNT_SHELL_COLORS::ControlFill, &LNT_SHELL_COLORS::ControlFillFocus, &LNT_SHELL_COLORS::TabStrip,
        &LNT_SHELL_COLORS::TabSelected, &LNT_SHELL_COLORS::ToolbarBand, &LNT_SHELL_COLORS::Content,
    };
    std::wstring Name, Path;
    HLNTCOLORS Scheme = NULL;
    COLORREF Window, Text, View, Button;
    ShellColorSource Inputs;
    Config Source;
    Color Value;
    HRESULT Result;
    bool HasInputs;

    if (!Colors)
        return E_INVALIDARG;
    try
    {
        if (!ReadSelection(LNT_THEME_VALUE_COLORS, Name) || Name.empty())
            return S_FALSE;
        if (!FindFile(L"color-schemes\\" + Name + L".colors", Path))
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        HasInputs = Inputs.Read(Path);
        if (HasInputs && KnownShellColors(Inputs, Colors))
            return S_OK;
        if ((Result = LntThemeLoadColorScheme(Path.c_str(), &Scheme)) != S_OK)
            return FAILED(Result) ? Result : E_FAIL;
        TintScheme(Scheme);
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
        Scheme = NULL;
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
            for (auto Surface : Surfaces)
            {
                int R = GetRValue(Colors->*Surface), G = GetGValue(Colors->*Surface), B = GetBValue(Colors->*Surface);

                if (TintSurface(R, G, B))
                    Colors->*Surface = RGB(R, G, B);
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
        if (HasInputs)
            RememberShellColors(Inputs, Colors);
        return S_OK;
    }
    catch (...)
    {
        if (Scheme)
            LntThemeCloseColorScheme(Scheme);
        return E_OUTOFMEMORY;
    }
}

extern "C" HICON WINAPI
LntThemeLoadIcon(PCWSTR Name, INT Size)
{
    std::wstring Style, Path;
    std::string Data;
    SvgImage Image;
    Pixels Result = {};
    ICONINFO Info = { TRUE };
    HICON Icon = NULL;

    if (!Name || !Name[0] || wcspbrk(Name, L"\\/:.") || Size < 1 || Size > 1024)
        return NULL;
    try
    {
        if (!ReadSelection(LNT_THEME_VALUE_STYLE, Style))
            return NULL;
        Style = L"plasma\\desktoptheme\\" + Style + L"\\icons\\";
        /* A style can draw its large icons with finer lines */
        if ((Size < 28 || !FindFile(Style + L"large\\" + Name + L".svg", Path)) &&
            !FindFile(Style + Name + L".svg", Path))
            return NULL;
        if (!ReadWholeFile(Path, Data) || !Image.Load(Data, std::string()))
            return NULL;
        Result.Resize(Size, Size);
        if (!Image.RenderDocument(Result))
            return NULL;
        /* Icons keep the colour apart from the alpha */
        for (UINT32 &Pixel : Result.Data)
        {
            UINT32 Alpha = Pixel >> 24, Straight = Alpha << 24;

            for (UINT Shift = 0; Alpha && Shift < 24; Shift += 8)
                Straight |= (std::min)(255u, (((Pixel >> Shift) & 0xFF) * 255 + Alpha / 2) / Alpha) << Shift;
            Pixel = Straight;
        }
        std::vector<BYTE> Mask((size_t)Size * ((Size + 15) / 16) * 2);

        Info.hbmColor = CreatePremultipliedBitmap(Result);
        Info.hbmMask = CreateBitmap(Size, Size, 1, 1, Mask.data());
        if (Info.hbmColor && Info.hbmMask)
            Icon = CreateIconIndirect(&Info);
    }
    catch (...)
    {
    }
    if (Info.hbmColor)
        DeleteObject(Info.hbmColor);
    if (Info.hbmMask)
        DeleteObject(Info.hbmMask);
    return Icon;
}

extern "C" HRESULT WINAPI
LntThemeGetPanelColors(PLNT_PANEL_COLORS Colors)
{
    std::wstring Name, Path;
    Color Back, Tile, Line, Hover;
    Config Source;

    if (!Colors)
        return E_INVALIDARG;
    try
    {
        AccentShift Shift;

        if (!ReadSelection(LNT_THEME_VALUE_COLORS, Name) || Name.empty() ||
            !FindFile(L"color-schemes\\" + Name + L".colors", Path) || !Source.LoadFile(Path))
            return S_FALSE;
        if (LoadAccentShift(Source, Shift))
            ShiftConfigColors(Shift, Source);
        if (!Source.ColorValue("LiberNT:Shell", "PanelBackground", Back) ||
            !Source.ColorValue("LiberNT:Shell", "PanelTile", Tile) || !Source.ColorValue("LiberNT:Shell", "PanelLine", Line) ||
            !Source.ColorValue("LiberNT:Shell", "PanelHover", Hover))
            return S_FALSE;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    Colors->Back = ToColorRef(Back);
    Colors->Tile = ToColorRef(Tile);
    Colors->Line = ToColorRef(Line);
    Colors->Hover = ToColorRef(Hover);
    return S_OK;
}

extern "C" LONG WINAPI
LntThemeGetSidebarInset(VOID)
{
    std::wstring Name, Path;
    Config Source;

    try
    {
        if (!ReadSelection(LNT_THEME_VALUE_COLORS, Name) || Name.empty() ||
            !FindFile(L"color-schemes\\" + Name + L".colors", Path) || !Source.LoadFile(Path))
            return 0;
        return (LONG)std::lround((std::max)(0.0, (std::min)(64.0, (double)Source.Number("LiberNT:Shell", "SidebarInset", 0))));
    }
    catch (...)
    {
        return 0;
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

struct StyleColorSource
{
    ShellColorSource Scheme, Style;

    bool Read()
    {
        std::wstring Name, Path;

        if (!ReadSelection(LNT_THEME_VALUE_STYLE, Name) || !FindDirectory(L"plasma\\desktoptheme\\" + Name, Path))
            return false;
        ReadFileState(Style, Path + L"\\colors");
        if (ReadSelection(LNT_THEME_VALUE_COLORS, Name) && FindFile(L"color-schemes\\" + Name + L".colors", Path))
            ReadFileState(Scheme, Path);
        else
            ReadFileState(Scheme, std::wstring());
        return true;
    }

    bool Same(const StyleColorSource &Other) const
    {
        return Style.Same(Other.Style) && Scheme.Same(Other.Scheme);
    }

private:
    static void ReadFileState(ShellColorSource &Source, const std::wstring &Path)
    {
        if (!Source.Read(Path))
            ZeroMemory(&Source.File, sizeof(Source.File));
    }
};

typedef COLORREF StyleColorTable[LntColorSetCount][LntColorRoleCount];

static SRWLOCK StyleColorLock = SRWLOCK_INIT;
static StyleColorSource KnownStyle;
static StyleColorTable KnownStyleColors;

static HRESULT
ActiveStyleColor(LNT_COLOR_SET Set, LNT_COLOR_ROLE Role, COLORREF *Color)
{
    StyleColorTable Table;
    HLNTSTYLE Style = NULL;
    StyleColorSource Inputs;
    HRESULT Result;
    bool HasInputs, Known = false;

    HasInputs = Inputs.Read();
    if (HasInputs)
    {
        AcquireSRWLockShared(&StyleColorLock);
        Known = Inputs.Same(KnownStyle);
        if (Known)
            *Color = KnownStyleColors[Set][Role];
        ReleaseSRWLockShared(&StyleColorLock);
    }
    if (Known)
        return S_OK;
    Result = LntThemeOpenActiveStyle(0, &Style);
    if (Result != S_OK)
        return Result;
    for (UINT i = 0; i < LntColorSetCount && Result == S_OK; i++)
    {
        for (UINT j = 0; j < LntColorRoleCount && Result == S_OK; j++)
            Result = LntThemeGetSchemeColor(Style->Colors, (LNT_COLOR_SET)i, LntColorStateActive, (LNT_COLOR_ROLE)j,
                                            &Table[i][j]);
    }
    LntThemeCloseStyle(Style);
    if (Result != S_OK)
        return Result;
    *Color = Table[Set][Role];
    if (HasInputs)
    {
        AcquireSRWLockExclusive(&StyleColorLock);
        std::swap(KnownStyle, Inputs);
        CopyMemory(KnownStyleColors, Table, sizeof(Table));
        ReleaseSRWLockExclusive(&StyleColorLock);
    }
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeGetActiveStyleColor(LNT_COLOR_SET Set, LNT_COLOR_ROLE Role, COLORREF *Color)
{
    if (!Color || (UINT)Set >= LntColorSetCount || (UINT)Role >= LntColorRoleCount)
        return E_INVALIDARG;
    try
    {
        return ActiveStyleColor(Set, Role, Color);
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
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
