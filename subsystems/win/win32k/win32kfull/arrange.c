/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Arranging windows on a part of the work area, by dragging them to its edges or by the Windows key
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "arrange.h"

BOOLEAN
W32kIsWindowArranged(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(Window->Arrangement == 0 || W32kIsArrangement(Window->Arrangement));

    return Window->Arrangement != 0 && !(Window->Style & (WS_MINIMIZE | WS_MAXIMIZE));
}

/* Setting is the parameter of the way it is asked for: SPI_GETDOCKMOVING, SPI_GETSNAPSIZING or 0 for a key */
BOOLEAN
W32kMayArrange(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Setting)
{
    ASSERT(W32kIsUserLockedExclusive());

    if ((Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)) || (Window->Style & WS_CHILD))
        return FALSE;
    if ((Window->Style & (WS_THICKFRAME | WS_MAXIMIZEBOX)) != (WS_THICKFRAME | WS_MAXIMIZEBOX))
        return FALSE;
    return W32kGetSystemParameterLocked(SPI_GETWINARRANGING) != 0 &&
           (Setting == 0 || W32kGetSystemParameterLocked(Setting) != 0);
}

ULONG
W32kArrangeZoneAt(
    _In_ POINT Point,
    _Out_ PRECT Area)
{
    RECT Monitors[MULTI_WORK_MAX_MONITORS];
    RECT Work[MULTI_WORK_MAX_MONITORS];
    ULONG Count = W32kQueryMonitorAreas(Monitors, Work, RTL_NUMBER_OF(Monitors));

    ASSERT(W32kIsUserLockedExclusive());

    return W32kArrangeZone(Monitors, Work, Count, Point, W32kGetMonitorDpiLocked(NULL), Area);
}

VOID
W32kForgetArrangement(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Arrangement == 0)
        return;
    Window->Arrangement = 0;
    W32kUpdateWindowView(Window);
}

/* Normal is where the window goes when it is restored */
VOID
W32kArrangeWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_ ULONG Arrangement,
    _In_ const RECT *Area,
    _In_ const POINT *MinTrack,
    _In_ const RECT *Normal)
{
    RECT Rect = Window->WindowRect;
    RECT From = Window->WindowRect;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kWindowAlive(Window));
    ASSERT(W32kIsArrangement(Arrangement));
    ASSERT(!(Window->Style & (WS_MINIMIZE | WS_MAXIMIZE | WS_CHILD)));

    W32kArrangeRect(Area, Arrangement, MinTrack, &Rect);
    Window->NormalRect = *Normal;
    Window->Arrangement = (UCHAR)Arrangement;
    W32kUpdateWindowView(Window);
    W32kSetWindowPos(Window, NULL, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top,
                     SWP_NOZORDER | SWP_NOOWNERZORDER);
    if (W32kWindowAlive(Window))
        W32kAnimateWindowMove(Window, &From);
}

/* A double click on the top or bottom border gives a window the full height of its work area, and the next one takes it back */
BOOLEAN
W32kToggleTallWindow(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    MINMAXINFO MinMax;
    RECT Monitor;
    RECT Work;
    RECT Normal;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if ((Window->Style & (WS_MINIMIZE | WS_MAXIMIZE)) || !W32kMayArrange(Window, SPI_GETSNAPSIZING))
        return FALSE;
    W32kThreadLock(Window, &Lock);
    if (Window->Arrangement == W32K_ARRANGE_TALL)
    {
        W32kShowWindow(Window, SW_RESTORE);
    }
    else
    {
        MinMax = W32kGetMinMaxInfo(Window);
        if (W32kWindowAlive(Window) && !(Window->Style & (WS_MINIMIZE | WS_MAXIMIZE)))
        {
            Normal = (Window->Arrangement != 0) ? Window->NormalRect : Window->WindowRect;
            W32kGetMonitorRectsLocked(&Window->WindowRect, MONITOR_DEFAULTTONEAREST, &Monitor, &Work);
            W32kArrangeWindow(Window, W32K_ARRANGE_TALL, &Work, &MinMax.ptMinTrackSize, &Normal);
        }
    }
    W32kThreadUnlock(&Lock);
    return TRUE;
}

/* The work area on the given side of Work, or Work itself when no monitor is there */
static
VOID
W32kNextWorkArea(
    _In_ const RECT *Work,
    _In_ BOOLEAN Left,
    _Out_ PRECT Next)
{
    RECT Monitors[MULTI_WORK_MAX_MONITORS];
    RECT Areas[MULTI_WORK_MAX_MONITORS];
    ULONG Count = W32kQueryMonitorAreas(Monitors, Areas, RTL_NUMBER_OF(Monitors));
    LONG Middle = Work->top + (Work->bottom - Work->top) / 2;
    ULONG Best = Count;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    for (Index = 0; Index < Count; Index++)
    {
        if (Middle < Monitors[Index].top || Middle >= Monitors[Index].bottom)
            continue;
        if (Left ? Areas[Index].right > Work->left : Areas[Index].left < Work->right)
            continue;
        if (Best == Count || (Left ? Areas[Index].right > Areas[Best].right : Areas[Index].left < Areas[Best].left))
            Best = Index;
    }
    *Next = (Best != Count) ? Areas[Best] : *Work;
}

/* Left and Right go through the half on that side, the other half of the next monitor and the normal place; Up and Down
 * make a half a quarter and back, and change between maximized, normal and minimized */
VOID
W32kArrangeByKey(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Vk)
{
    ULONG Side = (Vk == VK_LEFT) ? W32K_ARRANGE_LEFT : W32K_ARRANGE_RIGHT;
    ULONG Arrangement;
    ULONG Next = 0;
    MINMAXINFO MinMax;
    RECT Monitor;
    RECT Work;
    RECT Normal;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Vk == VK_LEFT || Vk == VK_RIGHT || Vk == VK_UP || Vk == VK_DOWN);

    if ((Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)) || (Window->Style & WS_CHILD) ||
        W32kGetSystemParameterLocked(SPI_GETWINARRANGING) == 0)
    {
        return;
    }
    Arrangement = W32kIsWindowArranged(Window) ? Window->Arrangement : 0;
    W32kGetMonitorRectsLocked(&Window->WindowRect, MONITOR_DEFAULTTONEAREST, &Monitor, &Work);

    if (Vk == VK_LEFT || Vk == VK_RIGHT)
    {
        if (!(Window->Style & WS_THICKFRAME) || (Window->Style & WS_MINIMIZE))
            return;
        /* FIXME: a quarter goes the way of a half until the keys on a quarter are measured */
        if ((Arrangement & W32K_ARRANGE_SIDES) == Side)
        {
            Next = Side ^ W32K_ARRANGE_SIDES;
            W32kNextWorkArea(&Work, Vk == VK_LEFT, &Work);
        }
        else if ((Arrangement & W32K_ARRANGE_SIDES) == (Side ^ W32K_ARRANGE_SIDES))
        {
            W32kShowWindow(Window, SW_RESTORE);
            return;
        }
        else
        {
            Next = Side;
        }
    }
    else if (Vk == VK_UP)
    {
        if (Window->Style & WS_MINIMIZE)
        {
            W32kShowWindow(Window, SW_RESTORE);
            return;
        }
        if (Window->Style & WS_MAXIMIZE)
        {
            if (!(Window->Style & WS_THICKFRAME))
                return;
            Next = W32K_ARRANGE_SIDES | W32K_ARRANGE_TOP;
        }
        else if ((Arrangement & W32K_ARRANGE_SIDES) == 0 || (Arrangement & W32K_ARRANGE_TOP))
        {
            if ((Window->Style & WS_MAXIMIZEBOX) && (Arrangement & W32K_ARRANGE_SIDES) != W32K_ARRANGE_SIDES)
                W32kShowWindow(Window, SW_MAXIMIZE);
            return;
        }
        else
        {
            Next = (Arrangement & W32K_ARRANGE_BOTTOM) ? Arrangement & W32K_ARRANGE_SIDES : Arrangement | W32K_ARRANGE_TOP;
        }
    }
    else
    {
        if (Window->Style & WS_MAXIMIZE)
        {
            W32kShowWindow(Window, SW_RESTORE);
            return;
        }
        if ((Arrangement & W32K_ARRANGE_SIDES) == 0 || (Arrangement & W32K_ARRANGE_BOTTOM) ||
            (Arrangement & W32K_ARRANGE_SIDES) == W32K_ARRANGE_SIDES)
        {
            if (Window->Style & WS_MINIMIZEBOX)
                W32kShowWindow(Window, SW_MINIMIZE);
            return;
        }
        Next = (Arrangement & W32K_ARRANGE_TOP) ? Arrangement & W32K_ARRANGE_SIDES : Arrangement | W32K_ARRANGE_BOTTOM;
    }

    ASSERT(Next != 0);
    if ((Next & W32K_ARRANGE_SIDES) == W32K_ARRANGE_SIDES && !(Next & W32K_ARRANGE_TALL))
        return;
    Normal = (Arrangement != 0 || (Window->Style & WS_MAXIMIZE)) ? Window->NormalRect : Window->WindowRect;
    if (Window->Style & WS_MAXIMIZE)
        W32kShowWindow(Window, SW_RESTORE);
    if (!W32kWindowAlive(Window))
        return;
    MinMax = W32kGetMinMaxInfo(Window);
    if (W32kWindowAlive(Window) && !(Window->Style & (WS_MINIMIZE | WS_MAXIMIZE | WS_CHILD)))
        W32kArrangeWindow(Window, Next, &Work, &MinMax.ptMinTrackSize, &Normal);
}

/* The Windows key with an arrow; the thread of the active window arranges it */
BOOLEAN
W32kArrangeKey(
    _In_ UCHAR Vk,
    _In_ UINT Modifiers)
{
    PW32K_INPUT_QUEUE Foreground = W32kGetForegroundInputQueue();
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());

    if (Modifiers != MOD_WIN || (Vk != VK_LEFT && Vk != VK_RIGHT && Vk != VK_UP && Vk != VK_DOWN) ||
        W32kGetSystemParameterLocked(SPI_GETWINARRANGING) == 0)
    {
        return FALSE;
    }
    Window = (Foreground != NULL) ? (PW32K_WINDOW)Foreground->Active : NULL;
    if (Window != NULL)
        W32kPostArrangeEvent(Window, Vk);
    return TRUE;
}
