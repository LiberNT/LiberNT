/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The user's own settings on top of each theme
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include "lntthemep.h"
#include <libernt/dwmframe.h>
#include <map>

#include <winreg.h>

#include <algorithm>

using namespace LntTheme;

static const struct
{
    PCWSTR Name;
    ULONG Minimum;
    ULONG Maximum;
} Options[] = {
    { L"PanelAlignment", LntPanelAlignLeft, LntPanelAlignRight },
    { L"PanelLength", LntPanelLengthFill, LntPanelLengthFit },
    { L"PanelHeight", LNT_PANEL_HEIGHT_MIN, LNT_PANEL_HEIGHT_MAX },
    { L"TrayPlacement", LntTrayJoined, LntTrayLeftCorner },
    { L"SurfaceTint", LntSurfaceTintOff, LntSurfaceTintStrong },
    { L"BlurStrength", 0, LNT_BLUR_STRENGTH_MAX },
    { L"StartColumns", LNT_START_COLUMNS_MIN, LNT_START_COLUMNS_MAX },
    { L"StartRows", LNT_START_ROWS_MIN, LNT_START_ROWS_MAX },
    { L"AnimationDuration", DWM_ANIMATION_SCALE_MIN, DWM_ANIMATION_SCALE_MAX },
};

static_assert(ARRAYSIZE(Options) == LntOptionCount, "Every option needs a name and a range");

static bool
ThemeModes(const std::wstring &Id, std::wstring (&Modes)[2])
{
    static SRWLOCK Lock = SRWLOCK_INIT;
    static std::map<std::wstring, std::pair<std::wstring, std::wstring>> Known;
    std::pair<std::wstring, std::wstring> Pair;

    AcquireSRWLockExclusive(&Lock);
    try
    {
        auto Found = Known.find(Id);

        if (Found == Known.end())
        {
            if (ReadThemeModes(Id, Modes))
                Pair = { Modes[0], Modes[1] };
            Found = Known.emplace(Id, Pair).first;
        }
        Pair = Found->second;
    }
    catch (...)
    {
        ReleaseSRWLockExclusive(&Lock);
        throw;
    }
    ReleaseSRWLockExclusive(&Lock);
    Modes[0] = Pair.first;
    Modes[1] = Pair.second;
    return !Modes[0].empty();
}

extern "C" HRESULT WINAPI
LntThemeGetModeTheme(BOOL Dark, PWSTR Id, UINT Length)
{
    if (!Id || !Length)
        return E_INVALIDARG;
    try
    {
        std::wstring Theme, Modes[2];

        if (!ReadSelection(LNT_THEME_VALUE_GLOBAL, Theme) || !ThemeModes(Theme, Modes))
            return S_FALSE;
        if (Modes[!!Dark].size() >= Length)
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        lstrcpynW(Id, Modes[!!Dark].c_str(), Length);
        return S_OK;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
}

static std::wstring
OptionsKey(VOID)
{
    std::wstring Theme, Modes[2];

    if (!ReadSelection(LNT_THEME_VALUE_GLOBAL, Theme))
        Theme = LNT_THEME_OPTIONS_NONE;
    else if (ThemeModes(Theme, Modes))
        Theme = Modes[0];
    return std::wstring(LNT_THEME_OPTIONS_KEY L"\\") + Theme;
}

bool
LntTheme::ReadOption(LNT_THEME_OPTION Option, ULONG &Value)
{
    DWORD Data, Size = sizeof(Data);

    if ((UINT)Option >= LntOptionCount ||
        RegGetValueW(HKEY_CURRENT_USER, OptionsKey().c_str(), Options[Option].Name, RRF_RT_REG_DWORD, NULL, &Data,
                     &Size) != ERROR_SUCCESS ||
        Data < Options[Option].Minimum || Data > Options[Option].Maximum)
        return false;
    Value = Data;
    return true;
}

extern "C" HRESULT WINAPI
LntThemeGetOption(LNT_THEME_OPTION Option, PULONG Value)
{
    if ((UINT)Option >= LntOptionCount || !Value)
        return E_INVALIDARG;
    try
    {
        return ReadOption(Option, *Value) ? S_OK : S_FALSE;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
}

extern "C" HRESULT WINAPI
LntThemeSetOption(LNT_THEME_OPTION Option, ULONG Value)
{
    ULONG Current;
    LSTATUS Status;

    if ((UINT)Option >= LntOptionCount || Value < Options[Option].Minimum || Value > Options[Option].Maximum)
        return E_INVALIDARG;
    try
    {
        if (ReadOption(Option, Current) && Current == Value)
            return S_OK;
        Status = RegSetKeyValueW(HKEY_CURRENT_USER, OptionsKey().c_str(), Options[Option].Name, REG_DWORD, &Value,
                                 sizeof(Value));
        if (Status != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Status);
        NotifyThemeChange();
        return S_OK;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
}

extern "C" HRESULT WINAPI
LntThemeClearOption(LNT_THEME_OPTION Option)
{
    LSTATUS Status;

    if ((UINT)Option >= LntOptionCount)
        return E_INVALIDARG;
    try
    {
        Status = RegDeleteKeyValueW(HKEY_CURRENT_USER, OptionsKey().c_str(), Options[Option].Name);
        if (Status == ERROR_FILE_NOT_FOUND)
            return S_FALSE;
        if (Status != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Status);
        NotifyThemeChange();
        return S_OK;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
}

extern "C" HRESULT WINAPI
LntThemeResetOptions(VOID)
{
    LSTATUS Status;

    try
    {
        Status = RegDeleteTreeW(HKEY_CURRENT_USER, OptionsKey().c_str());
        if (Status == ERROR_FILE_NOT_FOUND)
            return S_FALSE;
        if (Status != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Status);
        NotifyThemeChange();
        return S_OK;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
}

static void
SurfaceAccent(bool Dark, double Lch[3])
{
    static const BYTE Default[32] = LNT_DEFAULT_ACCENT_PALETTE;
    BYTE Palette[32];
    DWORD Size = sizeof(Palette);
    const UINT Index = Dark ? 4 : 12;

    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                     L"AccentPalette", RRF_RT_REG_BINARY, NULL, Palette, &Size) != ERROR_SUCCESS ||
        Size != sizeof(Palette))
        memcpy(Palette, Default, sizeof(Palette));
    RgbToOklch(Palette[Index], Palette[Index + 1], Palette[Index + 2], Lch);
}

bool
LntTheme::TintSurface(int &R, int &G, int &B)
{
    static const double Base[2] = { 0.004, 0.006 }, Step[2] = { 0.008, 0.011 }, Strength[] = { 0.0, 1.0, 2.5 };
    const double ChromaReference = 0.08;
    double Surface[3], Accent[3];
    ULONG Level;
    int Rgb[3];
    bool Dark;

    if (!ReadOption(LntOptionSurfaceTint, Level))
        return false;
    RgbToOklch(R, G, B, Surface);
    Dark = Surface[0] < 0.5;
    SurfaceAccent(Dark, Accent);
    Surface[1] = Level == LntSurfaceTintOff ? 0.0
                                            : (Base[Dark] + Step[Dark] * Strength[Level]) *
                                                  (std::min)(1.0, Accent[1] / ChromaReference);
    Surface[2] = Accent[2];
    OklchToRgb(Surface, Rgb);
    R = Rgb[0];
    G = Rgb[1];
    B = Rgb[2];
    return true;
}

void
LntTheme::TintScheme(HLNTCOLORS Colors)
{
    static const LNT_COLOR_ROLE Roles[] = { LntBackgroundNormal, LntBackgroundAlternate };

    for (auto &State : Colors->Sets)
    {
        for (UINT Set = 0; Set < LntColorSetCount; Set++)
        {
            if (Set == LntColorSetSelection)
                continue;
            for (auto Role : Roles)
            {
                Color &Value = State[Set].Roles[Role];
                int R = To8Bit(Value.R), G = To8Bit(Value.G), B = To8Bit(Value.B);
                double Alpha = Value.A;

                if (!TintSurface(R, G, B))
                    return;
                Value = MakeColor(R, G, B);
                Value.A = Alpha;
            }
        }
    }
}
