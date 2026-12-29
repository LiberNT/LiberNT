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
/* FIXME: a module that unloads with a hook still installed leaves the hook pointing into unloaded code; nothing pins the module */
/* FIXME: a hook that an exited thread left installed is not unhooked when its entry is reclaimed, because Windows' handling of it at thread exit is not verified */
/* FIXME: when every entry is in use, LntSkipButtonPress returns without taking the press out of the queue */
#define LNT_SKIP_ENTRIES 16

typedef struct LNT_SKIP_ENTRY
{
    DWORD Thread;
    ULONGLONG Created;
    BOOL Busy;
    HHOOK Hook;
    HWND Target;
    UINT Release;
} LNT_SKIP_ENTRY;

static SRWLOCK LntSkipLock = SRWLOCK_INIT;
static LNT_SKIP_ENTRY LntSkipEntries[LNT_SKIP_ENTRIES];

/* Caller holds LntSkipLock */
static inline VOID
LntSkipRelease(LNT_SKIP_ENTRY *Entry)
{
    Entry->Thread = 0;
    Entry->Created = 0;
    Entry->Busy = FALSE;
    Entry->Hook = NULL;
    Entry->Target = NULL;
    Entry->Release = 0;
}

static inline BOOL
LntSkipAlive(DWORD Thread)
{
    HANDLE Handle = OpenThread(SYNCHRONIZE, FALSE, Thread);
    BOOL Alive;

    if (!Handle)
        return GetLastError() != ERROR_INVALID_PARAMETER;
    Alive = WaitForSingleObject(Handle, 0) != WAIT_OBJECT_0;
    CloseHandle(Handle);
    return Alive;
}

static inline ULONGLONG
LntSkipCreated(VOID)
{
    FILETIME Created, Exited, Kernel, User;

    if (!GetThreadTimes(GetCurrentThread(), &Created, &Exited, &Kernel, &User))
        return 0;
    return ((ULONGLONG)Created.dwHighDateTime << 32) | Created.dwLowDateTime;
}

/* Caller holds LntSkipLock. Finds this thread's entry, or with Claim takes a free one or one an earlier thread left. */
static inline LNT_SKIP_ENTRY *
LntSkipFind(BOOL Claim)
{
    DWORD Thread = GetCurrentThreadId();
    ULONGLONG Created = LntSkipCreated();
    LNT_SKIP_ENTRY *Free = NULL;
    UINT i;

    for (i = 0; i < LNT_SKIP_ENTRIES; i++)
    {
        if (LntSkipEntries[i].Thread == Thread && LntSkipEntries[i].Created == Created)
            return &LntSkipEntries[i];
    }
    if (!Claim)
        return NULL;
    for (i = 0; i < LNT_SKIP_ENTRIES && !Free; i++)
    {
        if (!LntSkipEntries[i].Thread || LntSkipEntries[i].Thread == Thread || !LntSkipAlive(LntSkipEntries[i].Thread))
            Free = &LntSkipEntries[i];
    }
    if (!Free)
        return NULL;
    LntSkipRelease(Free);
    Free->Thread = Thread;
    Free->Created = Created;
    return Free;
}

static inline BOOL
LntSkipPending(VOID)
{
    LNT_SKIP_ENTRY *Entry;
    BOOL Pending;

    AcquireSRWLockExclusive(&LntSkipLock);
    Entry = LntSkipFind(FALSE);
    Pending = Entry && Entry->Hook;
    ReleaseSRWLockExclusive(&LntSkipLock);
    return Pending;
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
    LNT_SKIP_ENTRY *Entry;
    HHOOK Hook = NULL;
    HWND Target = NULL;
    UINT Release = 0;
    MSG *Msg = (MSG *)Param;
    BOOL Done = FALSE;
    LRESULT Result;

    AcquireSRWLockExclusive(&LntSkipLock);
    Entry = LntSkipFind(FALSE);
    if (Entry)
    {
        Hook = Entry->Hook;
        Target = Entry->Target;
        Release = Entry->Release;
    }
    ReleaseSRWLockExclusive(&LntSkipLock);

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
    if (Done && Hook)
    {
        BOOL Removed = FALSE;

        AcquireSRWLockExclusive(&LntSkipLock);
        Entry = LntSkipFind(FALSE);
        if (Entry && Entry->Hook == Hook)
        {
            Entry->Hook = NULL;
            Removed = TRUE;
            if (!Entry->Busy)
                LntSkipRelease(Entry);
        }
        ReleaseSRWLockExclusive(&LntSkipLock);
        if (Removed)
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
    LNT_SKIP_ENTRY *Entry;
    UINT i, j;
    MSG Msg;

    AcquireSRWLockExclusive(&LntSkipLock);
    Entry = LntSkipFind(TRUE);
    if (Entry)
        Entry->Busy = TRUE;
    ReleaseSRWLockExclusive(&LntSkipLock);
    if (!Entry)
        return;
    for (i = 0; i < ARRAYSIZE(Presses); i++)
    {
        UINT Release = 0;
        HWND Target = NULL;
        HHOOK Old, Hook;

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
        AcquireSRWLockExclusive(&LntSkipLock);
        Old = Entry->Hook;
        Entry->Hook = NULL;
        ReleaseSRWLockExclusive(&LntSkipLock);
        if (Old)
            UnhookWindowsHookEx(Old);
        Hook = SetWindowsHookExW(WH_GETMESSAGE, LntSkipReleaseHook, NULL, GetCurrentThreadId());
        AcquireSRWLockExclusive(&LntSkipLock);
        Entry->Target = Target;
        Entry->Release = Release;
        Entry->Hook = Hook;
        ReleaseSRWLockExclusive(&LntSkipLock);
        break;
    }
    AcquireSRWLockExclusive(&LntSkipLock);
    Entry->Busy = FALSE;
    if (!Entry->Hook)
        LntSkipRelease(Entry);
    ReleaseSRWLockExclusive(&LntSkipLock);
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
