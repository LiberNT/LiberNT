/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The keys the system keeps for itself: the Start menu, the input layout switches and PrintScreen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_TOGGLE_COUNT 2u

typedef struct _W32K_SYSTEM_KEY_SESSION
{
    /* The direction the held keys select on release, by toggle: 0 for none, 1 for the next layout, -1 for the previous one */
    CHAR W32kHeldToggle[W32K_TOGGLE_COUNT];
} W32K_SYSTEM_KEY_SESSION;

W32K_DEFINE_SESSION_PART(W32kSystemKeySession, W32K_SYSTEM_KEY_SESSION, NULL);

#define W32kHeldToggle (W32K_FULL_SESSION(W32kSystemKeySession, W32K_SYSTEM_KEY_SESSION)->W32kHeldToggle)

BOOLEAN
W32kIsSystemHotKey(
    _In_ UINT Modifiers,
    _In_ UINT VirtualKey)
{
    Modifiers &= MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN;
    if (VirtualKey == VK_SPACE)
        return Modifiers == MOD_WIN || Modifiers == (MOD_WIN | MOD_SHIFT);
    return (VirtualKey == 0 && Modifiers == MOD_WIN) || (VirtualKey == VK_ESCAPE && Modifiers == MOD_CONTROL);
}

/* The thread with the input takes the layout when it next looks for a message */
static
VOID
W32kSwitchInputLayout(
    _In_ BOOLEAN Forward,
    _In_ W32K_LAYOUT_FILTER Filter)
{
    PW32K_WINDOW Target;
    BOOLEAN System;
    HKL Layout;

    ASSERT(W32kIsUserLockedExclusive());

    Target = W32kKeyTarget(&System);
    if (Target == NULL || (Filter == W32kLayoutOtherLanguage && W32kIsImeDisabled(Target->Thread)))
        return;
    Layout = W32kNextLayoutLocked(Target->Thread, Forward, Filter);
    if (Layout == NULL)
        return;
    W32kSetForegroundLayout(Layout);
    if (W32kThreadQueue(Target->Thread) != NULL)
        W32kThreadQueue(Target->Thread)->LayoutKeyPending = TRUE;
}

VOID
W32kFollowForegroundLayout(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_QUEUE Queue = W32kThreadQueue(W32Thread);
    BOOLEAN KeyPending = FALSE;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Queue != NULL)
    {
        KeyPending = Queue->LayoutKeyPending;
        Queue->LayoutKeyPending = FALSE;
    }
    if (KeyPending || !W32kIsImeDisabled(W32Thread))
        W32kSyncForegroundLayout(W32Thread);
}

VOID
W32kSystemHotKeyPressed(
    _In_ UINT Modifiers,
    _In_ UINT VirtualKey,
    _In_ BOOLEAN Repeat)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsSystemHotKey(Modifiers, VirtualKey));

    if (VirtualKey != VK_SPACE)
    {
        if (!Repeat)
            W32kShellTaskList();
        return;
    }
    W32kSwitchInputLayout(!(Modifiers & MOD_SHIFT), W32kLayoutAny);
}

/* Left Alt+Shift and Ctrl+Shift switch when the first of the two is released; another key in between makes it a different shortcut */
VOID
W32kTrackLayoutToggle(
    _In_ UCHAR Vk,
    _In_ BOOLEAN Up)
{
    ULONG Index;
    UCHAR Modifier;
    CHAR Direction;

    ASSERT(W32kIsUserLockedExclusive());

    for (Index = 0; Index < W32K_TOGGLE_COUNT; Index++)
    {
        switch (W32kGetLayoutToggleKey(Index == 0))
        {
            case W32K_TOGGLE_LEFT_ALT:
                Modifier = VK_MENU;
                break;
            case W32K_TOGGLE_CONTROL:
                Modifier = VK_CONTROL;
                break;
            default:
                /* TODO: the grave accent key, which also selects a layout */
                W32kHeldToggle[Index] = 0;
                continue;
        }
        if (Vk != VK_SHIFT && Vk != Modifier)
        {
            if (!Up)
                W32kHeldToggle[Index] = 0;
            continue;
        }
        if (!Up)
        {
            if (W32kIsAsyncKeyDown(VK_SHIFT) && W32kIsAsyncKeyDown(Modifier == VK_MENU ? VK_LMENU : VK_CONTROL))
                W32kHeldToggle[Index] = W32kIsAsyncKeyDown(VK_LSHIFT) ? 1 : -1;
            continue;
        }
        Direction = W32kHeldToggle[Index];
        if (Direction == 0)
            continue;
        RtlZeroMemory(W32kHeldToggle, sizeof(W32kHeldToggle));
        W32kSwitchInputLayout(Direction > 0, Index == 0 ? W32kLayoutOtherLanguage : W32kLayoutSameLanguage);
        return;
    }
}

/* The user lock is left while the compositor brings the screen up to date */
VOID
W32kSnapshotKeyPressed(
    _In_ BOOLEAN ActiveWindow)
{
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();
    PW32K_WINDOW Active = NULL;
    BITMAP *Picture;
    SIZE_T Size;
    ULONG Depth;
    RECT Area;

    ASSERT(W32kIsUserLockedExclusive());

    if (ActiveWindow && Foreground != NULL)
        Active = (PW32K_WINDOW)Foreground->Active;
    if (Active != NULL)
        Area = Active->WindowRect;
    else
        W32kGetVirtualScreenLocked(&Area);

    Depth = W32kLeaveUserForCallout();
    Picture = W32kCopyScreenPicture(&Area, &Size);
    W32kEnterUserAfterCallout(Depth);
    if (Picture != NULL)
        W32kSetClipboardPicture(Picture, Size);
}
