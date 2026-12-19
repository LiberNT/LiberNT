/*
 * PROJECT:     LiberNT header
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shared format the current user chose for an audio endpoint
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <mmdeviceapi.h>
#include <mmreg.h>
#include <winreg.h>
#include <string.h>

/* A REG_BINARY WAVEFORMATEXTENSIBLE named after the GUID of the endpoint */
#define MMDEV_FORMATS_KEY L"Software\\Wine\\Drivers\\wdmaud.drv\\Formats"

/* The value name of an endpoint's per-user format: the GUID part of its ID */
static __inline BOOL
MMDevFormatValueName(LPCWSTR EndpointId, LPWSTR Name, SIZE_T Chars)
{
    LPCWSTR Guid = wcsrchr(EndpointId, L'{');
    SIZE_T Length;

    if (!Guid)
        return FALSE;
    Length = wcslen(Guid);
    if (Length + 1 > Chars)
        return FALSE;
    CopyMemory(Name, Guid, (Length + 1) * sizeof(WCHAR));
    return TRUE;
}

/* The format the user chose for the endpoint (a WAVEFORMATEXTENSIBLE), or ERROR_FILE_NOT_FOUND */
static __inline LONG
MMDevGetDeviceFormat(LPCWSTR EndpointId, WAVEFORMATEXTENSIBLE *Format)
{
    WCHAR Name[40];
    DWORD Size = sizeof(*Format);

    if (!MMDevFormatValueName(EndpointId, Name, _countof(Name)))
        return ERROR_INVALID_PARAMETER;
    if (RegGetValueW(HKEY_CURRENT_USER, MMDEV_FORMATS_KEY, Name, RRF_RT_REG_BINARY | RRF_SUBKEY_WOW6464KEY, NULL,
                     Format, &Size) != ERROR_SUCCESS)
        return ERROR_FILE_NOT_FOUND;
    return Size == sizeof(*Format) ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

/* Stores the user's format for the endpoint; Format NULL returns to the default of the driver */
static __inline LONG
MMDevSetDeviceFormat(LPCWSTR EndpointId, const WAVEFORMATEXTENSIBLE *Format)
{
    WCHAR Name[40];
    HKEY Key;
    LONG Error;

    if (!MMDevFormatValueName(EndpointId, Name, _countof(Name)))
        return ERROR_INVALID_PARAMETER;
    if (!Format)
    {
        Error = RegOpenKeyExW(HKEY_CURRENT_USER, MMDEV_FORMATS_KEY, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &Key);
        if (Error != ERROR_SUCCESS)
            return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
        Error = RegDeleteValueW(Key, Name);
        RegCloseKey(Key);
        return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
    }
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, MMDEV_FORMATS_KEY, 0, NULL, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, NULL,
                            &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, Name, 0, REG_BINARY, (const BYTE *)Format, sizeof(*Format));
    RegCloseKey(Key);
    return Error;
}
