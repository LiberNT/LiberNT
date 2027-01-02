/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test a window that changes while the thread that was given the foreground has not run yet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"ForegroundPendingTest"
#define WM_CALL (WM_APP + 1)

typedef enum _CHANGE
{
    ChangeHide,
    ChangeDestroy,
    ChangeMinimize,
    ChangeRestore,
    ChangeCount
} CHANGE;

typedef struct _PEER
{
    HWND Window;
    HANDLE Thread;
    HANDLE Ready;
    HANDLE Block;
    HANDLE Blocked;
    HANDLE Activated;
    HWND Active;
    HWND Focus;
} PEER;

enum { CallBlock = 1, CallActivate, CallChange, CallReport };

static const char *ChangeNames[ChangeCount] = { "hide", "destroy", "minimize", "restore" };
static LONG s_MainActivated;
static HWND s_Main;

static void Pump(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static void PumpUntil(HANDLE Event)
{
    while (MsgWaitForMultipleObjects(1, &Event, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        Pump();
    Pump();
}

static LRESULT CALLBACK PendingProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PEER *Peer = (PEER *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (Message == WM_ACTIVATE && LOWORD(WParam) != WA_INACTIVE)
    {
        if (Peer != NULL)
            SetEvent(Peer->Activated);
        else if (Window == s_Main)
            InterlockedIncrement(&s_MainActivated);
    }
    if (Message == WM_CALL && Peer != NULL)
    {
        switch (WParam)
        {
            case CallBlock:
                SetEvent(Peer->Blocked);
                WaitForSingleObject(Peer->Block, INFINITE);
                return 0;
            case CallActivate:
                SetActiveWindow(Window);
                break;
            case CallChange:
                if (LParam == ChangeHide)
                    ShowWindow(Window, SW_HIDE);
                else if (LParam == ChangeMinimize)
                    ShowWindow(Window, SW_MINIMIZE);
                else if (LParam == ChangeRestore)
                    ShowWindow(Window, SW_RESTORE);
                else
                    DestroyWindow(Window);
                break;
            case CallReport:
                Pump();
                break;
        }
        Peer->Active = GetActiveWindow();
        Peer->Focus = GetFocus();
        if (WParam == CallReport)
            SetEvent(Peer->Ready);
        return 0;
    }
    if (Message == WM_DESTROY && Peer != NULL)
        PostQuitMessage(0);
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static HWND CreatePendingWindow(PCWSTR Name)
{
    return CreateWindowExW(0, CLASSNAME, Name, WS_POPUP, 100, 100, 100, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

static DWORD WINAPI PeerThread(LPVOID Parameter)
{
    PEER *Peer = Parameter;
    MSG Msg;

    Peer->Window = CreatePendingWindow(L"peer");
    SetWindowLongPtrW(Peer->Window, GWLP_USERDATA, (LONG_PTR)Peer);
    SetWindowPos(Peer->Window, HWND_BOTTOM, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
    SetEvent(Peer->Ready);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    return 0;
}

static void StartPeer(PEER *Peer)
{
    ZeroMemory(Peer, sizeof(*Peer));
    Peer->Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Peer->Block = CreateEventW(NULL, FALSE, FALSE, NULL);
    Peer->Blocked = CreateEventW(NULL, FALSE, FALSE, NULL);
    Peer->Activated = CreateEventW(NULL, FALSE, FALSE, NULL);
    Peer->Thread = CreateThread(NULL, 0, PeerThread, Peer, 0, NULL);
    ok(Peer->Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    WaitForSingleObject(Peer->Ready, INFINITE);
}

static void EndPeer(PEER *Peer)
{
    if (IsWindow(Peer->Window))
        PostMessageW(Peer->Window, WM_CLOSE, 0, 0);
    PumpUntil(Peer->Thread);
    CloseHandle(Peer->Thread);
    CloseHandle(Peer->Ready);
    CloseHandle(Peer->Block);
    CloseHandle(Peer->Blocked);
    CloseHandle(Peer->Activated);
}

static const char *ForegroundName(const PEER *Target, const PEER *Bystander)
{
    HWND Foreground = GetForegroundWindow();

    return Foreground == NULL ? "none" : Foreground == s_Main ? "main" : Foreground == Target->Window ? "target" :
           Foreground == Bystander->Window ? "bystander" : "other";
}

static void Test_Pending(CHANGE Change)
{
    PEER Target, Bystander;
    BOOL Pending;

    winetest_push_context("%s", ChangeNames[Change]);
    StartPeer(&Target);
    StartPeer(&Bystander);
    s_Main = CreatePendingWindow(L"main");
    ShowWindow(s_Main, SW_SHOW);
    ok(SetForegroundWindow(s_Main), "SetForegroundWindow failed\n");
    Pump();
    ok(GetForegroundWindow() == s_Main, "foreground %s\n", ForegroundName(&Target, &Bystander));

    /* The bystander has an active window of its own, above every other one, and not the foreground */
    SendMessageW(Bystander.Window, WM_CALL, CallActivate, 0);
    ok(Bystander.Active == Bystander.Window, "the bystander's active window is %p\n", Bystander.Active);
    if (GetForegroundWindow() != s_Main)
    {
        SetForegroundWindow(s_Main);
        Pump();
        SendMessageW(Bystander.Window, WM_CALL, CallActivate, 0);
    }
    SetWindowPos(Bystander.Window, HWND_TOP, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
    if (Change == ChangeRestore)
        SendMessageW(Bystander.Window, WM_CALL, CallChange, ChangeMinimize);
    ok(GetForegroundWindow() == s_Main, "foreground %s\n", ForegroundName(&Target, &Bystander));

    /* The target gets the foreground while its thread does not read its messages */
    PostMessageW(Target.Window, WM_CALL, CallBlock, 0);
    WaitForSingleObject(Target.Blocked, INFINITE);
    ResetEvent(Target.Activated);
    ok(SetForegroundWindow(Target.Window), "SetForegroundWindow failed\n");
    Pump();
    ok(GetActiveWindow() == NULL, "main's active window is %p\n", GetActiveWindow());
    ok(GetForegroundWindow() == NULL, "foreground %s while pending\n", ForegroundName(&Target, &Bystander));

    InterlockedExchange(&s_MainActivated, 0);
    SendMessageW(Bystander.Window, WM_CALL, CallChange, Change);
    Pump();
    if (Change == ChangeMinimize)
    {
        /* The window below the minimized one takes a foreground that no window has */
        ok(GetForegroundWindow() == s_Main, "foreground %s\n", ForegroundName(&Target, &Bystander));
        ok(GetActiveWindow() == s_Main, "main's active window is %p\n", GetActiveWindow());
        ok(s_MainActivated == 1, "main was activated %ld times\n", s_MainActivated);
    }
    else
    {
        if (Change == ChangeRestore)
            ok(GetForegroundWindow() == Bystander.Window, "foreground %s\n", ForegroundName(&Target, &Bystander));
        else
            ok(GetForegroundWindow() == NULL, "foreground %s while pending\n", ForegroundName(&Target, &Bystander));
        ok(GetActiveWindow() == NULL, "main's active window is %p\n", GetActiveWindow());
        ok(s_MainActivated == 0, "main was activated %ld times\n", s_MainActivated);
    }

    Pending = GetForegroundWindow() == NULL;
    SetEvent(Target.Block);
    if (Pending)
        PumpUntil(Target.Activated);
    PostMessageW(Target.Window, WM_CALL, CallReport, 0);
    PumpUntil(Target.Ready);
    if (Change == ChangeHide || Change == ChangeDestroy)
    {
        ok(Target.Active == Target.Window, "the target's active window is %p, expected %p\n", Target.Active, Target.Window);
        ok(Target.Focus == Target.Window, "the target's focus is %p, expected %p\n", Target.Focus, Target.Window);
        ok(GetForegroundWindow() == Target.Window, "foreground %s\n", ForegroundName(&Target, &Bystander));
        ok(GetActiveWindow() == NULL, "main's active window is %p\n", GetActiveWindow());
        ok(s_MainActivated == 0, "main was activated %ld times\n", s_MainActivated);
    }
    else
    {
        /* The foreground went elsewhere: the target does not take it back */
        ok(Target.Active == NULL, "the target's active window is %p\n", Target.Active);
        ok(Target.Focus == NULL, "the target's focus is %p\n", Target.Focus);
        ok(GetForegroundWindow() == (Change == ChangeMinimize ? s_Main : Bystander.Window), "foreground %s\n",
           ForegroundName(&Target, &Bystander));
    }

    EndPeer(&Bystander);
    EndPeer(&Target);
    DestroyWindow(s_Main);
    s_Main = NULL;
    Pump();
    winetest_pop_context();
}

START_TEST(ForegroundPending)
{
    WNDCLASSW Class = { 0 };
    ULONG Change;

    Class.lpfnWndProc = PendingProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    for (Change = 0; Change < ChangeCount; Change++)
        Test_Pending(Change);
    UnregisterClassW(CLASSNAME, Class.hInstance);
}
