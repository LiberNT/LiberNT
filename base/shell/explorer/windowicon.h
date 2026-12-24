/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Asks a window for its icon without waiting on a window that cannot answer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WINDOW_ICON_TIMEOUT_MS 100

/* SMTO_NOTIMEOUTIFNOTHUNG would wait forever here: a program stopped in a debugger never counts as hung */
static inline BOOL
AskWindowForIcon(
    _In_ HWND hwnd,
    _In_ WPARAM Type,
    _Out_ HICON *Icon)
{
    DWORD_PTR Answer = 0;
    BOOL Answered = SendMessageTimeoutW(hwnd, WM_GETICON, Type, 0, SMTO_ABORTIFHUNG, WINDOW_ICON_TIMEOUT_MS, &Answer) != 0;

    *Icon = (HICON)Answer;
    return Answered;
}
