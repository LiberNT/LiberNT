/*
 * PROJECT:     LiberNT Direct3D runtimes
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     DISABLE_GRAPHICS_API_FALLBACK: opt-out of the wined3d/vkd3d fallback
 *
 * The Direct3D runtimes use the native user-mode driver first and fall back to
 * wined3d (Direct3D 8/9/10/11, DirectDraw) or vkd3d (Direct3D 12) when no native
 * driver takes the device. The DISABLE_GRAPHICS_API_FALLBACK environment
 * variable, normally set as a system variable, turns that fallback off.
 *
 *   unset, empty or "0"  fallback allowed (default)
 *   any other value      fallback disabled: device creation that would have
 *                        needed it fails instead
 *
 * The variable is read at each device creation, so a change applies to the
 * processes started after it.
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

    /* An unset or empty variable returns 0. A value that does not fit the
     * buffer returns the size it needs, and cannot be the single "0". */
    length = GetEnvironmentVariableW(GRAPHICS_API_FALLBACK_VARIABLE, value, ARRAY_SIZE(value));
    if (!length)
        return FALSE;
    if (length >= ARRAY_SIZE(value))
        return TRUE;
    return value[0] != L'0';
}

#endif /* _LIBERNT_GRAPHICS_FALLBACK_H */
