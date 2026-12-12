/*
 * PROJECT:     LiberNT Direct3D runtimes
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DISABLE_GRAPHICS_API_FALLBACK: turn off the wined3d and vkd3d fallback
 * COPYRIGHT:   Copyright 2026 Roti-Poulet <roti.poulet.cuit@gmail.com>
 */

#ifndef _LIBERNT_GRAPHICS_FALLBACK_H
#define _LIBERNT_GRAPHICS_FALLBACK_H

#include <windef.h>
#include <winbase.h>

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))
#endif

#define GRAPHICS_API_FALLBACK_VARIABLE L"DISABLE_GRAPHICS_API_FALLBACK"

static inline BOOL graphics_api_fallback_disabled(void)
{
    WCHAR value[2];
    DWORD length;

    length = GetEnvironmentVariableW(GRAPHICS_API_FALLBACK_VARIABLE, value, ARRAY_SIZE(value));
    if (!length)
        return FALSE;
    if (length >= ARRAY_SIZE(value))
        return TRUE;
    return value[0] != L'0';
}

#endif
