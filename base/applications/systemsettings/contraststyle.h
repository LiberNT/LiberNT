/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Visual style path expansion and fallback when leaving Contrast themes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <wchar.h>

typedef int (*CONTRAST_STYLE_EXPAND_FN)(const wchar_t *input, wchar_t *output, size_t output_cap, void *ctx);
typedef int (*CONTRAST_STYLE_APPLY_FN)(const wchar_t *style, const wchar_t *color, const wchar_t *size, void *ctx);

/*
 * Resolves the saved visual style path (expanding environment strings such as
 * %SystemRoot% from REG_EXPAND_SZ values), applies it with its saved color and
 * size, and falls back to the default Aero visual style if the saved value is
 * empty or fails to apply. Returns non-zero if a visual style was applied.
 */
static inline int
ContrastRestoreVisualStyleCore(
    const wchar_t *saved_style,
    const wchar_t *saved_color,
    const wchar_t *saved_size,
    const wchar_t *default_style,
    CONTRAST_STYLE_EXPAND_FN expand_fn,
    CONTRAST_STYLE_APPLY_FN apply_fn,
    void *ctx)
{
    wchar_t expanded[1024];
    const wchar_t *candidate = saved_style;
    const wchar_t *color = (saved_color && *saved_color) ? saved_color : NULL;
    const wchar_t *size = (saved_size && *saved_size) ? saved_size : NULL;

    if (!apply_fn)
        return 0;

    if (candidate && *candidate)
    {
        if (expand_fn && wcschr(candidate, L'%') != NULL)
        {
            if (expand_fn(candidate, expanded, sizeof(expanded) / sizeof(expanded[0]), ctx) && expanded[0] != L'\0')
                candidate = expanded;
        }
        if (apply_fn(candidate, color, size, ctx))
            return 1;
    }

    if (default_style && *default_style)
    {
        if (apply_fn(default_style, NULL, NULL, ctx))
            return 1;
    }

    return 0;
}
