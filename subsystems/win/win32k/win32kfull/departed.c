/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows follow the displays they are on, and go back to a display that returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_TAG_DEPARTED 'eD3W'

/* A window of an unplugged display, or a minimized one of a display that moved, by its normal rectangle on that display */
typedef struct _W32K_DEPARTED_WINDOW
{
    LIST_ENTRY Link;
    HWND Window;
    RECT Normal;
    WCHAR Device[RTL_FIELD_SIZE(W32K_MONITOR_VIEW, Device) / sizeof(WCHAR)];
} W32K_DEPARTED_WINDOW, *PW32K_DEPARTED_WINDOW;

typedef struct _W32K_DEPARTED_SESSION
{
    LIST_ENTRY W32kDepartedWindows;
} W32K_DEPARTED_SESSION;

static
VOID
NTAPI
W32kInitializeDepartedSession(
    _Inout_ PVOID Part)
{
    W32K_DEPARTED_SESSION *Session = Part;

    InitializeListHead(&Session->W32kDepartedWindows);
}

W32K_DEFINE_SESSION_PART(W32kDepartedSession, W32K_DEPARTED_SESSION, W32kInitializeDepartedSession);

#define W32kDepartedWindows (W32K_FULL_SESSION(W32kDepartedSession, W32K_DEPARTED_SESSION)->W32kDepartedWindows)

static
PW32K_DEPARTED_WINDOW
W32kFindDepartedWindow(
    _In_ PW32K_WINDOW Window)
{
    HWND Handle = W32kWindowHandle(Window);
    PW32K_DEPARTED_WINDOW Departed;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (Entry = W32kDepartedWindows.Flink; Entry != &W32kDepartedWindows; Entry = Entry->Flink)
    {
        Departed = CONTAINING_RECORD(Entry, W32K_DEPARTED_WINDOW, Link);
        if (Departed->Window == Handle)
            return Departed;
    }
    return NULL;
}

VOID
W32kForgetDepartedWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_DEPARTED_WINDOW Departed;

    ASSERT(W32kIsUserLockedExclusive());

    while ((Departed = W32kFindDepartedWindow(Window)) != NULL)
    {
        RemoveEntryList(&Departed->Link);
        ExFreePoolWithTag(Departed, W32K_TAG_DEPARTED);
    }
}

/* A minimized window keeps its old normal position until it is restored, which happens on the display that moved */
BOOLEAN
W32kGetDepartedRect(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Rect)
{
    PW32K_DEPARTED_WINDOW Departed;
    RECT Monitor;

    ASSERT(W32kIsUserLocked());

    if (!(Window->Style & WS_MINIMIZE))
        return FALSE;
    Departed = W32kFindDepartedWindow(Window);
    if (Departed == NULL || !W32kFindDisplayRectLocked(Departed->Device, &Monitor))
        return FALSE;
    *Rect = Departed->Normal;
    W32kOffsetRect(Rect, Monitor.left, Monitor.top);
    return TRUE;
}

/* A minimized window stays on its display that moved when it is given a normal position on no display */
VOID
W32kPlaceDepartedWindow(
    _In_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect)
{
    RECT Departed;
    RECT Monitor;
    RECT Nearest;
    RECT Work;

    ASSERT(W32kIsUserLocked());

    if (!W32kGetDepartedRect(Window, &Departed) || W32kGetMonitorRectsLocked(Rect, MONITOR_DEFAULTTONULL, &Nearest, &Work) ||
        !W32kGetMonitorRectsLocked(&Departed, MONITOR_DEFAULTTONULL, &Monitor, &Work) ||
        !W32kGetMonitorRectsLocked(Rect, MONITOR_DEFAULTTONEAREST, &Nearest, &Work))
    {
        return;
    }
    W32kOffsetRect(Rect, Monitor.left - Nearest.left, Monitor.top - Nearest.top);
    W32kOffsetRect(Rect, min(Monitor.right - Rect->right, 0), min(Monitor.bottom - Rect->bottom, 0));
    W32kOffsetRect(Rect, max(Monitor.left - Rect->left, 0), max(Monitor.top - Rect->top, 0));
}

static
VOID
W32kRememberDepartedRect(
    _In_ PW32K_WINDOW Window,
    _In_ const W32K_MONITOR_VIEW *View,
    _In_ const RECT *Normal)
{
    PW32K_DEPARTED_WINDOW Departed;

    ASSERT(W32kIsUserLockedExclusive());

    Departed = ExAllocatePoolZero(PagedPool, sizeof(*Departed), W32K_TAG_DEPARTED);
    if (Departed == NULL)
        return;
    Departed->Window = W32kWindowHandle(Window);
    Departed->Normal = *Normal;
    W32kOffsetRect(&Departed->Normal, -View->Monitor.left, -View->Monitor.top);
    C_ASSERT(sizeof(Departed->Device) == sizeof(View->Device));
    RtlCopyMemory(Departed->Device, View->Device, sizeof(Departed->Device));
    ASSERT(Departed->Device[RTL_NUMBER_OF(Departed->Device) - 1] == UNICODE_NULL);
    InsertTailList(&W32kDepartedWindows, &Departed->Link);
}

/* What is remembered for a display that leaves replaces what was, save for the windows that are still minimized */
static
VOID
W32kForgetWindowsOfDisplay(
    _In_ PCWSTR Device)
{
    PW32K_DEPARTED_WINDOW Departed;
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = W32kDepartedWindows.Flink; Entry != &W32kDepartedWindows; Entry = Next)
    {
        Next = Entry->Flink;
        Departed = CONTAINING_RECORD(Entry, W32K_DEPARTED_WINDOW, Link);
        Window = W32kValidateWindow(Departed->Window);
        if (Window != NULL && ((Window->Style & WS_MINIMIZE) || wcscmp(Departed->Device, Device) != 0))
            continue;
        RemoveEntryList(Entry);
        ExFreePoolWithTag(Departed, W32K_TAG_DEPARTED);
    }
}

static
BOOLEAN
W32kPutRectOnDisplay(
    _Inout_ PRECT Rect)
{
    RECT Monitor;
    RECT Work;
    LONG Width;
    LONG Height;

    if (W32kGetMonitorRectsLocked(Rect, MONITOR_DEFAULTTONULL, &Monitor, &Work) ||
        !W32kGetMonitorRectsLocked(Rect, MONITOR_DEFAULTTONEAREST, &Monitor, &Work))
    {
        return FALSE;
    }
    ASSERT(Work.right > Work.left);
    ASSERT(Work.bottom > Work.top);
    Width = min(Rect->right - Rect->left, Work.right - Work.left);
    Height = min(Rect->bottom - Rect->top, Work.bottom - Work.top);
    Rect->left = max(Work.left, min(Rect->left, Work.right - Width));
    Rect->top = max(Work.top, min(Rect->top, Work.bottom - Height));
    Rect->right = Rect->left + Width;
    Rect->bottom = Rect->top + Height;
    return TRUE;
}

/* Moves a window by the distance its display moved, then onto a display when it is on none, and refits a maximized one */
VOID
W32kFollowDisplay(
    _Inout_ PW32K_WINDOW Window,
    _In_ POINT Distance)
{
    const UINT Flags = SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS;
    W32K_THREAD_LOCK Lock;
    RECT Rect;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsTopLevelPlacement(Window));

    W32kThreadLock(Window, &Lock);
    if (Distance.x != 0 || Distance.y != 0)
    {
        W32kOffsetRect(&Window->NormalRect, Distance.x, Distance.y);
        if (Window->Arrangement != 0)
            W32kOffsetRect(&Window->ArrangedRect, Distance.x, Distance.y);
        W32kUpdateWindowView(Window);
        if (!(Window->Style & WS_MINIMIZE))
        {
            W32kSetWindowPos(Window, NULL, Window->WindowRect.left + Distance.x, Window->WindowRect.top + Distance.y, 0, 0,
                             Flags | SWP_NOSIZE);
        }
    }
    if (W32kWindowAlive(Window) && (Window->Style & (WS_MAXIMIZE | WS_MINIMIZE)))
    {
        if (W32kPutRectOnDisplay(&Window->NormalRect))
            W32kUpdateWindowView(Window);
        if ((Window->Style & (WS_MAXIMIZE | WS_MINIMIZE)) == WS_MAXIMIZE)
            W32kRefitMaximizedWindow(Window, SWP_NOOWNERZORDER);
    }
    else if (W32kWindowAlive(Window))
    {
        Rect = Window->WindowRect;
        if (W32kPutRectOnDisplay(&Rect))
            W32kSetWindowPos(Window, NULL, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, Flags);
    }
    W32kThreadUnlock(&Lock);
}

VOID
W32kReturnToDisplay(
    _Inout_ PW32K_WINDOW Window)
{
    const UINT Flags = SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS;
    PW32K_DEPARTED_WINDOW Departed;
    W32K_THREAD_LOCK Lock;
    RECT Monitor;
    RECT Rect;
    ULONG Try;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Departed = W32kFindDepartedWindow(Window);
    if (Departed == NULL || !W32kFindDisplayRectLocked(Departed->Device, &Monitor))
        return;
    Rect = Departed->Normal;
    W32kOffsetRect(&Rect, Monitor.left, Monitor.top);
    W32kForgetDepartedWindow(Window);
    W32kThreadLock(Window, &Lock);
    if (Window->Style & (WS_MINIMIZE | WS_MAXIMIZE))
    {
        Window->NormalRect = Rect;
        W32kUpdateWindowView(Window);
        if (!(Window->Style & WS_MINIMIZE))
        {
            W32kSetWindowPos(Window, NULL, Monitor.left, Monitor.top, 0, 0, Flags | SWP_NOSIZE);
            if (W32kWindowAlive(Window) && (Window->Style & (WS_MAXIMIZE | WS_MINIMIZE)) == WS_MAXIMIZE)
                W32kRefitMaximizedWindow(Window, SWP_NOOWNERZORDER | SWP_NOCOPYBITS);
        }
    }
    else
    {
        /* A window that follows the scale of the display it enters changes its size on the first move */
        for (Try = 0; Try < 2 && W32kWindowAlive(Window) && !RtlEqualMemory(&Window->WindowRect, &Rect, sizeof(Rect)); Try++)
            W32kSetWindowPos(Window, NULL, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, Flags);
    }
    W32kThreadUnlock(&Lock);
}

/* The thread of the window does the work, so a display change does not wait for a thread that hangs */
static
VOID
W32kSendToDisplay(
    _Inout_ PW32K_WINDOW Window,
    _In_ BOOLEAN Return,
    _In_ POINT Distance)
{
    if (Window->Thread != W32kGetCurrentThread())
        W32kPostDisplayEvent(Window, Return, Distance);
    else if (Return)
        W32kReturnToDisplay(Window);
    else
        W32kFollowDisplay(Window, Distance);
}

static
VOID
W32kMoveWindowWithDisplay(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ const W32K_OLD_MONITORS *Old)
{
    const W32K_MONITOR_VIEW *View;
    POINT Distance = { 0, 0 };
    BOOLEAN Departed;
    BOOLEAN Leaves = FALSE;
    RECT Monitor;
    RECT Work;
    RECT Rect;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    Departed = W32kGetDepartedRect(Window, &Rect);
    if (!Departed)
        Rect = (Window->Style & WS_MINIMIZE) ? Window->NormalRect : Window->WindowRect;
    Index = Old == NULL ? W32K_NO_MONITOR : W32kPickMonitor(Old->Views, Old->Count, &Rect, 0);
    if (Index != W32K_NO_MONITOR && (Window->Style & WS_VISIBLE))
    {
        ASSERT(Index < Old->Count);
        View = &Old->Views[Index];
        if (W32kFindDisplayRectLocked(View->Device, &Monitor))
        {
            Distance.x = Monitor.left - View->Monitor.left;
            Distance.y = Monitor.top - View->Monitor.top;
            if ((Window->Style & WS_MINIMIZE) && (Distance.x != 0 || Distance.y != 0))
            {
                if (!Departed && W32kFindDepartedWindow(Window) == NULL)
                    W32kRememberDepartedRect(Window, View, &Window->NormalRect);
                return;
            }
        }
        else if ((Old->Unplugged & (1UL << Index)) && !Departed && !(Window->ExStyle & WS_EX_TOOLWINDOW) &&
                 !W32kIsShellWindow(Window) && W32kFindDepartedWindow(Window) == NULL)
        {
            Leaves = TRUE;
            W32kRememberDepartedRect(Window, View,
                                     (Window->Style & (WS_MINIMIZE | WS_MAXIMIZE)) ? &Window->NormalRect : &Window->WindowRect);
        }
    }
    if (Leaves || Distance.x != 0 || Distance.y != 0 || (Window->Style & (WS_MAXIMIZE | WS_MINIMIZE)) == WS_MAXIMIZE ||
        !W32kGetMonitorRectsLocked(&Rect, MONITOR_DEFAULTTONULL, &Monitor, &Work))
    {
        W32kSendToDisplay(Window, FALSE, Distance);
    }
}

static
VOID
W32kReturnDepartedWindows(
    _In_ PW32K_DESKTOP Desktop)
{
    static const POINT Nowhere = { 0, 0 };
    PW32K_DEPARTED_WINDOW Departed;
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;
    HWND *Handles;
    RECT Monitor;
    ULONG Count = 0;
    ULONG Found = 0;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = W32kDepartedWindows.Flink; Entry != &W32kDepartedWindows; Entry = Entry->Flink)
        Count++;
    if (Count == 0)
        return;
    Handles = ExAllocatePoolWithTag(PagedPool, Count * sizeof(*Handles), W32K_TAG_DEPARTED);
    if (Handles == NULL)
        return;
    for (Entry = W32kDepartedWindows.Flink; Entry != &W32kDepartedWindows; Entry = Entry->Flink)
    {
        Departed = CONTAINING_RECORD(Entry, W32K_DEPARTED_WINDOW, Link);
        Window = W32kValidateWindow(Departed->Window);
        if (Window == NULL || Window->Desktop != Desktop || Window->Thread == NULL || (Window->Style & WS_MINIMIZE) ||
            !W32kFindDisplayRectLocked(Departed->Device, &Monitor))
        {
            continue;
        }
        ASSERT(Found < Count);
        Handles[Found++] = Departed->Window;
    }
    /* A window of this thread moves at once and gives up the user lock */
    for (Index = 0; Index < Found; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        if (W32kWindowAlive(Window) && Window->Thread != NULL)
            W32kSendToDisplay(Window, TRUE, Nowhere);
    }
    ExFreePoolWithTag(Handles, W32K_TAG_DEPARTED);
}

/* Old: the displays before the change, or NULL when none of them moved, came or went */
VOID
W32kMoveWindowsWithDisplays(
    _In_ PW32K_DESKTOP Desktop,
    _In_opt_ const W32K_OLD_MONITORS *Old)
{
    W32K_POOL_LOCK HandlesLock;
    PW32K_WINDOW Window;
    HWND *Handles;
    RECT Monitor;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Desktop->FullState == NULL)
        return;
    for (Index = 0; Old != NULL && Desktop == W32kGetInputDesktop() && Index < Old->Count; Index++)
    {
        if ((Old->Unplugged & (1UL << Index)) && !W32kFindDisplayRectLocked(Old->Views[Index].Device, &Monitor))
            W32kForgetWindowsOfDisplay(Old->Views[Index].Device);
    }
    /* FIXME: the windows do not wait for the display to settle; a window of a monitor that went away is not minimized */
    Count = W32kSnapshotTopLevel(Desktop, &Handles, &HandlesLock);
    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        if (W32kWindowAlive(Window) && Window->Thread != NULL && W32kIsTopLevelPlacement(Window))
            W32kMoveWindowWithDisplay(Window, Old);
    }
    if (Handles != NULL)
        W32kFreeSnapshot(Handles, &HandlesLock);
    if (Old != NULL)
        W32kReturnDepartedWindows(Desktop);
}
