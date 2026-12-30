/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Publishes the renderer of the Direct3D compositor in the registry
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include "compinfo.h"

static LONG SetValues(HKEY Key, PCWSTR Renderer, DWORD FeatureLevel, BOOL Software, LUID AdapterLuid)
{
    DWORD SoftwareValue = Software ? 1 : 0;
    ULONGLONG Luid = ((ULONGLONG)(ULONG)AdapterLuid.HighPart << 32) | AdapterLuid.LowPart;
    LONG Error;

    Error = RegSetValueExW(Key, L"Renderer", 0, REG_SZ, (const BYTE *)Renderer,
                           (DWORD)((wcslen(Renderer) + 1) * sizeof(WCHAR)));
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Key, L"FeatureLevel", 0, REG_DWORD, (const BYTE *)&FeatureLevel, sizeof(FeatureLevel));
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Key, L"Software", 0, REG_DWORD, (const BYTE *)&SoftwareValue, sizeof(SoftwareValue));
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Key, L"AdapterLuid", 0, REG_QWORD, (const BYTE *)&Luid, sizeof(Luid));
    return Error;
}

LONG DwmPublishCompositionInfo(HKEY Root, PCWSTR Renderer, DWORD FeatureLevel, BOOL Software, LUID AdapterLuid)
{
    HKEY Parent, Key;
    LONG Error;

    /* The parent is created on its own: a volatile create would make every missing parent volatile too. */
    Error = RegCreateKeyExW(Root, DWM_COMPOSITION_PARENT_KEY, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_CREATE_SUB_KEY,
                            NULL, &Parent, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegCreateKeyExW(Parent, L"Composition", 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL, &Key, NULL);
    RegCloseKey(Parent);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = SetValues(Key, Renderer, FeatureLevel, Software, AdapterLuid);
    RegCloseKey(Key);
    return Error;
}

LONG DwmRemoveCompositionInfo(HKEY Root)
{
    return RegDeleteKeyW(Root, DWM_COMPOSITION_INFO_KEY);
}

/* Pipelines a frame was the first to draw with, each of which made that frame wait for its code */
LONG DwmPublishLatePipelines(HKEY Root, DWORD Count)
{
    return RegSetKeyValueW(Root, DWM_COMPOSITION_INFO_KEY, L"LatePipelines", REG_DWORD, &Count, sizeof(Count));
}
