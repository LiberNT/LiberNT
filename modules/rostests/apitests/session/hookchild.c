/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Block inside a message hook or an activation message, or outside one, so the test can end the thread there
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <windows.h>
#include <winternl.h>
#include <imm32_undoc.h>

static HANDLE Reached, Seen;
static DWORD BlockThread;
static UINT BlockMessage;
static WPARAM BlockState;
static BOOL BlockForever;

static LRESULT CALLBACK
BlockingHook(int Code, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(Code);
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    SetEvent(Reached);
    Sleep(INFINITE);
    return 0;
}

static LRESULT CALLBACK
ReturningHook(int Code, WPARAM wParam, LPARAM lParam)
{
    SetEvent(Reached);
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static LRESULT CALLBACK
KeyboardHook(int Code, WPARAM wParam, LPARAM lParam)
{
    SetEvent(Seen);
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static LRESULT CALLBACK
FocusProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    WPARAM State = Message == WM_ACTIVATE ? LOWORD(wParam) : wParam;

    if (BlockMessage && Message == BlockMessage && State == BlockState && GetCurrentThreadId() == BlockThread)
    {
        BlockMessage = 0;
        SetEvent(Reached);
        if (BlockForever)
            Sleep(INFINITE);
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
CreateFocusWindow(VOID)
{
    HWND Window = CreateWindowW(L"SessionFocusExit", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL,
                                NULL, NULL);

    if (Window)
        SetForegroundWindow(Window);
    return Window;
}

static VOID
Pump(DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    MSG Message;

    do
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
    } while (GetTickCount() - Start < Milliseconds);
}

static DWORD WINAPI
ForegroundThread(PVOID Parameter)
{
    MSG Message;

    UNREFERENCED_PARAMETER(Parameter);
    if (!CreateFocusWindow())
        return 1;
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return 0;
}

static int
RunFocus(PCWSTR Mode)
{
    WNDCLASSW Class = { 0 };
    HWND Window;
    HANDLE Thread;
    DWORD Start;

    Class.lpfnWndProc = FocusProc;
    Class.lpszClassName = L"SessionFocusExit";
    if (!RegisterClassW(&Class))
        return 5;
    BlockThread = GetCurrentThreadId();
    BlockForever = wcscmp(Mode, L"deactivate-return") != 0;
    if (!wcscmp(Mode, L"activate-app"))
    {
        BlockMessage = WM_ACTIVATEAPP;
        BlockState = TRUE;
        if (!CreateFocusWindow())
            return 6;
        Pump(INFINITE);
    }
    Window = CreateFocusWindow();
    if (!Window)
        return 6;
    for (Start = GetTickCount(); GetForegroundWindow() != Window; )
    {
        if (GetTickCount() - Start > 5000)
            return 7;
        Pump(50);
    }
    BlockMessage = !wcscmp(Mode, L"deactivate") ? WM_ACTIVATE : WM_ACTIVATEAPP;
    BlockState = !wcscmp(Mode, L"deactivate") ? WA_INACTIVE : FALSE;
    Thread = CreateThread(NULL, 0, ForegroundThread, NULL, 0, NULL);
    if (!Thread)
        return 8;
    Pump(10000);
    return BlockMessage ? 9 : 0;
}

static BOOL
PumpUntil(HANDLE Event, DWORD Milliseconds)
{
    DWORD Start = GetTickCount(), Wait;
    MSG Message;

    for (;;)
    {
        Wait = MsgWaitForMultipleObjects(1, &Event, FALSE, 50, QS_ALLINPUT);
        if (Wait == WAIT_OBJECT_0)
            return TRUE;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        if (GetTickCount() - Start >= Milliseconds)
            return FALSE;
    }
}

static HWND CaseA, CaseA2, CaseB, CaseC;
static DWORD CaseThreadA;
static HANDLE CaseReady, CaseGo, CaseDone;
static LONG CaseArmed, CaseCount, CaseAttach;

static HWND
CreateCaseWindow(PCWSTR Class, BOOL Visible)
{
    return CreateWindowW(Class, L"", WS_OVERLAPPEDWINDOW | (Visible ? WS_VISIBLE : 0), 0, 0, 100, 100, NULL, NULL,
                         NULL, NULL);
}

static LRESULT CALLBACK
NestedProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Window == CaseA && Message == WM_ACTIVATEAPP && wParam)
    {
        if (InterlockedCompareExchange(&CaseArmed, 2, 1) == 1)
        {
            SetEvent(Reached);
            SetEvent(CaseGo);
            PumpUntil(CaseDone, 10000);
            SetActiveWindow(CaseA2);
            CaseArmed = 3;
            return 0;
        }
    }
    if ((Window == CaseA || Window == CaseA2) && Message == WM_ACTIVATEAPP && wParam && CaseArmed == 2)
        CaseCount++;
    if ((Window == CaseA || Window == CaseA2) && Message == WM_ACTIVATEAPP && wParam && CaseArmed == 4)
        CaseAttach++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
NestedThread(PVOID Parameter)
{
    MSG Message;

    UNREFERENCED_PARAMETER(Parameter);
    PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    if (!AttachThreadInput(GetCurrentThreadId(), CaseThreadA, TRUE))
        return 1;
    CaseB = CreateCaseWindow(L"SessionFocusCase", TRUE);
    if (!CaseB)
        return 2;
    SetActiveWindow(CaseB);
    SetEvent(CaseReady);
    if (PumpUntil(CaseGo, 30000))
        SetActiveWindow(CaseB);
    SetEvent(CaseDone);
    if (PumpUntil(CaseReady, 60000))
    {
        SetActiveWindow(CaseB);
        SetEvent(CaseDone);
    }
    PumpUntil(CaseGo, INFINITE);
    return 0;
}

static int
RunNested(VOID)
{
    HANDLE Thread;

    CaseThreadA = GetCurrentThreadId();
    CaseA = CreateCaseWindow(L"SessionFocusCase", TRUE);
    CaseA2 = CreateCaseWindow(L"SessionFocusCase", TRUE);
    if (!CaseA || !CaseA2)
        return 6;
    SetForegroundWindow(CaseA);
    Pump(500);
    Thread = CreateThread(NULL, 0, NestedThread, NULL, 0, NULL);
    if (!Thread || !PumpUntil(CaseReady, 10000))
        return 8;
    ResetEvent(CaseReady);
    Pump(500);
    if (GetActiveWindow() != CaseB)
        return 10;
    CaseArmed = 1;
    SetActiveWindow(CaseA);
    if (CaseArmed != 3)
        return 9;
    if (CaseCount)
        return 11;
    ResetEvent(CaseGo);
    ResetEvent(CaseDone);
    SetEvent(CaseReady);
    if (!PumpUntil(CaseDone, 10000) || GetActiveWindow() != CaseB)
        return 18;
    CaseArmed = 4;
    CaseAttach = 0;
    SetActiveWindow(CaseA);
    Pump(500);
    return CaseAttach == 2 && GetActiveWindow() == CaseA ? 0 : 19;
}

static HWND CaseFocus, CaseActive;

static LRESULT CALLBACK
AttachProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Window == CaseA && Message == WM_ACTIVATEAPP && !wParam && InterlockedCompareExchange(&CaseArmed, 2, 1) == 1)
    {
        CaseAttach = AttachThreadInput(GetCurrentThreadId(), GetWindowThreadProcessId(CaseC, NULL), TRUE);
        SetEvent(Reached);
    }
    if (Window == CaseA && Message == WM_KILLFOCUS && CaseArmed == 2)
        CaseCount++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
AttachFocusThread(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    CaseC = CreateCaseWindow(L"SessionFocusAttach", TRUE);
    if (!CaseC)
        return 1;
    SetForegroundWindow(CaseC);
    SetEvent(CaseReady);
    if (PumpUntil(CaseGo, 60000))
    {
        CaseFocus = GetFocus();
        CaseActive = GetActiveWindow();
        SetEvent(CaseDone);
    }
    PumpUntil(CaseReady, INFINITE);
    return 0;
}

static int
RunAttachChange(VOID)
{
    HANDLE Thread;
    DWORD Start;

    Thread = CreateThread(NULL, 0, AttachFocusThread, NULL, 0, NULL);
    if (!Thread || !PumpUntil(CaseReady, 10000))
        return 8;
    ResetEvent(CaseReady);
    Pump(500);
    CaseA = CreateCaseWindow(L"SessionFocusAttach", TRUE);
    if (!CaseA)
        return 6;
    SetForegroundWindow(CaseA);
    for (Start = GetTickCount(); GetForegroundWindow() != CaseA || GetFocus() != CaseA; Pump(50))
    {
        if (GetTickCount() - Start > 5000)
            return 7;
    }
    Pump(500);
    CaseArmed = 1;
    Thread = CreateThread(NULL, 0, ForegroundThread, NULL, 0, NULL);
    if (!Thread)
        return 8;
    for (Start = GetTickCount(); CaseArmed == 1; Pump(50))
    {
        if (GetTickCount() - Start > 10000)
            return 9;
    }
    if (!CaseAttach)
        return 13;
    Pump(2000);
    SetEvent(CaseGo);
    if (!PumpUntil(CaseDone, 10000))
        return 14;
    if (CaseCount)
        return 15;
    if (!IsWindow(CaseA) || GetWindowThreadProcessId(CaseA, NULL) != GetCurrentThreadId() || !IsWindow(CaseC) ||
        CaseFocus != CaseA || GetFocus() != CaseFocus || GetActiveWindow() != CaseActive)
        return 16;
    return 0;
}

static LRESULT CALLBACK
TargetProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ACTIVATEAPP && !wParam && GetCurrentThreadId() == CaseThreadA &&
        InterlockedCompareExchange(&CaseArmed, 2, 1) == 1)
    {
        SetEvent(CaseDone);
        Sleep(INFINITE);
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
TargetThreadA(PVOID Parameter)
{
    MSG Message;

    UNREFERENCED_PARAMETER(Parameter);
    CaseA = CreateCaseWindow(L"SessionFocusTarget", TRUE);
    CaseA2 = CreateCaseWindow(L"SessionFocusTarget", TRUE);
    if (!CaseA || !CaseA2)
        return 1;
    SetForegroundWindow(CaseA);
    SetEvent(CaseReady);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
    {
        if (Message.message == WM_APP)
        {
            SetActiveWindow(CaseA);
            SetEvent(CaseDone);
            continue;
        }
        DispatchMessageW(&Message);
    }
    return 0;
}

static DWORD WINAPI
TargetThreadB(PVOID Parameter)
{
    MSG Message;
    LONG Result;

    UNREFERENCED_PARAMETER(Parameter);
    PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    if (!AttachThreadInput(GetCurrentThreadId(), CaseThreadA, TRUE))
        return 1;
    CaseB = CreateCaseWindow(L"SessionFocusTarget", TRUE);
    if (!CaseB)
        return 2;
    SetEvent(CaseReady);
    if (!PumpUntil(CaseGo, 30000))
        return 3;
    SetActiveWindow(CaseB);
    Result = 20;
    if (!IsWindow(CaseA) && !IsWindow(CaseA2) && GetActiveWindow() == CaseB)
    {
        HWND After = CreateCaseWindow(L"SessionFocusTarget", TRUE);

        Result = 21;
        if (After && SetActiveWindow(After) && GetActiveWindow() == After && GetFocus() == After)
            Result = 1;
    }
    InterlockedExchange(&CaseCount, Result);
    PumpUntil(CaseReady, INFINITE);
    return 0;
}

static DWORD WINAPI
TargetControl(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    if (!CreateCaseWindow(L"SessionFocusTarget", FALSE))
        return 1;
    SetEvent(CaseReady);
    Sleep(INFINITE);
    return 0;
}

static LONG
EndedThreadReferences(HANDLE Thread)
{
    PUBLIC_OBJECT_BASIC_INFORMATION Basic;
    ULONG Length;

    WaitForSingleObject(Thread, 10000);
    Sleep(2000);
    if (!NT_SUCCESS(NtQueryObject(Thread, ObjectBasicInformation, &Basic, sizeof(Basic), &Length)) ||
        Basic.HandleCount != 1)
        return -1;
    return (LONG)Basic.PointerCount;
}

static int
RunTargetExit(VOID)
{
    HANDLE ThreadA, ThreadB, Control;
    DWORD Start;
    LONG ControlReferences;

    Control = CreateThread(NULL, 0, TargetControl, NULL, 0, NULL);
    if (!Control || WaitForSingleObject(CaseReady, 10000) != WAIT_OBJECT_0)
        return 8;
    ResetEvent(CaseReady);
    TerminateThread(Control, 0);
    ControlReferences = EndedThreadReferences(Control);
    ThreadA = CreateThread(NULL, 0, TargetThreadA, NULL, 0, &CaseThreadA);
    if (!ThreadA || WaitForSingleObject(CaseReady, 10000) != WAIT_OBJECT_0)
        return 8;
    ResetEvent(CaseReady);
    Sleep(500);
    ThreadB = CreateThread(NULL, 0, TargetThreadB, NULL, 0, NULL);
    if (!ThreadB || WaitForSingleObject(CaseReady, 10000) != WAIT_OBJECT_0)
        return 8;
    ResetEvent(CaseReady);
    Sleep(500);
    PostThreadMessageW(CaseThreadA, WM_APP, 0, 0);
    if (WaitForSingleObject(CaseDone, 10000) != WAIT_OBJECT_0)
        return 10;
    Sleep(500);
    ResetEvent(CaseDone);
    CaseArmed = 1;
    SetEvent(CaseGo);
    if (WaitForSingleObject(CaseDone, 10000) != WAIT_OBJECT_0)
        return 9;
    SetEvent(Reached);
    TerminateThread(ThreadA, 0);
    for (Start = GetTickCount(); !CaseCount; Sleep(50))
    {
        if (GetTickCount() - Start > 10000)
            return 17;
    }
    if (CaseCount != 1)
        return CaseCount;
    if (ControlReferences < 0 || EndedThreadReferences(ThreadA) != ControlReferences)
        return 22;
    return 0;
}

static int
RunFocusCase(PCWSTR Mode)
{
    WNDCLASSW Class = { 0 };

    CaseReady = CreateEventW(NULL, TRUE, FALSE, NULL);
    CaseGo = CreateEventW(NULL, TRUE, FALSE, NULL);
    CaseDone = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!CaseReady || !CaseGo || !CaseDone)
        return 5;
    Class.lpfnWndProc = !wcscmp(Mode, L"nested") ? NestedProc : !wcscmp(Mode, L"attach-change") ? AttachProc : TargetProc;
    Class.lpszClassName = !wcscmp(Mode, L"nested") ? L"SessionFocusCase" :
                          !wcscmp(Mode, L"attach-change") ? L"SessionFocusAttach" : L"SessionFocusTarget";
    if (!RegisterClassW(&Class))
        return 5;
    if (!wcscmp(Mode, L"nested"))
        return RunNested();
    if (!wcscmp(Mode, L"attach-change"))
    {
        WNDCLASSW Focus = { 0 };

        Focus.lpfnWndProc = FocusProc;
        Focus.lpszClassName = L"SessionFocusExit";
        if (!RegisterClassW(&Focus))
            return 5;
        return RunAttachChange();
    }
    return RunTargetExit();
}

static HKL LayoutBase, LayoutNew, LayoutNested;
static HWND KeyWindowA, KeyWindowB;
static DWORD KeyThreadB;
static HANDLE KeyThreadHandleB, KeyBlocked;
static LONG KeyArmed, KeyChanges, KeyImeSeen;
static HKL KeyChangedTo;
static PCWSTR KeyMode;

static LRESULT CALLBACK
KeyboardProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_INPUTLANGCHANGE && Window == KeyWindowA && (HKL)lParam == LayoutNew)
    {
        KeyChanges++;
        KeyChangedTo = (HKL)lParam;
        if (!wcscmp(KeyMode, L"kbd-caller-exit") && InterlockedCompareExchange(&KeyArmed, 2, 1) == 1)
        {
            SetEvent(Reached);
            Sleep(INFINITE);
        }
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL
IsImeWindow(HWND Window)
{
    WCHAR Name[8];

    return GetClassNameW(Window, Name, ARRAYSIZE(Name)) && !lstrcmpiW(Name, L"IME");
}

static LRESULT CALLBACK
KeyboardSendHook(int Code, WPARAM wParam, LPARAM lParam)
{
    CWPSTRUCT *Sent = (CWPSTRUCT *)lParam;

    if (Code == HC_ACTION && Sent->message == WM_IME_SYSTEM && Sent->wParam == IMS_ACTIVATELAYOUT &&
        (HKL)Sent->lParam == LayoutNew && IsImeWindow(Sent->hwnd))
    {
        InterlockedIncrement(&KeyImeSeen);
        if ((!wcscmp(KeyMode, L"kbd-process-caller-exit") || !wcscmp(KeyMode, L"kbd-target-exit")) &&
            InterlockedCompareExchange(&KeyArmed, 2, 1) == 1)
        {
            if (!wcscmp(KeyMode, L"kbd-process-caller-exit"))
            {
                SetEvent(Reached);
                Sleep(INFINITE);
            }
            if (!wcscmp(KeyMode, L"kbd-target-exit"))
            {
                SetEvent(KeyBlocked);
                Sleep(INFINITE);
            }
        }
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static LRESULT CALLBACK
KeyboardReturnHook(int Code, WPARAM wParam, LPARAM lParam)
{
    CWPRETSTRUCT *Sent = (CWPRETSTRUCT *)lParam;

    if (Code == HC_ACTION && Sent->message == WM_IME_SYSTEM && Sent->wParam == IMS_ACTIVATELAYOUT &&
        (HKL)Sent->lParam == LayoutNew && IsImeWindow(Sent->hwnd) && InterlockedCompareExchange(&KeyArmed, 2, 1) == 1)
    {
        ActivateKeyboardLayout(LayoutNested, 0);
        SetEvent(KeyBlocked);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static DWORD WINAPI
KeyboardThreadB(PVOID Parameter)
{
    MSG Message;

    UNREFERENCED_PARAMETER(Parameter);
    if (!SetWindowsHookExW(WH_CALLWNDPROC, KeyboardSendHook, NULL, GetCurrentThreadId()) ||
        !SetWindowsHookExW(WH_CALLWNDPROCRET, KeyboardReturnHook, NULL, GetCurrentThreadId()))
        return 1;
    KeyWindowB = CreateWindowW(L"SessionKeyboard", L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    if (!KeyWindowB)
        return 2;
    SetEvent(KeyBlocked);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return 0;
}

static DWORD WINAPI
KeyboardKiller(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    if (WaitForSingleObject(KeyBlocked, 30000) == WAIT_OBJECT_0)
        TerminateThread(KeyThreadHandleB, 0);
    return 0;
}

static int
RunKeyboard(PCWSTR Mode)
{
    WNDCLASSW Class = { 0 };
    HKL Layouts[4], LayoutB;
    DWORD Start, Index;

    KeyMode = Mode;
    Class.lpfnWndProc = KeyboardProc;
    Class.lpszClassName = L"SessionKeyboard";
    if (!RegisterClassW(&Class))
        return 5;
    KeyWindowA = CreateWindowW(L"SessionKeyboard", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL, NULL,
                               NULL);
    if (!KeyWindowA)
        return 6;
    SetForegroundWindow(KeyWindowA);
    SetFocus(KeyWindowA);
    Pump(200);
    Layouts[0] = LoadKeyboardLayoutW(L"00000409", KLF_NOTELLSHELL);
    Layouts[1] = LoadKeyboardLayoutW(L"00000407", KLF_NOTELLSHELL);
    Layouts[2] = LoadKeyboardLayoutW(L"0000040c", KLF_NOTELLSHELL);
    Layouts[3] = LoadKeyboardLayoutW(L"00000410", KLF_NOTELLSHELL);
    Pump(200);
    KeyBlocked = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!KeyBlocked)
        return 5;
    KeyThreadHandleB = CreateThread(NULL, 0, KeyboardThreadB, NULL, 0, &KeyThreadB);
    if (!KeyThreadHandleB || WaitForSingleObject(KeyBlocked, 10000) != WAIT_OBJECT_0)
        return 8;
    LayoutBase = GetKeyboardLayout(0);
    LayoutB = GetKeyboardLayout(KeyThreadB);
    for (Index = 0; Index < ARRAYSIZE(Layouts); Index++)
    {
        if (!Layouts[Index])
            return 30;
        if (Layouts[Index] == LayoutBase || Layouts[Index] == LayoutB)
            continue;
        if (!LayoutNew)
            LayoutNew = Layouts[Index];
        else if (!LayoutNested)
            LayoutNested = Layouts[Index];
    }
    if (!LayoutNew || !LayoutNested)
        return 30;
    if (wcscmp(Mode, L"kbd-caller-exit") && wcscmp(Mode, L"kbd-process-caller-exit"))
        SetEvent(Reached);
    KeyArmed = !wcscmp(Mode, L"kbd-normal") ? 0 : 1;
    if (!wcscmp(Mode, L"kbd-caller-exit"))
    {
        if (GetForegroundWindow() != KeyWindowA || GetFocus() != KeyWindowA)
            return 43;
        if (!ActivateKeyboardLayout(LayoutNew, 0))
            return 42;
        return GetKeyboardLayout(0) == LayoutNew ? 31 : 44;
    }
    if (!wcscmp(Mode, L"kbd-target-exit"))
    {
        HANDLE Killer = CreateThread(NULL, 0, KeyboardKiller, NULL, 0, NULL);

        if (!Killer)
            return 8;
        CloseHandle(Killer);
    }
    if (ActivateKeyboardLayout(LayoutNew, KLF_SETFORPROCESS) != LayoutBase)
        return 32;
    if (!wcscmp(Mode, L"kbd-target-exit"))
    {
        if (KeyArmed != 2)
            return 41;
        if (WaitForSingleObject(KeyThreadHandleB, 10000) != WAIT_OBJECT_0)
            return 33;
        return GetKeyboardLayout(0) == LayoutNew && KeyChanges == 1 && KeyChangedTo == LayoutNew ? 0 : 34;
    }
    for (Start = GetTickCount(); GetKeyboardLayout(KeyThreadB) != LayoutNew && GetTickCount() - Start < 5000; )
        Pump(50);
    Pump(500);
    if (!wcscmp(Mode, L"kbd-nested"))
    {
        if (KeyArmed != 2)
            return 41;
        if (GetKeyboardLayout(KeyThreadB) != LayoutNested)
            return 35;
        return GetKeyboardLayout(0) == LayoutNew ? 0 : 36;
    }
    if (GetKeyboardLayout(0) != LayoutNew || GetKeyboardLayout(KeyThreadB) != LayoutNew)
        return 37;
    if (KeyChanges != 1 || KeyChangedTo != LayoutNew)
        return 38;
    return KeyImeSeen ? 0 : 100;
}

static VOID
PumpOne(VOID)
{
    MSG Message;

    PostThreadMessageW(GetCurrentThreadId(), WM_USER, 0, 0);
    GetMessageW(&Message, NULL, 0, 0);
}

static DWORD WINAPI
SecondThread(PVOID Parameter)
{
    MSG Message;

    UNREFERENCED_PARAMETER(Parameter);
    PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    PumpOne();
    return 0;
}

int WINAPI wWinMain(HINSTANCE Instance, HINSTANCE Previous, LPWSTR CommandLine, int Show)
{
    WCHAR *Mode = wcschr(CommandLine, L' '), SeenName[96];
    HHOOK Hook = NULL;
    HANDLE Thread;
    MSG Message;
    int Index;

    UNREFERENCED_PARAMETER(Previous);
    UNREFERENCED_PARAMETER(Show);
    if (!Mode)
        return 1;
    *Mode++ = 0;
    Reached = OpenEventW(EVENT_MODIFY_STATE, FALSE, CommandLine);
    if (!Reached)
        return 1;
    PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    if (!wcscmp(Mode, L"plain"))
    {
        SetEvent(Reached);
        Sleep(INFINITE);
    }
    if (!wcsncmp(Mode, L"activate", 8) || !wcsncmp(Mode, L"deactivate", 10))
        return RunFocus(Mode);
    if (!wcscmp(Mode, L"nested") || !wcscmp(Mode, L"attach-change") || !wcscmp(Mode, L"target-exit"))
        return RunFocusCase(Mode);
    if (!wcsncmp(Mode, L"kbd-", 4))
        return RunKeyboard(Mode);
    if (!wcscmp(Mode, L"hook"))
        Hook = SetWindowsHookExW(WH_GETMESSAGE, BlockingHook, NULL, GetCurrentThreadId());
    else if (!wcscmp(Mode, L"global") || !wcscmp(Mode, L"global-thread"))
        Hook = SetWindowsHookExW(WH_GETMESSAGE, BlockingHook, Instance, 0);
    else if (!wcscmp(Mode, L"global-return"))
        Hook = SetWindowsHookExW(WH_GETMESSAGE, ReturningHook, Instance, 0);
    else if (!wcscmp(Mode, L"ll"))
    {
        lstrcpynW(SeenName, CommandLine, 80);
        lstrcatW(SeenName, L"-seen");
        Seen = OpenEventW(EVENT_MODIFY_STATE, FALSE, SeenName);
        if (!Seen)
            return 1;
        Hook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardHook, Instance, 0);
        if (!Hook)
            return 2;
        SetEvent(Reached);
        while (GetMessageW(&Message, NULL, 0, 0) > 0)
            DispatchMessageW(&Message);
        return 3;
    }
    if (!Hook)
        return 2;
    if (!wcscmp(Mode, L"global-thread"))
    {
        Thread = CreateThread(NULL, 0, SecondThread, NULL, 0, NULL);
        if (!Thread)
            return 4;
        Sleep(INFINITE);
    }
    if (!wcscmp(Mode, L"global-return"))
    {
        for (Index = 0; Index < 3; Index++)
            PumpOne();
        UnhookWindowsHookEx(Hook);
        return 0;
    }
    PumpOne();
    UnhookWindowsHookEx(Hook);
    return 3;
}
