/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Menus of buttons: a second click on the button closes its menu
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <commctrl.h>

/* Finds the button at a screen position, in this process only: a child window or a toolbar item */
static inline BOOL
LntButtonAt(POINT Point, RECT *Button)
{
    HWND Window = WindowFromPoint(Point);
    WCHAR Class[32];
    DWORD Process = 0;
    POINT Client = Point;
    INT Item;

    if (!Window || GetAncestor(Window, GA_ROOT) == Window)
        return FALSE;
    GetWindowThreadProcessId(Window, &Process);
    if (Process != GetCurrentProcessId())
        return FALSE;
    if (!GetClassNameW(Window, Class, ARRAYSIZE(Class)) || lstrcmpiW(Class, TOOLBARCLASSNAMEW))
        return GetWindowRect(Window, Button);
    ScreenToClient(Window, &Client);
    Item = (INT)SendMessageW(Window, TB_HITTEST, 0, (LPARAM)&Client);
    if (Item < 0 || !SendMessageW(Window, TB_GETITEMRECT, Item, (LPARAM)Button))
        return FALSE;
    MapWindowPoints(Window, NULL, (POINT *)Button, 2);
    return TRUE;
}

/* A click outside a menu closes it and then goes to the window under the mouse. When that is the button that opened the
   menu, the click would open it again, so it is taken out of the queue together with its release. The release is the
   one for the window that got the press: releases for other windows of the thread, and for its child windows, stay in
   the queue. */
static inline VOID
LntSkipButtonPress(const RECT *Button)
{
    static const UINT Presses[][4] = {
        { WM_LBUTTONDOWN, WM_LBUTTONUP, WM_NCLBUTTONDOWN, WM_NCLBUTTONUP },
        { WM_RBUTTONDOWN, WM_RBUTTONUP, WM_NCRBUTTONDOWN, WM_NCRBUTTONUP },
    };
    UINT i, j;
    MSG Msg;

    for (i = 0; i < ARRAYSIZE(Presses); i++)
    {
        const INT Key = (i == 0) == !GetSystemMetrics(SM_SWAPBUTTON) ? VK_LBUTTON : VK_RBUTTON;
        MSG Other[8];
        UINT Held = 0, Release = 0;
        HWND Target = NULL;

        for (j = 0; j < 4 && !Target; j += 2)
        {
            if (PeekMessageW(&Msg, NULL, Presses[i][j], Presses[i][j], PM_NOREMOVE) && PtInRect(Button, Msg.pt) &&
                PeekMessageW(&Msg, NULL, Presses[i][j], Presses[i][j], PM_REMOVE))
            {
                Target = Msg.hwnd;
                Release = Presses[i][j + 1];
            }
        }
        if (!Target)
            continue;
        while (GetAsyncKeyState(Key) < 0)
        {
            MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
            while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            {
                if (Msg.message == WM_QUIT)
                {
                    PostQuitMessage((INT)Msg.wParam);
                    return;
                }
                if (Msg.message == Release && Msg.hwnd == Target)
                    return;
                TranslateMessage(&Msg);
                DispatchMessageW(&Msg);
            }
        }
        /* Filtering by a window also returns the messages of its child windows. Those are put back in the same order, but
           after the messages that are queued now. */
        while (PeekMessageW(&Msg, Target, Release, Release, PM_REMOVE) && Msg.hwnd != Target)
        {
            if (Held == ARRAYSIZE(Other))
            {
                PostMessageW(Msg.hwnd, Msg.message, Msg.wParam, Msg.lParam);
                break;
            }
            Other[Held++] = Msg;
        }
        for (j = 0; j < Held; j++)
            PostMessageW(Other[j].hwnd, Other[j].message, Other[j].wParam, Other[j].lParam);
        return;
    }
}

/* TrackPopupMenuEx for the menu of a button. Button: its place on the screen, or NULL for the button under the mouse. */
static inline INT
LntTrackButtonMenu(HMENU Menu, UINT Flags, INT X, INT Y, HWND Owner, TPMPARAMS *Params, const RECT *Button)
{
    RECT Found;
    POINT Point;
    INT Command;

    if (!Button && GetCursorPos(&Point) && LntButtonAt(Point, &Found))
        Button = &Found;
    Command = TrackPopupMenuEx(Menu, Flags, X, Y, Owner, Params);
    if (Button && !Command)
        LntSkipButtonPress(Button);
    return Command;
}
