/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the input language of a thread that shares the input queue of the focus window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <imm.h>

#define CLASSNAME L"AttachedInputLanguage"

typedef enum
{
    PeerPeek,
    PeerActivate,
    PeerExit
} PEER_ACTION;

typedef struct
{
    UINT Count;
    HKL Layout;
    DWORD SendFlags;
} LANGUAGE_CHANGES;

static HANDLE s_Command, s_Done;
static PEER_ACTION s_Action;
static HKL s_Layout;
static HWND s_FocusWnd, s_PeerWnd;
static DWORD s_FocusTid, s_PeerTid;
static LANGUAGE_CHANGES s_FocusChanges, s_PeerChanges;

static LRESULT CALLBACK
WindowProc(HWND hwnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_INPUTLANGCHANGE)
    {
        LANGUAGE_CHANGES *Changes = GetCurrentThreadId() == s_FocusTid ? &s_FocusChanges : &s_PeerChanges;

        Changes->Count++;
        Changes->Layout = (HKL)lParam;
        Changes->SendFlags = InSendMessageEx(NULL);
    }
    return DefWindowProcW(hwnd, Message, wParam, lParam);
}

static HWND
CreateTestWindow(int x)
{
    return CreateWindowW(CLASSNAME, CLASSNAME, WS_OVERLAPPEDWINDOW | WS_VISIBLE, x, 50, 200, 150, NULL, NULL,
                         GetModuleHandleW(NULL), NULL);
}

static void
ReadMessages(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static DWORD WINAPI
PeerThread(PVOID Param)
{
    s_PeerWnd = CreateTestWindow(300);
    ReadMessages();
    SetEvent(s_Done);
    for (;;)
    {
        WaitForSingleObject(s_Command, INFINITE);
        if (s_Action == PeerExit)
            break;
        if (s_Action == PeerActivate)
            ActivateKeyboardLayout(s_Layout, 0);
        else
            ReadMessages();
        SetEvent(s_Done);
    }
    DestroyWindow(s_PeerWnd);
    return 0;
}

static BOOL
WaitAndReadMessages(HANDLE Object)
{
    DWORD Result;

    do
    {
        Result = MsgWaitForMultipleObjects(1, &Object, FALSE, 10000, QS_ALLINPUT);
        ReadMessages();
    } while (Result == WAIT_OBJECT_0 + 1);
    return Result == WAIT_OBJECT_0;
}

static void
StartPeer(PEER_ACTION Action, HKL Layout)
{
    s_Action = Action;
    s_Layout = Layout;
    SetEvent(s_Command);
}

static void
RunPeer(PEER_ACTION Action, HKL Layout)
{
    StartPeer(Action, Layout);
    ok(WaitAndReadMessages(s_Done), "the peer thread did not answer\n");
}

static void
CheckLayouts(PCSTR Case, HKL Focus, HKL Peer)
{
    ok(GetKeyboardLayout(s_FocusTid) == Focus, "%s: the focus thread has %p, expected %p\n", Case,
       GetKeyboardLayout(s_FocusTid), Focus);
    ok(GetKeyboardLayout(s_PeerTid) == Peer, "%s: the peer thread has %p, expected %p\n", Case,
       GetKeyboardLayout(s_PeerTid), Peer);
}

static BOOL
Prepare(PCSTR Case, HKL Layout)
{
    SetForegroundWindow(s_FocusWnd);
    SetFocus(s_FocusWnd);
    ReadMessages();
    RunPeer(PeerActivate, Layout);
    ActivateKeyboardLayout(Layout, 0);
    ReadMessages();
    RunPeer(PeerPeek, NULL);
    ZeroMemory(&s_FocusChanges, sizeof(s_FocusChanges));
    ZeroMemory(&s_PeerChanges, sizeof(s_PeerChanges));
    if (GetForegroundWindow() != s_FocusWnd || GetFocus() != s_FocusWnd)
    {
        skip("%s: the test window is not the foreground window with the keyboard focus\n", Case);
        return FALSE;
    }
    CheckLayouts(Case, Layout, Layout);
    return TRUE;
}

static void
Attach(BOOL Attached)
{
    ok(AttachThreadInput(s_PeerTid, s_FocusTid, Attached), "AttachThreadInput failed with error %lu\n",
       GetLastError());
    if (Attached)
        SetFocus(s_FocusWnd);
    ReadMessages();
}

static void
CheckPeerReads(PCSTR Case, HKL Focus, HKL Peer)
{
    BOOL Blocked = FALSE;
    DWORD Result;

    ZeroMemory(&s_FocusChanges, sizeof(s_FocusChanges));
    StartPeer(PeerPeek, NULL);
    for (;;)
    {
        Result = MsgWaitForMultipleObjectsEx(1, &s_Done, 10000, QS_SENDMESSAGE, MWMO_INPUTAVAILABLE);
        if (Result != WAIT_OBJECT_0 + 1)
            break;
        ReadMessages();
        Blocked |= s_FocusChanges.Count != 0;
    }
    ok(Result == WAIT_OBJECT_0, "%s: the peer thread did not answer\n", Case);
    ok(!Blocked, "%s: the peer thread waits for the focus thread\n", Case);
    ReadMessages();
    CheckLayouts(Case, Focus, Peer);
    ok(s_FocusChanges.Count == 0, "%s: the focus window got %u language changes\n", Case, s_FocusChanges.Count);
    ok(s_PeerChanges.Count == 0, "%s: the peer window got %u language changes\n", Case, s_PeerChanges.Count);
}

static void
TestLayouts(HKL First, HKL Second)
{
    if (Prepare("activated before attaching", First))
    {
        ActivateKeyboardLayout(Second, 0);
        Attach(TRUE);
        CheckPeerReads("activated before attaching", Second, First);
        Attach(FALSE);
    }

    if (Prepare("activated by the focus thread", First))
    {
        Attach(TRUE);
        ActivateKeyboardLayout(Second, 0);
        ok(s_FocusChanges.Count == 1, "the focus window got %u language changes\n", s_FocusChanges.Count);
        ok(s_FocusChanges.Layout == Second, "the focus window was told %p\n", s_FocusChanges.Layout);
        CheckPeerReads("activated by the focus thread", Second, First);
        Attach(FALSE);
    }

    if (Prepare("activated by the peer thread", First))
    {
        Attach(TRUE);
        RunPeer(PeerActivate, Second);
        ok(s_FocusChanges.Count == 1, "the focus window got %u language changes\n", s_FocusChanges.Count);
        ok(s_FocusChanges.Layout == Second, "the focus window was told %p\n", s_FocusChanges.Layout);
        ok(s_FocusChanges.SendFlags == ISMEX_SEND, "the message was sent with 0x%lx\n", s_FocusChanges.SendFlags);
        ok(s_PeerChanges.Count == 0, "the peer window got %u language changes\n", s_PeerChanges.Count);
        CheckPeerReads("activated by the peer thread", First, Second);
        Attach(FALSE);
    }

    if (Prepare("activated without attaching", First))
    {
        RunPeer(PeerActivate, Second);
        CheckPeerReads("activated without attaching", First, Second);
    }
}

START_TEST(AttachedInputLanguage)
{
    WNDCLASSW wc = { 0 };
    HKL OldLayout = GetKeyboardLayout(0);
    HKL English, Japanese;
    HANDLE Thread;

    ok(ImmDisableIME(-1), "ImmDisableIME failed\n");
    English = LoadKeyboardLayoutW(L"00000409", KLF_NOTELLSHELL);
    Japanese = LoadKeyboardLayoutW(L"00000411", KLF_NOTELLSHELL);
    ok(English != NULL && Japanese != NULL && English != Japanese, "the layouts are %p and %p\n", English, Japanese);

    s_FocusTid = GetCurrentThreadId();
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed with error %lu\n", GetLastError());
    s_FocusWnd = CreateTestWindow(50);
    ok(s_FocusWnd != NULL, "CreateWindowW failed with error %lu\n", GetLastError());

    s_Command = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, PeerThread, NULL, 0, &s_PeerTid);
    ok(Thread != NULL, "CreateThread failed with error %lu\n", GetLastError());
    if (!Thread)
        return;
    ok(WaitAndReadMessages(s_Done), "the peer thread did not start\n");

    TestLayouts(English, Japanese);
    TestLayouts(Japanese, English);

    StartPeer(PeerExit, NULL);
    ok(WaitAndReadMessages(Thread), "the peer thread did not exit\n");
    CloseHandle(Thread);
    CloseHandle(s_Command);
    CloseHandle(s_Done);
    DestroyWindow(s_FocusWnd);
    UnregisterClassW(CLASSNAME, wc.hInstance);
    ActivateKeyboardLayout(OldLayout, 0);
}
