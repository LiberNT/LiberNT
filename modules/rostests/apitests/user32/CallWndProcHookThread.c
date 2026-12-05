/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     WH_CALLWNDPROC hooks installed for another thread of the process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <tlhelp32.h>

#define HOOK_TEST_MESSAGE (WM_APP + 0x31)

typedef struct
{
    HANDLE Ready;
    HANDLE Quit;
    HWND Window;
    DWORD ThreadId;
} HOOK_OWNER;

static DWORD HookOwnerThreadId;
static LONG HookCalls;
static LONG HookWrongThread;
static LONG HookPosChanged;
static LONG HookTestMessage;
static HHOOK HookHandle;

static LRESULT CALLBACK HookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    const CWPSTRUCT *Params = (const CWPSTRUCT *)lParam;

    if (Code == HC_ACTION)
    {
        InterlockedIncrement(&HookCalls);
        if (GetCurrentThreadId() != HookOwnerThreadId)
            InterlockedIncrement(&HookWrongThread);
        if (Params->message == WM_WINDOWPOSCHANGED)
            InterlockedIncrement(&HookPosChanged);
        else if (Params->message == HOOK_TEST_MESSAGE)
            InterlockedIncrement(&HookTestMessage);
    }
    return CallNextHookEx(HookHandle, Code, wParam, lParam);
}

static DWORD WINAPI HookOwnerProc(PVOID Parameter)
{
    HOOK_OWNER *Owner = Parameter;
    MSG Msg;

    Owner->ThreadId = GetCurrentThreadId();
    Owner->Window = CreateWindowExW(WS_EX_TOOLWINDOW, L"static", NULL, WS_POPUP | WS_VISIBLE,
                                    100, 100, 200, 150, NULL, NULL, GetModuleHandleW(NULL), NULL);
    SetEvent(Owner->Ready);
    while (MsgWaitForMultipleObjects(1, &Owner->Quit, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Msg);
            DispatchMessageW(&Msg);
        }
    }
    DestroyWindow(Owner->Window);
    return 0;
}

static BOOL HookSnapshotHasThread(DWORD ThreadId)
{
    THREADENTRY32 Entry;
    HANDLE Snapshot;
    BOOL Found = FALSE;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, GetCurrentProcessId());
    ok(Snapshot != INVALID_HANDLE_VALUE, "CreateToolhelp32Snapshot failed: %lu\n", GetLastError());
    if (Snapshot == INVALID_HANDLE_VALUE)
        return FALSE;
    Entry.dwSize = sizeof(Entry);
    if (Thread32First(Snapshot, &Entry))
    {
        do
        {
            if (Entry.th32OwnerProcessID == GetCurrentProcessId() && Entry.th32ThreadID == ThreadId)
                Found = TRUE;
            Entry.dwSize = sizeof(Entry);
        } while (Thread32Next(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Found;
}

START_TEST(CallWndProcHookThread)
{
    HOOK_OWNER Owner = {0};
    HANDLE Thread;
    LRESULT Result;
    BOOL Moved;

    Owner.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Owner.Quit = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, HookOwnerProc, &Owner, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread == NULL)
        return;
    WaitForSingleObject(Owner.Ready, INFINITE);
    ok(Owner.Window != NULL, "the owner thread has no window\n");
    HookOwnerThreadId = Owner.ThreadId;

    ok(HookSnapshotHasThread(Owner.ThreadId), "the thread snapshot misses thread %lu\n", Owner.ThreadId);

    HookHandle = SetWindowsHookExW(WH_CALLWNDPROC, HookProc, NULL, Owner.ThreadId);
    ok(HookHandle != NULL, "SetWindowsHookExW for thread %lu failed: %lu\n", Owner.ThreadId, GetLastError());

    Moved = SetWindowPos(Owner.Window, NULL, 0, 0, 260, 90, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    ok(Moved, "SetWindowPos failed: %lu\n", GetLastError());
    ok(HookPosChanged >= 1, "the hook saw %ld WM_WINDOWPOSCHANGED after a cross-thread resize\n", HookPosChanged);

    Result = SendMessageW(Owner.Window, HOOK_TEST_MESSAGE, 1, 2);
    ok(Result == 0, "SendMessageW returned %Id\n", (ptrdiff_t)Result);
    ok(HookTestMessage == 1, "the hook saw the sent message %ld times\n", HookTestMessage);
    ok(HookCalls >= 2, "the hook ran %ld times\n", HookCalls);
    ok(HookWrongThread == 0, "the hook ran %ld times outside the owner thread\n", HookWrongThread);

    if (HookHandle != NULL)
        ok(UnhookWindowsHookEx(HookHandle), "UnhookWindowsHookEx failed: %lu\n", GetLastError());
    SetEvent(Owner.Quit);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Owner.Ready);
    CloseHandle(Owner.Quit);
}
