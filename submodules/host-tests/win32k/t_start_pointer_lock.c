/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program that starts to wait for input ends its start pointer with the exclusive lock held
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/simplecall.c"
#include <hostrt.h>

#undef EngGetTickCount32
#define EngGetTickCount32() Now
#define MESSAGE_QUEUE_INCREMENT 2

static DWORD Now = 1000;
PTHREADINFO gptiForeground;
PPROCESSINFO gppiList;
static DWORD gtimeStartCursorHide;
static UINT_PTR gtmridStartGlass;
static VOID CALLBACK IntStartGlassTimerProc(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime) { }

#include "start_pointer_queue.h"
#include "start_pointer_message.h"
#include "start_pointer_cursor.h"

typedef enum { Free, Shared, Exclusive } LOCK_STATE;

static PROCESSINFO Process, Other;
static THREADINFO Thread;
static CLIENTTHREADINFO Client;
static CLIENTINFO ClientInfo;
static USER_MESSAGE_QUEUE Queue;
static KEVENT QueueEvent, IdleEvent;
static LOCK_STATE Lock;
static ULONG Depth, SharedEntries, ExclusiveEntries, PointerChanges, PointerChangesUnlocked, Timers, EventsSet;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return &Process; }
PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return &Thread; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return Lock == Exclusive; }
BOOL FASTCALL UserIsEntered(VOID) { return Lock != Free; }

VOID FASTCALL UserEnterShared(VOID)
{
    HOST_CHECK_MSG(Lock == Free, "the shared lock was taken inside another one");
    Lock = Shared;
    Depth++;
    SharedEntries++;
}

VOID FASTCALL UserEnterExclusive(VOID)
{
    HOST_CHECK_MSG(Lock == Free, "the exclusive lock was taken inside another one");
    Lock = Exclusive;
    Depth++;
    ExclusiveEntries++;
}

VOID FASTCALL UserLeave(VOID)
{
    HOST_CHECK_MSG(Lock != Free, "a lock was released that nobody held");
    Lock = Free;
    Depth--;
}

VOID FASTCALL IntUpdateCursorImage(VOID)
{
    PointerChanges++;
    PointerChangesUnlocked += Lock != Exclusive;
}

UINT_PTR FASTCALL IntSetTimer(PWND Window, UINT_PTR IDEvent, UINT Elapse, TIMERPROC TimerFunc, INT Type)
{
    Timers++;
    HOST_CHECK_MSG(Lock == Exclusive, "the start timer was set without the exclusive lock");
    return 1;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    EventsSet += Event == &IdleEvent;
    return 0;
}

VOID NTAPI KeClearEvent(PRKEVENT Event) { }

static VOID Wait(DWORD Flags, DWORD OtherFlags, DWORD WakeBits, BOOLEAN Idle)
{
    BOOLEAN Starting = Idle && (Flags & W32PF_STARTGLASS) != 0;
    DWORD_PTR Result;

    Process.W32PF_flags = Flags;
    Other.W32PF_flags = OtherFlags;
    Process.StartCursorHideTime = Other.StartCursorHideTime = Now + 5000;
    gtimeStartCursorHide = Flags || OtherFlags ? Now + 5000 : 0;
    Client.fsWakeBits = Client.fsChangeBits = (WORD)WakeBits;
    Lock = Free;
    Depth = SharedEntries = ExclusiveEntries = PointerChanges = PointerChangesUnlocked = Timers = EventsSet = 0;

    Result = NtUserCallOneParam(QS_ALLINPUT, ONEPARAM_ROUTINE_GETINPUTEVENT);

    HOST_CHECK_MSG(Result == (DWORD_PTR)Thread.hEventQueueClient, "the wait got another event");
    HOST_CHECK_MSG(Lock == Free && Depth == 0, "the lock was not released");
    HOST_CHECK_MSG(PointerChangesUnlocked == 0, "the pointer changed without the exclusive lock");
    HOST_CHECK_MSG(PointerChanges == Starting, "the start pointer did not end with the first wait");
    HOST_CHECK_MSG(EventsSet == Idle, "WaitForInputIdle was not released");
    HOST_CHECK_MSG(Timers == (Starting && OtherFlags != 0), "the pointer of another starting program lost its timer");
    HOST_CHECK_MSG(Other.W32PF_flags == OtherFlags, "another program's start pointer ended");
    if (Idle)
        HOST_CHECK_MSG(!(Process.W32PF_flags & W32PF_STARTGLASS), "the program still counts as starting");
    if (!(Flags & W32PF_STARTGLASS))
        HOST_CHECK_MSG(SharedEntries == 1 && ExclusiveEntries == 0, "an ordinary wait locked everybody else out");
}

int main(void)
{
    Process.ppiNext = &Other;
    gppiList = &Process;
    Process.InputIdleEvent = &IdleEvent;
    Thread.ppi = &Process;
    Thread.MessageQueue = &Queue;
    Thread.pcti = &Client;
    Thread.pClientInfo = &ClientInfo;
    Thread.pEventQueueServer = &QueueEvent;
    Thread.hEventQueueClient = (HANDLE)0x44;

    Wait(0, 0, 0, TRUE);
    Wait(W32PF_STARTGLASS, 0, 0, TRUE);
    Wait(0, W32PF_STARTGLASS, 0, TRUE);
    Wait(W32PF_STARTGLASS, W32PF_STARTGLASS, 0, TRUE);
    Wait(0, 0, QS_KEY, FALSE);
    Wait(W32PF_STARTGLASS, 0, QS_KEY, FALSE);
    return HOST_CHECK_DONE();
}
