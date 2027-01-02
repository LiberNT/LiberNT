/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the input language changes in a process without IME
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <winreg.h>
#include <imm.h>
#include <strsafe.h>

#define CLASSNAME L"DisabledImeInputLanguage"

typedef enum
{
    PeerRead,
    PeerActivate,
    PeerTakeFocus,
    PeerExit
} PEER_ACTION;

typedef enum
{
    FaultNone,
    FaultCommandEvent,
    FaultPeerExit,
    FaultLayoutJoin
} PEER_FAULT;

static HANDLE s_Command, s_Done, s_Changed, s_KeyUp, s_Peer;
static PEER_FAULT s_Fault;
static BOOL s_Stopped, s_ThreadLost;
static PEER_ACTION s_Action;
static HKL s_Layout, s_LastLayout;
static HWND s_MainWnd, s_PeerWnd;
static DWORD s_PeerTid;
static UINT s_MainChanges, s_PeerChanges;

static LRESULT CALLBACK
WindowProc(HWND hwnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_INPUTLANGCHANGE)
    {
        if (hwnd == s_PeerWnd)
            s_PeerChanges++;
        else
            s_MainChanges++;
        s_LastLayout = (HKL)lParam;
        if (hwnd == s_MainWnd)
            SetEvent(s_Changed);
    }
    if (Message == WM_KEYUP && wParam == VK_F24)
        SetEvent(s_KeyUp);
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
WaitAndReadMessages(HANDLE Object, DWORD Timeout)
{
    DWORD Result;

    do
    {
        Result = MsgWaitForMultipleObjectsEx(1, &Object, Timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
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
    while (WaitAndReadMessages(s_Command, INFINITE) && s_Action != PeerExit && s_Fault != FaultPeerExit)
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

static BOOL
WaitForAnswer(void)
{
    HANDLE Objects[] = { s_Done, s_Peer };
    DWORD Result;

    do
    {
        Result = MsgWaitForMultipleObjectsEx(_countof(Objects), Objects, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        ReadMessages();
    } while (Result == WAIT_OBJECT_0 + _countof(Objects));
    return Result == WAIT_OBJECT_0;
}

// After a command without an answer, or a failed join, all other commands fail at once.
static BOOL
RunPeer(PEER_ACTION Action, HKL Layout)
{
    if (s_Stopped)
        return FALSE;
    s_Action = Action;
    s_Layout = Layout;
    s_Stopped = !SetEvent(s_Command) || !WaitForAnswer();
    ok(s_Stopped == (s_Fault == FaultPeerExit), "fault %d: the peer thread %s\n", s_Fault,
       s_Stopped ? "did not answer" : "answered");
    return !s_Stopped;
}

static BOOL
StartPeer(PEER_FAULT Fault)
{
    s_Fault = Fault;
    s_Stopped = FALSE;
    s_Command = Fault == FaultCommandEvent ? NULL : CreateEventW(NULL, FALSE, FALSE, NULL);
    s_Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!s_Command || !s_Done)
        return FALSE;
    s_Peer = CreateThread(NULL, 0, PeerThread, NULL, 0, &s_PeerTid);
    return s_Peer && WaitForAnswer();
}

static BOOL
StopPeer(void)
{
    BOOL Joined;

    if (s_Peer)
    {
        s_Action = PeerExit;
        SetEvent(s_Command);
        Joined = WaitAndReadMessages(s_Peer, INFINITE);
        ok(Joined, "fault %d: the wait for the peer thread failed\n", s_Fault);
        if (!Joined)
            return FALSE;
        CloseHandle(s_Peer);
        s_Peer = NULL;
    }
    if (s_Command)
        CloseHandle(s_Command);
    if (s_Done)
        CloseHandle(s_Done);
    return TRUE;
}

static DWORD WINAPI
LayoutThread(PVOID Param)
{
    *(HKL *)Param = GetKeyboardLayout(0);
    return 0;
}

static void
Check(PCSTR Case, HKL Main, HKL Peer, HKL New, UINT MainChanges)
{
    static HKL NewLayout;
    HANDLE Thread;
    BOOL Joined;

    ReadMessages();
    if (!RunPeer(PeerRead, NULL))
        return;
    NewLayout = NULL;
    Thread = CreateThread(NULL, 0, LayoutThread, &NewLayout, 0, NULL);
    ok(Thread != NULL, "%s: CreateThread failed with error %lu\n", Case, GetLastError());
    if (!Thread)
        return;
    Joined = WaitAndReadMessages(Thread, INFINITE);
    ok(Joined, "%s: the wait for the new thread failed\n", Case);
    if (Joined)
        CloseHandle(Thread);
    else
        s_ThreadLost = TRUE;
    if (!Joined || s_Fault == FaultLayoutJoin)
    {
        s_Stopped = TRUE;
        return;
    }
    ok(NewLayout == New, "%s: a new thread has %p, expected %p\n", Case, NewLayout, New);
    ok(GetKeyboardLayout(0) == Main, "%s: the thread has %p, expected %p\n", Case, GetKeyboardLayout(0), Main);
    ok(GetKeyboardLayout(s_PeerTid) == Peer, "%s: the peer thread has %p, expected %p\n", Case,
       GetKeyboardLayout(s_PeerTid), Peer);
    ok(s_MainChanges == MainChanges, "%s: the window got %u WM_INPUTLANGCHANGE, expected %u\n", Case, s_MainChanges,
       MainChanges);
    ok(s_PeerChanges == 0, "%s: the peer window got %u WM_INPUTLANGCHANGE\n", Case, s_PeerChanges);
}

static BOOL
TestPeerFaults(void)
{
    BOOL Started = StartPeer(FaultCommandEvent);

    ok(!Started && !s_Peer, "the peer thread started without the command event\n");
    if (!StopPeer())
        return FALSE;

    Started = StartPeer(FaultPeerExit);
    ok(Started, "the peer thread did not start\n");
    if (Started)
    {
        RunPeer(PeerRead, NULL);
        ok(!RunPeer(PeerRead, NULL), "a peer thread that ended took a command\n");
    }
    if (!StopPeer())
        return FALSE;

    Started = StartPeer(FaultLayoutJoin);
    ok(Started, "the peer thread did not start\n");
    if (Started)
    {
        Check("failed join", NULL, NULL, NULL, 0);
        ok(!RunPeer(PeerRead, NULL), "the test went on after a failed join\n");
    }
    return StopPeer() && !s_ThreadLost;
}

static BOOL
Prepare(PCSTR Case, HKL Layout, HKL Other)
{
    SetForegroundWindow(s_MainWnd);
    ReadMessages();
    if (!RunPeer(PeerActivate, Layout))
        return FALSE;
    ActivateKeyboardLayout(Other, 0);
    ActivateKeyboardLayout(Layout, 0);
    ReadMessages();
    if (!RunPeer(PeerRead, NULL))
        return FALSE;
    if (GetForegroundWindow() != s_MainWnd || GetFocus() != s_MainWnd)
    {
        skip("%s: the test window is not the foreground window with the keyboard focus\n", Case);
        return FALSE;
    }
    s_MainChanges = s_PeerChanges = 0;
    return TRUE;
}

static void
SendKeys(const WORD *Keys, UINT Count)
{
    INPUT Input[8];
    UINT i;

    ZeroMemory(Input, sizeof(Input));
    for (i = 0; i < 2 * Count; i++)
    {
        WORD Key = Keys[i < Count ? i : 2 * Count - 1 - i];

        Input[i].type = INPUT_KEYBOARD;
        Input[i].ki.wVk = Key;
        Input[i].ki.wScan = (WORD)MapVirtualKeyW(Key, MAPVK_VK_TO_VSC);
        Input[i].ki.dwFlags = (i < Count ? 0 : KEYEVENTF_KEYUP) | (Key == VK_LWIN ? KEYEVENTF_EXTENDEDKEY : 0);
    }
    if (SendInput(2 * Count, Input, sizeof(Input[0])) != 2 * Count)
        ok(FALSE, "SendInput failed with error %lu\n", GetLastError());
}

// The shell of Windows 11 may select the language that is active already, so the keys can need a second press.
static BOOL
PressWinSpace(void)
{
    static const WORD WinSpace[] = { VK_LWIN, VK_SPACE };
    UINT i;

    for (i = 0; i < 2; i++)
    {
        ResetEvent(s_Changed);
        SendKeys(WinSpace, _countof(WinSpace));
        if (WaitAndReadMessages(s_Changed, 5000))
            return TRUE;
    }
    return FALSE;
}

static void
ControlProcess(HWND Parent, HKL English, HKL Japanese)
{
    BOOL Changed;

    SetForegroundWindow(s_MainWnd);
    ActivateKeyboardLayout(Japanese, 0);
    ActivateKeyboardLayout(English, 0);
    ReadMessages();
    Changed = PressWinSpace();
    SetForegroundWindow(Parent);
    DestroyWindow(s_MainWnd);
    ExitProcess(Changed ? 1 : 0);
}

static DWORD
RunChild(PCWSTR Action)
{
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD ExitCode = 0;

    GetModuleFileNameW(NULL, Path, _countof(Path));
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%ls\" DisabledImeInputLanguage %ls %Iu", Path,
                     Action, (SIZE_T)s_MainWnd);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessW failed with error %lu\n", GetLastError());
        return 0;
    }
    ok(WaitAndReadMessages(Process.hProcess, INFINITE), "the wait for the %ls process failed\n", Action);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return ExitCode;
}

static BOOL
IsLoaded(HKL Layout)
{
    HKL Layouts[64];
    int i, Count = GetKeyboardLayoutList(_countof(Layouts), Layouts);

    for (i = 0; i < Count; i++)
    {
        if (Layouts[i] == Layout)
            return TRUE;
    }
    return FALSE;
}

static HKL
LoadLayout(PCWSTR Name, BOOL *Added)
{
    int Count = GetKeyboardLayoutList(0, NULL);
    HKL Layout = LoadKeyboardLayoutW(Name, KLF_NOTELLSHELL);

    *Added = GetKeyboardLayoutList(0, NULL) > Count;
    return Layout;
}

// A new process gets the layout that was activated last in the foreground. Activating the current one changes nothing.
static void
RestoreLayout(HKL Layout, HKL Other)
{
    SetForegroundWindow(s_MainWnd);
    ok(GetForegroundWindow() == s_MainWnd, "the test window is not the foreground window\n");
    ActivateKeyboardLayout(Other, 0);
    ok(ActivateKeyboardLayout(Layout, 0) != NULL, "restoring %p failed with error %lu\n", Layout, GetLastError());
    ok(GetKeyboardLayout(0) == Layout, "the thread has %p, expected %p\n", GetKeyboardLayout(0), Layout);
}

static void
UnloadLayout(HKL Layout)
{
    ok(UnloadKeyboardLayout(Layout), "unloading %p failed with error %lu\n", Layout, GetLastError());
    ok(!IsLoaded(Layout), "%p is still loaded\n", Layout);
}

static void
TestLayouts(HKL First, HKL Second)
{
    if (Prepare("focus", First, Second))
    {
        ActivateKeyboardLayout(Second, 0);
        Check("ActivateKeyboardLayout", Second, First, Second, 1);
        if (RunPeer(PeerTakeFocus, NULL))
        {
            ok(GetForegroundWindow() == s_PeerWnd, "the peer window is not the foreground window\n");
            Check("focus", Second, First, Second, 1);
        }
    }
    if (Prepare("KLF_SETFORPROCESS", First, Second))
    {
        ActivateKeyboardLayout(Second, KLF_SETFORPROCESS);
        Check("KLF_SETFORPROCESS", Second, Second, First, 0);
    }
    if (Prepare("WM_INPUTLANGCHANGEREQUEST", First, Second))
    {
        SendMessageW(s_MainWnd, WM_INPUTLANGCHANGEREQUEST, 0, (LPARAM)Second);
        Check("WM_INPUTLANGCHANGEREQUEST", Second, Second, First, 0);
    }
}

static BOOL
IsPreloaded(HKL Layout)
{
    WCHAR Name[16], Value[KL_NAMELENGTH];
    DWORD i, NameLength, Size;
    BOOL Found = FALSE;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Keyboard Layout\\Preload", 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    for (i = 0; !Found; i++)
    {
        NameLength = _countof(Name);
        Size = sizeof(Value);
        if (RegEnumValueW(Key, i, Name, &NameLength, NULL, NULL, (BYTE *)Value, &Size) != ERROR_SUCCESS)
            break;
        Value[_countof(Value) - 1] = UNICODE_NULL;
        Found = LOWORD(wcstoul(Value, NULL, 16)) == LOWORD(Layout);
    }
    RegCloseKey(Key);
    return Found;
}

static void
TestKeys(HKL First, HKL Second)
{
    static const WORD AltShift[] = { VK_LMENU, VK_LSHIFT }, Marker[] = { VK_F24 };

    if (GetKeyboardLayoutList(0, NULL) != 2 || !IsPreloaded(First) || !IsPreloaded(Second))
    {
        skip("the keys need English and Japanese, and nothing else, in the language list of the user\n");
        return;
    }
    // The first process after a change of the language list may not see the keys work at all.
    if (RunChild(L"control") != 1 && RunChild(L"control") != 1)
    {
        skip("Win+Space does not work with the IME on either\n");
        return;
    }
    if (Prepare("Alt+Shift", First, Second))
    {
        ResetEvent(s_KeyUp);
        SendKeys(AltShift, _countof(AltShift));
        SendKeys(Marker, _countof(Marker));
        ok(WaitAndReadMessages(s_KeyUp, 10000), "the window did not get the last key\n");
        Check("Alt+Shift", First, First, First, 0);
        s_MainChanges = 0;
        ok(PressWinSpace(), "Win+Space did not change the input language\n");
        ok(s_LastLayout == Second, "Win+Space changed to %p, expected %p\n", s_LastLayout, Second);
        Check("Win+Space", Second, First, Second, 1);
    }
}

START_TEST(DisabledImeInputLanguage)
{
    WNDCLASSW wc = { 0 };
    HKL OldLayout = GetKeyboardLayout(0);
    HKL English, Japanese;
    BOOL Started, EnglishAdded, JapaneseAdded;
    DWORD NewProcessLayout = 0, Layout;
    char **Arguments;
    BOOL Control = winetest_get_mainargs(&Arguments) >= 4;

    if (Control && !strcmp(Arguments[2], "layout"))
        ExitProcess((DWORD)(ULONG_PTR)OldLayout);
    if (!Control)
        NewProcessLayout = RunChild(L"layout");
    if (!Control)
        ok(ImmDisableIME((DWORD)-1), "ImmDisableIME failed with error %lu\n", GetLastError());
    English = LoadLayout(L"00000409", &EnglishAdded);
    Japanese = LoadLayout(L"00000411", &JapaneseAdded);
    ok(English != NULL && Japanese != NULL && English != Japanese, "the layouts are %p and %p\n", English, Japanese);

    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed with error %lu\n", GetLastError());
    s_Changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_KeyUp = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(s_Changed && s_KeyUp, "CreateEventW failed with error %lu\n", GetLastError());
    if (!s_Changed || !s_KeyUp)
        return;
    s_MainWnd = CreateTestWindow(50);
    ok(s_MainWnd != NULL, "CreateWindowW failed with error %lu\n", GetLastError());
    if (!s_MainWnd)
        return;
    if (Control)
        ControlProcess((HWND)(SIZE_T)strtoul(Arguments[3], NULL, 10), English, Japanese);

    if (!TestPeerFaults())
        return;
    Started = StartPeer(FaultNone);
    ok(Started, "the peer thread did not start, error %lu\n", GetLastError());
    if (Started)
    {
        TestLayouts(English, Japanese);
        TestLayouts(Japanese, English);
        TestKeys(English, Japanese);
    }
    if (!StopPeer())
        return;

    CloseHandle(s_Changed);
    CloseHandle(s_KeyUp);
    RestoreLayout(OldLayout, OldLayout == English ? Japanese : English);
    DestroyWindow(s_MainWnd);
    if (EnglishAdded)
        UnloadLayout(English);
    if (JapaneseAdded)
        UnloadLayout(Japanese);
    Layout = RunChild(L"layout");
    ok(Layout == NewProcessLayout, "a new process has layout %#lx, expected %#lx\n", Layout, NewProcessLayout);
    UnregisterClassW(CLASSNAME, wc.hInstance);
}
