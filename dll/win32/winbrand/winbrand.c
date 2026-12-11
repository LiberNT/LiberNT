/*
 * PROJECT:     LiberNT branding
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System branding formatter
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <windows.h>
#include <wchar.h>

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(instance);
    return TRUE;
}

WCHAR *WINAPI BrandingFormatString(const WCHAR *format)
{
    SIZE_T length;
    WCHAR *result;

    if (!format)
        return NULL;

    length = wcslen(format);
    if (length >= MAXSIZE_T / sizeof(*result))
        return NULL;

    result = GlobalAlloc(GMEM_FIXED, (length + 1) * sizeof(*result));
    if (result)
        memcpy(result, format, (length + 1) * sizeof(*result));
    return result;
}
