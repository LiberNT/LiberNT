/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the WinEvents of a window that only changes its place in the order
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define ORDER_ONLY (SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE)

static ULONG EventCalls;
static HWND EventWindow, OtherWindow;
static LONG EventObject, EventChild;
static DWORD EventThread;
static HANDLE ReadyEvent;

static VOID CALLBACK
CountEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    ++EventCalls;
    EventWindow = Window;
    EventObject = Object;
    EventChild = Child;
    EventThread = Thread;
}

static VOID
DrainMessages(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static VOID
CheckEvents(PCSTR Name, HWND Parent, ULONG Expected)
{
    DrainMessages();
    ok(EventCalls == Expected, "%s: %lu events, expected %lu\n", Name, EventCalls, Expected);
    if (EventCalls)
    {
        ok(EventWindow == Parent, "%s: window %p, expected %p\n", Name, EventWindow, Parent);
        ok(EventObject == OBJID_CLIENT && EventChild == CHILDID_SELF, "%s: object %ld, child %ld\n", Name, EventObject,
           EventChild);
        ok(EventThread == GetCurrentThreadId(), "%s: thread 0x%lx\n", Name, EventThread);
    }
    EventCalls = 0;
}

static VOID
Reorder(PCSTR Name, HWND Window, HWND After, UINT Flags, HWND Parent, ULONG Expected)
{
    ok(SetWindowPos(Window, After, 0, 0, 0, 0, ORDER_ONLY | Flags), "%s: SetWindowPos failed with %lu\n", Name,
       GetLastError());
    CheckEvents(Name, Parent, Expected);
}

static HWND
CreateTestWindow(DWORD Style, HWND Parent)
{
    HWND Window = CreateWindowExW(WS_EX_NOACTIVATE, L"Static", L"WindowOrderEvents", Style | WS_VISIBLE, 0, 0, 20, 20, Parent,
                                  NULL, NULL, NULL);

    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    return Window;
}

static DWORD WINAPI
OtherThread(PVOID Parameter)
{
    MSG Message;

    OtherWindow = CreateTestWindow(WS_POPUP, NULL);
    SetEvent(ReadyEvent);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    DestroyWindow(OtherWindow);
    return 0;
}

static VOID
TestTopLevel(HWND Desktop)
{
    HWND First = CreateTestWindow(WS_POPUP, NULL), Second = CreateTestWindow(WS_POPUP, NULL);

    SetWindowPos(Second, First, 0, 0, 0, 0, ORDER_ONLY);
    DrainMessages();
    EventCalls = 0;
    Reorder("already behind", Second, First, 0, Desktop, 0);
    Reorder("behind the other", First, Second, 0, Desktop, 1);
    Reorder("topmost", First, HWND_TOPMOST, 0, Desktop, 1);
    Reorder("topmost again", First, HWND_TOPMOST, 0, Desktop, 0);
    Reorder("not topmost", First, HWND_NOTOPMOST, 0, Desktop, 1);
    Reorder("bottom", First, HWND_BOTTOM, 0, Desktop, 1);
    Reorder("bottom again", First, HWND_BOTTOM, 0, Desktop, 0);
    Reorder("no order", First, Second, SWP_NOZORDER, Desktop, 0);
    Reorder("new frame", First, NULL, SWP_NOZORDER | SWP_FRAMECHANGED, Desktop, 0);
    Reorder("without the message", First, Second, SWP_NOSENDCHANGING, Desktop, 1);
    ok(SetWindowPos(First, NULL, 30, 30, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE), "SetWindowPos failed\n");
    CheckEvents("moved", Desktop, 0);
    ok(SetWindowPos(First, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE), "SetWindowPos failed\n");
    CheckEvents("moved to the bottom", Desktop, 1);
    ShowWindow(First, SW_HIDE);
    CheckEvents("hidden", Desktop, 0);
    Reorder("while hidden", First, Second, 0, Desktop, 1);
    DestroyWindow(First);
    CheckEvents("destroyed", Desktop, 0);
    DestroyWindow(Second);
}

static VOID
TestTopmostEnd(HWND Desktop)
{
    HWND Window = CreateTestWindow(WS_POPUP, NULL), Last;

    SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0, ORDER_ONLY);
    for (Last = GetWindow(Window, GW_HWNDLAST); Last && !(GetWindowLongW(Last, GWL_EXSTYLE) & WS_EX_TOPMOST);
         Last = GetWindow(Last, GW_HWNDPREV))
        ;
    if (Last && Last != Window)
        SetWindowPos(Window, Last, 0, 0, 0, 0, ORDER_ONLY);
    DrainMessages();
    EventCalls = 0;
    Reorder("last topmost window to not topmost", Window, HWND_NOTOPMOST, 0, Desktop, 1);
    DestroyWindow(Window);
}

static VOID
TestSeveral(HWND Desktop)
{
    HWND Owner = CreateTestWindow(WS_POPUP, NULL), Between = CreateTestWindow(WS_POPUP, NULL), Owned[8];
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Owned); ++Index)
        Owned[Index] = CreateTestWindow(WS_POPUP, Owner);
    DrainMessages();
    EventCalls = 0;
    Reorder("owner of eight topmost", Owner, HWND_TOPMOST, 0, Desktop, 1);
    Reorder("owner of eight not topmost", Owner, HWND_NOTOPMOST, 0, Desktop, 1);
    Reorder("owner of eight to the bottom", Owner, HWND_BOTTOM, 0, Desktop, 1);
    Reorder("owned window behind another", Owned[7], Owned[0], 0, Desktop, 1);
    for (Index = 0; Index < ARRAYSIZE(Owned); ++Index)
        DestroyWindow(Owned[Index]);
    DestroyWindow(Between);
    DestroyWindow(Owner);
}

static VOID
TestDeferred(HWND Desktop)
{
    static const UINT Order[] = {2, 0, 3, 1};
    HWND Window[4], Next;
    HDWP Defer;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Window); ++Index)
        Window[Index] = CreateTestWindow(WS_POPUP, NULL);
    for (Index = 1; Index < ARRAYSIZE(Window); ++Index)
        SetWindowPos(Window[Index], Window[Index - 1], 0, 0, 0, 0, ORDER_ONLY);
    DrainMessages();
    EventCalls = 0;
    Defer = BeginDeferWindowPos(2);
    Defer = DeferWindowPos(Defer, Window[0], Window[2], 0, 0, 0, 0, ORDER_ONLY);
    Defer = DeferWindowPos(Defer, Window[1], Window[3], 0, 0, 0, 0, ORDER_ONLY);
    ok(EndDeferWindowPos(Defer), "EndDeferWindowPos failed with %lu\n", GetLastError());
    for (Next = Window[2], Index = 1; (Next = GetWindow(Next, GW_HWNDNEXT)) != NULL;)
    {
        if (Next == Window[0] || Next == Window[1] || Next == Window[2] || Next == Window[3])
        {
            ok(Index < ARRAYSIZE(Order) && Next == Window[Order[Index]], "wrong window at place %u\n", Index);
            ++Index;
        }
    }
    ok(Index == ARRAYSIZE(Order), "%u windows in order\n", Index);
    CheckEvents("two windows together", Desktop, 1);
    Defer = BeginDeferWindowPos(2);
    Defer = DeferWindowPos(Defer, Window[0], Window[2], 0, 0, 0, 0, ORDER_ONLY);
    Defer = DeferWindowPos(Defer, Window[1], Window[3], 0, 0, 0, 0, ORDER_ONLY);
    ok(EndDeferWindowPos(Defer), "EndDeferWindowPos failed with %lu\n", GetLastError());
    CheckEvents("two windows that stay", Desktop, 0);
    for (Index = 0; Index < ARRAYSIZE(Window); ++Index)
        DestroyWindow(Window[Index]);
}

static VOID
TestChildren(HWND Parent)
{
    HWND First = CreateTestWindow(WS_CHILD, Parent), Second = CreateTestWindow(WS_CHILD, Parent);

    SetWindowPos(Second, First, 0, 0, 0, 0, ORDER_ONLY);
    DrainMessages();
    EventCalls = 0;
    Reorder("child already behind", Second, First, 0, Parent, 0);
    Reorder("child behind the other", First, Second, 0, Parent, 1);
    Reorder("child to the top", First, HWND_TOP, 0, Parent, 1);
    Reorder("child to the top again", First, HWND_TOP, 0, Parent, 0);
    DestroyWindow(First);
    DestroyWindow(Second);
}

START_TEST(WindowOrderEvents)
{
    HWND Desktop = GetDesktopWindow(), Parent, Window;
    HWINEVENTHOOK Hook;
    HANDLE Thread;
    DWORD ThreadId;

    Hook = SetWinEventHook(EVENT_OBJECT_REORDER, EVENT_OBJECT_REORDER, NULL, CountEvent, GetCurrentProcessId(),
                           GetCurrentThreadId(), WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    ReadyEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    TestTopLevel(Desktop);
    TestTopmostEnd(Desktop);
    TestSeveral(Desktop);
    TestDeferred(Desktop);
    Parent = CreateTestWindow(WS_POPUP, NULL);
    TestChildren(Parent);
    Window = CreateTestWindow(WS_POPUP, HWND_MESSAGE);
    TestChildren(GetAncestor(Window, GA_PARENT));
    DestroyWindow(Window);

    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    WaitForSingleObject(ReadyEvent, INFINITE);
    Window = CreateTestWindow(WS_POPUP, NULL);
    SetWindowPos(OtherWindow, Window, 0, 0, 0, 0, ORDER_ONLY);
    DrainMessages();
    EventCalls = 0;
    Reorder("window of another thread", OtherWindow, HWND_BOTTOM, 0, Desktop, 1);
    TestChildren(OtherWindow);
    PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(ReadyEvent);
    DestroyWindow(Window);
    DestroyWindow(Parent);
    UnhookWinEvent(Hook);
}
