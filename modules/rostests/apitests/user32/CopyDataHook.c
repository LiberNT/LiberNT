/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the window procedure hooks of a thread read the data of a WM_COPYDATA another thread sends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SMALL_DATA 64
#define LARGE_DATA 4096

typedef struct _HOOK_RESULT
{
    ULONG Calls;
    ULONG Matches;
} HOOK_RESULT;

static BYTE Expected[LARGE_DATA];
static DWORD ExpectedSize;
static HOOK_RESULT CallResult;
static HOOK_RESULT RetResult;
static HOOK_RESULT ProcResult;
static HWND Target;

static BOOL
DataMatches(const COPYDATASTRUCT *Data)
{
    return Data != NULL && Data->dwData == 0x1234 && Data->cbData == ExpectedSize && Data->lpData != NULL &&
           memcmp(Data->lpData, Expected, ExpectedSize) == 0;
}

static void
CountCopyData(HOOK_RESULT *Result, HWND Window, UINT Message, LPARAM LParam)
{
    if (Window != Target || Message != WM_COPYDATA)
        return;
    Result->Calls++;
    if (DataMatches((const COPYDATASTRUCT *)LParam))
        Result->Matches++;
}

static LRESULT CALLBACK
CallWndProcHook(int Code, WPARAM WParam, LPARAM LParam)
{
    const CWPSTRUCT *Cwp = (const CWPSTRUCT *)LParam;

    if (Code == HC_ACTION)
        CountCopyData(&CallResult, Cwp->hwnd, Cwp->message, Cwp->lParam);
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

static LRESULT CALLBACK
CallWndProcRetHook(int Code, WPARAM WParam, LPARAM LParam)
{
    const CWPRETSTRUCT *Ret = (const CWPRETSTRUCT *)LParam;

    if (Code == HC_ACTION)
        CountCopyData(&RetResult, Ret->hwnd, Ret->message, Ret->lParam);
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

static LRESULT CALLBACK
TargetProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_COPYDATA)
    {
        CountCopyData(&ProcResult, Window, Message, LParam);
        return TRUE;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static DWORD WINAPI
SenderThread(PVOID Parameter)
{
    COPYDATASTRUCT Data;

    UNREFERENCED_PARAMETER(Parameter);
    Data.dwData = 0x1234;
    Data.cbData = ExpectedSize;
    Data.lpData = Expected;
    return (DWORD)SendMessageW(Target, WM_COPYDATA, 0, (LPARAM)&Data);
}

static void
SendFromOtherThread(DWORD Size)
{
    HANDLE Thread;
    DWORD Index;
    DWORD Exit = 0;
    DWORD Wait;
    MSG Message;

    for (Index = 0; Index < Size; Index++)
        Expected[Index] = (BYTE)(Index * 7 + 1);
    ExpectedSize = Size;
    ZeroMemory(&CallResult, sizeof(CallResult));
    ZeroMemory(&RetResult, sizeof(RetResult));
    ZeroMemory(&ProcResult, sizeof(ProcResult));

    Thread = CreateThread(NULL, 0, SenderThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread == NULL)
        return;
    for (;;)
    {
        Wait = MsgWaitForMultipleObjects(1, &Thread, FALSE, INFINITE, QS_ALLINPUT | QS_SENDMESSAGE);
        if (Wait != WAIT_OBJECT_0 + 1)
            break;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(Wait == WAIT_OBJECT_0, "Waiting for the sender returned %lu: %lu\n", Wait, GetLastError());
    GetExitCodeThread(Thread, &Exit);
    CloseHandle(Thread);

    ok(Exit == TRUE, "SendMessage of %lu bytes returned %lu\n", Size, Exit);
    ok(ProcResult.Calls == 1 && ProcResult.Matches == 1, "The window procedure read %lu of %lu calls of %lu bytes\n",
       ProcResult.Matches, ProcResult.Calls, Size);
    ok(CallResult.Calls == 1, "WH_CALLWNDPROC was called %lu times for %lu bytes\n", CallResult.Calls, Size);
    ok(CallResult.Matches == 1, "WH_CALLWNDPROC read the %lu bytes in %lu of its calls\n", Size, CallResult.Matches);
    ok(RetResult.Calls == 1, "WH_CALLWNDPROCRET was called %lu times for %lu bytes\n", RetResult.Calls, Size);
    ok(RetResult.Matches == 1, "WH_CALLWNDPROCRET read the %lu bytes in %lu of its calls\n", Size, RetResult.Matches);
}

START_TEST(CopyDataHook)
{
    WNDCLASSW Class = { 0 };
    HHOOK Call, Ret;

    Class.lpfnWndProc = TargetProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"CopyDataHookTarget";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());
    Target = CreateWindowW(Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL,
                           Class.hInstance, NULL);
    ok(Target != NULL, "CreateWindow failed: %lu\n", GetLastError());
    if (Target == NULL)
        return;

    Call = SetWindowsHookExW(WH_CALLWNDPROC, CallWndProcHook, NULL, GetCurrentThreadId());
    Ret = SetWindowsHookExW(WH_CALLWNDPROCRET, CallWndProcRetHook, NULL, GetCurrentThreadId());
    ok(Call != NULL && Ret != NULL, "SetWindowsHookEx failed: %lu\n", GetLastError());
    if (Call != NULL && Ret != NULL)
    {
        SendFromOtherThread(SMALL_DATA);
        SendFromOtherThread(LARGE_DATA);
    }
    if (Call != NULL)
        UnhookWindowsHookEx(Call);
    if (Ret != NULL)
        UnhookWindowsHookEx(Ret);
    DestroyWindow(Target);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
