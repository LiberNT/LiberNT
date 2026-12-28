/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that windows owned by another thread's window join the input queues of both threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"OwnedWindowAttach"
#define WM_CALL WM_APP

typedef LRESULT (*PEER_ROUTINE)(HWND Window, HWND Other, DWORD Value);

typedef struct _PEER_CALL
{
    PEER_ROUTINE Routine;
    HWND Window;
    HWND Other;
    DWORD Value;
} PEER_CALL;

static HANDLE s_Ready;
static HWND s_Peer, s_Host;
static DWORD s_PeerId;

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_CALL)
    {
        PEER_CALL *Call = (PEER_CALL *)lParam;
        return Call->Routine(Call->Window, Call->Other, Call->Value);
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
PeerThread(PVOID Param)
{
    MSG Msg;

    s_Peer = CreateWindowW(CLASSNAME, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    SetEvent(s_Ready);
    while (s_Peer && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    return 0;
}

static LRESULT
Peer(PEER_ROUTINE Routine, HWND Window, HWND Other, DWORD Value)
{
    PEER_CALL Call = { Routine, Window, Other, Value };

    return SendMessageW(s_Peer, WM_CALL, 0, (LPARAM)&Call);
}

static LRESULT
Create(HWND Window, HWND Other, DWORD Style)
{
    return (LRESULT)CreateWindowW(CLASSNAME, NULL, Style, 10, 10, 50, 50, Other, NULL, NULL, NULL);
}

static LRESULT
Destroy(HWND Window, HWND Other, DWORD Value)
{
    return DestroyWindow(Window);
}

static LRESULT
SetOwner(HWND Window, HWND Other, DWORD Value)
{
    return SetWindowLongPtrW(Window, GWLP_HWNDPARENT, (LONG_PTR)Other);
}

static LRESULT
Quit(HWND Window, HWND Other, DWORD Value)
{
    DestroyWindow(s_Peer);
    PostQuitMessage(0);
    return TRUE;
}

static void
CheckAttached(BOOL Expected, PCSTR Step)
{
    GUITHREADINFO Info = { sizeof(Info) };
    BOOL Ret;

    SetActiveWindow(s_Host);
    ok(GetActiveWindow() == s_Host, "%s: active window %p\n", Step, GetActiveWindow());
    Ret = GetGUIThreadInfo(s_PeerId, &Info);
    ok(Ret, "%s: GetGUIThreadInfo failed, error %lu\n", Step, GetLastError());
    ok((Info.hwndActive == s_Host) == Expected, "%s: the other thread sees active window %p\n", Step, Info.hwndActive);
}

static void
CheckDetach(BOOL Expected, PCSTR Step)
{
    BOOL Ret = AttachThreadInput(s_PeerId, GetCurrentThreadId(), FALSE);

    ok(Ret == Expected, "%s: AttachThreadInput returned %d\n", Step, Ret);
}

static HWND
CheckCreate(HWND Owner, DWORD Style, PCSTR Step)
{
    HWND Window = (HWND)Peer(Create, NULL, Owner, Style);

    ok(Window != NULL, "%s: no window\n", Step);
    return Window;
}

static void
CheckDestroy(HWND Window, PCSTR Step)
{
    ok(Peer(Destroy, Window, NULL, 0) != 0, "%s: the window was not destroyed\n", Step);
}

START_TEST(OwnedWindowAttach)
{
    WNDCLASSW Class = { 0 };
    HWND HostChild, HostPopup, Child, First, Second;
    HANDLE Thread;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    s_Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, PeerThread, NULL, 0, &s_PeerId);
    if (!s_Ready || !Thread)
    {
        skip("no second thread\n");
        return;
    }
    WaitForSingleObject(s_Ready, INFINITE);

    s_Host = CreateWindowW(CLASSNAME, NULL, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 300, 300, NULL, NULL, NULL, NULL);
    HostChild = CreateWindowW(CLASSNAME, NULL, WS_CHILD | WS_VISIBLE, 0, 0, 100, 100, s_Host, NULL, NULL, NULL);
    HostPopup = CreateWindowW(CLASSNAME, NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(s_Peer && s_Host && HostChild && HostPopup, "windows %p %p %p %p\n", s_Peer, s_Host, HostChild, HostPopup);
    CheckAttached(FALSE, "start");

    First = CheckCreate(s_Host, WS_POPUP, "owned popup");
    CheckAttached(TRUE, "owned popup");
    Second = CheckCreate(s_Host, WS_POPUP, "two owned popups");
    CheckAttached(TRUE, "two owned popups");
    CheckDestroy(First, "one popup left");
    CheckAttached(TRUE, "one popup left");
    CheckDestroy(Second, "no popup left");
    CheckAttached(FALSE, "no popup left");

    First = CheckCreate(HostChild, WS_POPUP, "popup owned through a child");
    CheckAttached(TRUE, "popup owned through a child");
    CheckDestroy(First, "popup owned through a child destroyed");
    CheckAttached(FALSE, "popup owned through a child destroyed");

    First = CheckCreate(s_Host, WS_OVERLAPPED, "owned overlapped window");
    CheckAttached(TRUE, "owned overlapped window");
    CheckDestroy(First, "owned overlapped window destroyed");
    CheckAttached(FALSE, "owned overlapped window destroyed");

    Child = CheckCreate(s_Host, WS_CHILD, "child");
    CheckAttached(TRUE, "child");
    First = CheckCreate(s_Host, WS_POPUP, "child and popup");
    CheckAttached(TRUE, "child and popup");
    CheckDestroy(First, "child left");
    CheckAttached(TRUE, "child left");
    CheckDestroy(Child, "child destroyed");
    CheckAttached(FALSE, "child destroyed");

    First = CheckCreate(NULL, WS_POPUP, "popup without owner");
    CheckAttached(FALSE, "popup without owner");
    Peer(SetOwner, First, s_Host, 0);
    CheckAttached(TRUE, "owner set");
    Peer(SetOwner, First, HostPopup, 0);
    CheckAttached(TRUE, "owner changed");
    Peer(SetOwner, First, NULL, 0);
    CheckAttached(FALSE, "owner cleared");
    CheckDestroy(First, "popup without owner destroyed");
    CheckAttached(FALSE, "popup without owner destroyed");

    First = CheckCreate(s_Host, WS_POPUP, "owner to clear");
    CheckAttached(TRUE, "owner to clear");
    Peer(SetOwner, First, NULL, 0);
    CheckAttached(FALSE, "created owner cleared");
    CheckDestroy(First, "created owner cleared, destroyed");
    CheckAttached(FALSE, "created owner cleared, destroyed");

    ok(AttachThreadInput(s_PeerId, GetCurrentThreadId(), TRUE), "AttachThreadInput failed, error %lu\n", GetLastError());
    First = CheckCreate(s_Host, WS_POPUP, "attached by hand");
    CheckDestroy(First, "attached by hand");
    CheckAttached(TRUE, "attached by hand");
    First = CheckCreate(s_Host, WS_POPUP, "attached by hand and popup");
    CheckDetach(TRUE, "first detach");
    CheckAttached(TRUE, "first detach");
    CheckDetach(TRUE, "second detach");
    CheckAttached(FALSE, "second detach");
    CheckDetach(FALSE, "third detach");
    CheckDestroy(First, "detached popup destroyed");
    CheckAttached(FALSE, "detached popup destroyed");

    Peer(Quit, NULL, NULL, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(s_Ready);
    DestroyWindow(HostPopup);
    DestroyWindow(s_Host);
    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
}
