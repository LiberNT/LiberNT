/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a queued WinEvent wakes a thread that waits for messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static ULONG EventCalls;
static HWND EventWindow;
static HANDLE IdleEvent, SetEventHandle;

static VOID CALLBACK
CountEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    ++EventCalls;
}

static VOID
DrainMessages(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static VOID
QueueEvent(VOID)
{
    DrainMessages();
    GetQueueStatus(QS_ALLINPUT);
    EventCalls = 0;
    NotifyWinEvent(EVENT_OBJECT_VALUECHANGE, EventWindow, OBJID_CLIENT, CHILDID_SELF);
}

static DWORD
WaitNow(const HANDLE *Handle, DWORD Mask, DWORD Flags)
{
    return MsgWaitForMultipleObjectsEx(Handle ? 1 : 0, Handle, 0, Mask, Flags);
}

static VOID
TestStatus(VOID)
{
    DWORD Status;

    QueueEvent();
    ok(EventCalls == 0, "the callback ran %lu times inside NotifyWinEvent\n", EventCalls);
    Status = GetQueueStatus(QS_ALLINPUT);
    ok(Status == MAKELONG(QS_SENDMESSAGE, QS_SENDMESSAGE), "status 0x%lx\n", Status);
    Status = GetQueueStatus(QS_ALLINPUT);
    ok(Status == MAKELONG(0, QS_SENDMESSAGE), "second status 0x%lx\n", Status);
    ok(WaitNow(NULL, QS_ALLINPUT, 0) == WAIT_TIMEOUT, "a wait for new input sees the old event\n");
    ok(WaitNow(NULL, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0, "a wait for any input misses the event\n");
    DrainMessages();
    ok(EventCalls == 1, "%lu calls\n", EventCalls);
    Status = GetQueueStatus(QS_ALLINPUT);
    ok(Status == 0, "status after the callback 0x%lx\n", Status);
}

static VOID
TestWaits(VOID)
{
    static const struct
    {
        PCSTR Name;
        const HANDLE *Handle;
        DWORD Mask;
        DWORD Flags;
        DWORD Before;
        DWORD After;
    } Cases[] =
    {
        { "available", NULL, QS_ALLINPUT, MWMO_INPUTAVAILABLE, WAIT_OBJECT_0, WAIT_TIMEOUT },
        { "new", NULL, QS_ALLINPUT, 0, WAIT_OBJECT_0, WAIT_TIMEOUT },
        { "keys", NULL, QS_KEY, MWMO_INPUTAVAILABLE, WAIT_TIMEOUT, WAIT_TIMEOUT },
        { "nothing", NULL, 0, MWMO_INPUTAVAILABLE, WAIT_TIMEOUT, WAIT_TIMEOUT },
        { "handle, available", &IdleEvent, QS_ALLINPUT, MWMO_INPUTAVAILABLE, WAIT_OBJECT_0 + 1, WAIT_TIMEOUT },
        { "handle, new", &IdleEvent, QS_ALLINPUT, 0, WAIT_OBJECT_0 + 1, WAIT_TIMEOUT },
        { "handle, nothing", &IdleEvent, 0, 0, WAIT_TIMEOUT, WAIT_TIMEOUT },
        { "all, handle not set", &IdleEvent, QS_ALLINPUT, MWMO_WAITALL, WAIT_TIMEOUT, WAIT_TIMEOUT },
        { "all, handle set", &SetEventHandle, QS_ALLINPUT, MWMO_WAITALL, WAIT_OBJECT_0, WAIT_TIMEOUT },
    };
    ULONG Index, Round;
    DWORD Result;
    MSG Message;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        QueueEvent();
        for (Round = 0; Round < 2; ++Round)
        {
            Result = WaitNow(Cases[Index].Handle, Cases[Index].Mask, Cases[Index].Flags);
            ok(Result == Cases[Index].Before, "%s: wait %lu returned 0x%lx\n", Cases[Index].Name, Round, Result);
            ok(EventCalls == 0, "%s: wait %lu ran the callback\n", Cases[Index].Name, Round);
        }
        ok(!PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE), "%s: message 0x%x\n", Cases[Index].Name, Message.message);
        ok(EventCalls == 1, "%s: %lu calls\n", Cases[Index].Name, EventCalls);
        Result = WaitNow(Cases[Index].Handle, Cases[Index].Mask, Cases[Index].Flags);
        ok(Result == Cases[Index].After, "%s: wait after the callback returned 0x%lx\n", Cases[Index].Name, Result);
    }
}

static VOID
TestFilters(HWND OtherWindow)
{
    const struct
    {
        PCSTR Name;
        HWND Window;
        UINT First;
        UINT Last;
        ULONG Calls;
    } Cases[] =
    {
        { "same window", EventWindow, 0, 0, 1 },
        { "other window", OtherWindow, 0, 0, 1 },
        { "message range", NULL, WM_USER, WM_USER, 1 },
        { "other window, message range", OtherWindow, WM_USER, WM_USER, 1 },
        { "thread messages", (HWND)-1, 0, 0, 0 },
    };
    ULONG Index;
    DWORD Result;
    MSG Message;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        QueueEvent();
        ok(!PeekMessageW(&Message, Cases[Index].Window, Cases[Index].First, Cases[Index].Last, PM_REMOVE),
           "%s: message 0x%x\n", Cases[Index].Name, Message.message);
        ok(EventCalls == Cases[Index].Calls, "%s: %lu calls\n", Cases[Index].Name, EventCalls);
        Result = WaitNow(NULL, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        ok(Result == WAIT_TIMEOUT, "%s: the wait returned 0x%lx\n", Cases[Index].Name, Result);
        DrainMessages();
        ok(EventCalls == 1, "%s: %lu calls at the end\n", Cases[Index].Name, EventCalls);
    }
}

static HWND
CreateHiddenWindow(VOID)
{
    return CreateWindowExW(0, L"STATIC", NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

START_TEST(WaitWinEvent)
{
    HWINEVENTHOOK Hook;
    HWND OtherWindow;

    EventWindow = CreateHiddenWindow();
    OtherWindow = CreateHiddenWindow();
    IdleEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    SetEventHandle = CreateEventW(NULL, TRUE, TRUE, NULL);
    Hook = SetWinEventHook(EVENT_OBJECT_VALUECHANGE, EVENT_OBJECT_VALUECHANGE, NULL, CountEvent,
                           GetCurrentProcessId(), GetCurrentThreadId(), WINEVENT_OUTOFCONTEXT);
    ok(EventWindow && OtherWindow && IdleEvent && SetEventHandle && Hook, "setup failed with %lu\n", GetLastError());
    if (EventWindow && OtherWindow && IdleEvent && SetEventHandle && Hook)
    {
        TestStatus();
        TestWaits();
        TestFilters(OtherWindow);
    }

    if (Hook)
        UnhookWinEvent(Hook);
    if (SetEventHandle)
        CloseHandle(SetEventHandle);
    if (IdleEvent)
        CloseHandle(IdleEvent);
    if (OtherWindow)
        DestroyWindow(OtherWindow);
    if (EventWindow)
        DestroyWindow(EventWindow);
}
