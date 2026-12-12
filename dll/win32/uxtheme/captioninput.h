/*
 * PROJECT:     LiberNT UXTheme
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Nonclient caption input and compositor properties
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

typedef struct _THEME_CAPTION_INPUT
{
    UINT Hot;
    UINT Down;
} THEME_CAPTION_INPUT;

static inline THEME_CAPTION_INPUT
ThemeCaptionInput(UINT Hit, UINT Tracking, BOOL Captured)
{
    THEME_CAPTION_INPUT Input = { HTNOWHERE, HTNOWHERE };

    if (Tracking)
    {
        if (Captured && Tracking == Hit)
            Input.Down = Hit;
    }
    else if (Hit == HTMINBUTTON || Hit == HTMAXBUTTON || Hit == HTCLOSE || Hit == HTHELP)
        Input.Hot = Hit;
    return Input;
}

static inline BOOL
ThemeCaptionCommitProperty(HWND Window, ULONG *Cached, LPCWSTR Name, ULONG Value)
{
    if (*Cached == Value)
        return TRUE;
    if (Value)
    {
        if (!SetPropW(Window, Name, (HANDLE)(ULONG_PTR)Value))
            return FALSE;
    }
    else if (!RemovePropW(Window, Name) && GetPropW(Window, Name))
        return FALSE;
    *Cached = Value;
    return TRUE;
}
