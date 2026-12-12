/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Desktop style measurements and corner activation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

static inline HFONT
ShellCreateClockFont(INT Height, BOOL Light)
{
    return CreateFontW(-Height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, Light ? DEFAULT_QUALITY : ANTIALIASED_QUALITY,
                       DEFAULT_PITCH, L"Segoe UI");
}
