/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tell the taskbars of every display that the pinned programs changed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define TASKBAR_PIN_CHANGED_MESSAGE L"TaskbarPinningChanged"

static BOOL CALLBACK
TaskbarPin_NotifyChild(HWND hWnd, LPARAM lParam)
{
    WCHAR szClass[32];

    if (hWnd != (HWND)lParam && GetClassNameW(hWnd, szClass, _countof(szClass)) &&
        !lstrcmpW(szClass, L"MSTaskSwWClass"))
    {
        PostMessageW(hWnd, RegisterWindowMessageW(TASKBAR_PIN_CHANGED_MESSAGE), 0, 0);
    }
    return TRUE;
}

static inline VOID
TaskbarPin_NotifyTaskbars(HWND hwndSkip)
{
    static const PCWSTR Classes[] = { L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd" };

    for (UINT i = 0; i < _countof(Classes); i++)
    {
        HWND hwndTray = NULL;

        while ((hwndTray = FindWindowExW(NULL, hwndTray, Classes[i], NULL)) != NULL)
            EnumChildWindows(hwndTray, TaskbarPin_NotifyChild, (LPARAM)hwndSkip);
    }
}
