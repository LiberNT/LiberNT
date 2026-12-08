/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The KDE colour scheme and Plasma style the user selected
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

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

static bool
FindDirectory(const std::wstring &Relative, std::wstring &Path)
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
