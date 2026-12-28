/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Read installed application registrations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <msi.h>
#include <algorithm>
#include <string>

static std::wstring
KeyString(HKEY key, LPCWSTR value)
{
    WCHAR data[2048];
    DWORD size = sizeof(data), type;

    if (RegQueryValueExW(key, value, NULL, &type, (BYTE *)data, &size) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ))
        return std::wstring();
    data[std::min<size_t>(size / sizeof(WCHAR), _countof(data) - 1)] = UNICODE_NULL;
    return data;
}

static DWORD
KeyDword(HKEY key, LPCWSTR value, DWORD fallback)
{
    DWORD data, size = sizeof(data), type;

    if (RegQueryValueExW(key, value, NULL, &type, (BYTE *)&data, &size) != ERROR_SUCCESS || type != REG_DWORD)
        return fallback;
    return data;
}

static std::wstring
InstalledAppIcon(HKEY key, LPCWSTR product)
{
    std::wstring icon = KeyString(key, L"DisplayIcon");
    if (icon.empty() && KeyDword(key, L"WindowsInstaller", 0))
    {
        WCHAR path[MAX_PATH * 2];
        DWORD length = _countof(path);

        if (MsiGetProductInfoW(product, INSTALLPROPERTY_PRODUCTICONW, path, &length) == ERROR_SUCCESS)
            icon.assign(path, length);
    }
    return icon;
}
