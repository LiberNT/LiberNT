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

/* The release that LntSkipButtonPress leaves in the queue for a hook to take out as it is read. Each thread, and each
   source file that includes this, has its own: a second skip on the same thread replaces one that is still waiting. */
enum
{
    LNT_SKIP_HOOK,
    LNT_SKIP_TARGET,
    LNT_SKIP_RELEASE,
    LNT_SKIP_FIELDS
};

static inline DWORD
LntSkipSlot(UINT Field)
{
    static DWORD volatile Slots[LNT_SKIP_FIELDS] = { TLS_OUT_OF_INDEXES, TLS_OUT_OF_INDEXES, TLS_OUT_OF_INDEXES };
    DWORD Slot = Slots[Field], Allocated;

    if (Slot == TLS_OUT_OF_INDEXES)
    {
        Allocated = TlsAlloc();
        if (Allocated == TLS_OUT_OF_INDEXES)
            return TLS_OUT_OF_INDEXES;
        Slot = (DWORD)InterlockedCompareExchange((LONG volatile *)&Slots[Field], (LONG)Allocated,
                                                 (LONG)TLS_OUT_OF_INDEXES);
        if (Slot == TLS_OUT_OF_INDEXES)
            return Allocated;
        TlsFree(Allocated);
    }
    return Slot;
}

static inline BOOL
LntSkipReady(VOID)
{
    UINT Field;

    for (Field = 0; Field < LNT_SKIP_FIELDS; Field++)
    {
        if (LntSkipSlot(Field) == TLS_OUT_OF_INDEXES)
            return FALSE;
    }
    return TRUE;
}

static inline PVOID
LntSkipGet(UINT Field)
{
    DWORD Slot = LntSkipSlot(Field);

    return Slot == TLS_OUT_OF_INDEXES ? NULL : TlsGetValue(Slot);
}

static inline VOID
LntSkipSet(UINT Field, PVOID Value)
{
    DWORD Slot = LntSkipSlot(Field);

    if (Slot != TLS_OUT_OF_INDEXES)
        TlsSetValue(Slot, Value);
}

static inline BOOL
LntIsButtonPress(UINT Message)
{
    return Message == WM_LBUTTONDOWN || Message == WM_RBUTTONDOWN || Message == WM_MBUTTONDOWN ||
           Message == WM_XBUTTONDOWN || Message == WM_NCLBUTTONDOWN || Message == WM_NCRBUTTONDOWN ||
           Message == WM_NCMBUTTONDOWN || Message == WM_NCXBUTTONDOWN;
}

/* Turns the skipped release into WM_NULL when it is taken out of the queue. Gives up at the next press, or when the window
   is gone, because then the release is not coming. */
static inline LRESULT CALLBACK
LntSkipReleaseHook(INT Code, WPARAM Remove, LPARAM Param)
{
    HHOOK Hook = (HHOOK)LntSkipGet(LNT_SKIP_HOOK);
    HWND Target = (HWND)LntSkipGet(LNT_SKIP_TARGET);
    UINT Release = (UINT)(UINT_PTR)LntSkipGet(LNT_SKIP_RELEASE);
    MSG *Msg = (MSG *)Param;
    BOOL Done = FALSE;
    LRESULT Result;

    if (Code == HC_ACTION && (Remove & PM_REMOVE) && Msg)
    {
        if (Msg->hwnd == Target && Msg->message == Release)
        {
            Msg->message = WM_NULL;
            Done = TRUE;
        }
        else
        {
            Done = LntIsButtonPress(Msg->message) || !IsWindow(Target);
        }
    }
    Result = CallNextHookEx(Hook, Code, Remove, Param);
    if (Done && Hook && (HHOOK)LntSkipGet(LNT_SKIP_HOOK) == Hook)
    {
        LntSkipSet(LNT_SKIP_HOOK, NULL);
        UnhookWindowsHookEx(Hook);
    }
    return Result;
}

/* A click outside a menu closes it and then goes to the window under the mouse. When that is the button that opened the
   menu, the click would open it again, so the press is taken out of the queue, and its release is dropped when it is read.
   The release is the one for the window that got the press. Nothing else is taken out or posted again, so releases for
   other windows of the thread, and for its child windows, keep their place in the queue. */
static inline VOID
LntSkipButtonPress(const RECT *Button)
{
    static const UINT Presses[][4] = {
        { WM_LBUTTONDOWN, WM_LBUTTONUP, WM_NCLBUTTONDOWN, WM_NCLBUTTONUP },
        { WM_RBUTTONDOWN, WM_RBUTTONUP, WM_NCRBUTTONDOWN, WM_NCRBUTTONUP },
    };
    UINT i, j;
    MSG Msg;

    if (!LntSkipReady())
        return;
    for (i = 0; i < ARRAYSIZE(Presses); i++)
    {
        UINT Release = 0;
        HWND Target = NULL;
        HHOOK Old;

        for (j = 0; j < 4 && !Target; j += 2)
        {
            if (PeekMessageW(&Msg, NULL, Presses[i][j], Presses[i][j], PM_NOREMOVE) && Msg.message == Presses[i][j] &&
                PtInRect(Button, Msg.pt) && PeekMessageW(&Msg, NULL, Presses[i][j], Presses[i][j], PM_REMOVE))
            {
                if (Msg.message == Presses[i][j])
                {
                    Target = Msg.hwnd;
                    Release = Presses[i][j + 1];
                }
                else if (Msg.message == WM_QUIT)
                {
                    PostQuitMessage((INT)Msg.wParam);
                }
            }
        }
        if (!Target)
            continue;
        Old = (HHOOK)LntSkipGet(LNT_SKIP_HOOK);
        LntSkipSet(LNT_SKIP_HOOK, NULL);
        if (Old)
            UnhookWindowsHookEx(Old);
        LntSkipSet(LNT_SKIP_TARGET, Target);
        LntSkipSet(LNT_SKIP_RELEASE, (PVOID)(UINT_PTR)Release);
        LntSkipSet(LNT_SKIP_HOOK, SetWindowsHookExW(WH_GETMESSAGE, LntSkipReleaseHook, NULL, GetCurrentThreadId()));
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
