/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when a thread takes the input language that was chosen last
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"FocusInputLanguage"

typedef enum
{
    PeerRead,
    PeerActivate,
    PeerTakeFocus,
    PeerExit
} PEER_ACTION;

typedef struct
{
    UINT Message;
    HKL Layout;
} RECORD;

static HANDLE s_Command, s_Done;
static PEER_ACTION s_Action;
static HKL s_Layout;
static HWND s_MainWnd, s_PeerWnd;
static DWORD s_PeerTid;
static RECORD s_Records[8];
static UINT s_Count;

static LRESULT CALLBACK
WindowProc(HWND hwnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (hwnd == s_PeerWnd && s_Count < _countof(s_Records) &&
        (Message == WM_INPUTLANGCHANGE || Message == WM_SETFOCUS || (Message == WM_IME_SETCONTEXT && wParam)))
    {
        s_Records[s_Count].Message = Message;
        s_Records[s_Count].Layout = GetKeyboardLayout(0);
        s_Count++;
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

static BOOL
WaitAndReadMessages(HANDLE Object)
{
    DWORD Result;

    do
    {
        Result = MsgWaitForMultipleObjectsEx(1, &Object, 10000, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        ReadMessages();
    } while (Result == WAIT_OBJECT_0 + 1);
    return Result == WAIT_OBJECT_0;
}

static DWORD WINAPI
PeerThread(PVOID Param)
{
    s_PeerWnd = CreateTestWindow(300);
    ReadMessages();
    SetEvent(s_Done);
    while (WaitAndReadMessages(s_Command) && s_Action != PeerExit)
    {
        if (s_Action == PeerActivate)
            ActivateKeyboardLayout(s_Layout, 0);
        else if (s_Action == PeerTakeFocus)
            SetForegroundWindow(s_PeerWnd);
        else
            ReadMessages();
        SetEvent(s_Done);
    }
    DestroyWindow(s_PeerWnd);
    return 0;
}

static void
RunPeer(PEER_ACTION Action, HKL Layout)
{
    s_Action = Action;
    s_Layout = Layout;
    SetEvent(s_Command);
    ok(WaitAndReadMessages(s_Done), "the peer thread did not answer\n");
}

static BOOL
Prepare(HKL Layout)
{
    SetForegroundWindow(s_MainWnd);
    ReadMessages();
    RunPeer(PeerActivate, Layout);
    ActivateKeyboardLayout(Layout, 0);
    ReadMessages();
    RunPeer(PeerRead, NULL);
    if (GetForegroundWindow() != s_MainWnd || GetFocus() != s_MainWnd)
    {
        skip("the test window is not the foreground window with the keyboard focus\n");
        return FALSE;
    }
    ok(GetKeyboardLayout(0) == Layout, "the thread has %p, expected %p\n", GetKeyboardLayout(0), Layout);
    ok(GetKeyboardLayout(s_PeerTid) == Layout, "the peer thread has %p, expected %p\n", GetKeyboardLayout(s_PeerTid),
       Layout);
    return TRUE;
}

static DWORD WINAPI
LayoutThread(PVOID Param)
{
    *(HKL *)Param = GetKeyboardLayout(0);
    return 0;
}

static void
CheckNewThread(PCSTR Case, HKL Layout)
{
    HKL NewLayout = NULL;
    HANDLE Thread = CreateThread(NULL, 0, LayoutThread, &NewLayout, 0, NULL);

    ok(Thread != NULL, "%s: CreateThread failed with error %lu\n", Case, GetLastError());
    if (!Thread)
        return;
    ok(WaitAndReadMessages(Thread), "%s: the new thread did not end\n", Case);
    CloseHandle(Thread);
    ok(NewLayout == Layout, "%s: a new thread has %p, expected %p\n", Case, NewLayout, Layout);
}

static void
CheckPeerTakesFocus(HKL Layout)
{
    static const UINT Expected[] = { WM_INPUTLANGCHANGE, WM_IME_SETCONTEXT, WM_SETFOCUS };
    UINT i;

    s_Count = 0;
    RunPeer(PeerTakeFocus, NULL);
    RunPeer(PeerRead, NULL);
    ok(GetForegroundWindow() == s_PeerWnd, "the peer window is not the foreground window\n");
    ok(s_Count == _countof(Expected), "the peer window got %u messages\n", s_Count);
    for (i = 0; i < _countof(Expected); i++)
    {
        ok(i < s_Count && s_Records[i].Message == Expected[i], "message %u is 0x%x, expected 0x%x\n", i,
           i < s_Count ? s_Records[i].Message : 0, Expected[i]);
        ok(i < s_Count && s_Records[i].Layout == Layout, "the peer thread had %p with message %u, expected %p\n",
           i < s_Count ? s_Records[i].Layout : NULL, i, Layout);
    }
    ok(GetKeyboardLayout(s_PeerTid) == Layout, "the peer thread has %p, expected %p\n", GetKeyboardLayout(s_PeerTid),
       Layout);
}

static void
TestLayouts(HKL First, HKL Second)
{
    if (Prepare(First))
    {
        CheckNewThread("before a change", First);
        ActivateKeyboardLayout(Second, 0);
        CheckNewThread("activated by the focus thread", Second);
        CheckPeerTakesFocus(Second);
    }
    if (Prepare(First))
    {
        RunPeer(PeerActivate, Second);
        CheckNewThread("activated by the peer thread", Second);
    }
}

START_TEST(FocusInputLanguage)
{
    WNDCLASSW wc = { 0 };
    HKL OldLayout = GetKeyboardLayout(0);
    HKL English, Japanese;
    HANDLE Thread;

    English = LoadKeyboardLayoutW(L"00000409", KLF_NOTELLSHELL);
    Japanese = LoadKeyboardLayoutW(L"00000411", KLF_NOTELLSHELL);
    ok(English != NULL && Japanese != NULL && English != Japanese, "the layouts are %p and %p\n", English, Japanese);

    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed with error %lu\n", GetLastError());
    s_MainWnd = CreateTestWindow(50);
    ok(s_MainWnd != NULL, "CreateWindowW failed with error %lu\n", GetLastError());

    s_Command = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, PeerThread, NULL, 0, &s_PeerTid);
    ok(Thread != NULL, "CreateThread failed with error %lu\n", GetLastError());
    if (!Thread)
        return;
    ok(WaitAndReadMessages(s_Done), "the peer thread did not start\n");

    TestLayouts(English, Japanese);
    TestLayouts(Japanese, English);

    s_Action = PeerExit;
    SetEvent(s_Command);
    ok(WaitAndReadMessages(Thread), "the peer thread did not exit\n");
    CloseHandle(Thread);
    CloseHandle(s_Command);
    CloseHandle(s_Done);
    DestroyWindow(s_MainWnd);
    UnregisterClassW(CLASSNAME, wc.hInstance);
    ActivateKeyboardLayout(OldLayout, 0);
}
