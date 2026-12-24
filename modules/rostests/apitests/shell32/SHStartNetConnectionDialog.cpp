/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SHStartNetConnectionDialog opens the window that maps a network drive
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <winnetwk.h>
#include "../include/waitlimit.h"

static HWND s_Owner, s_Dialog;
static ULONG s_Shown;
static HANDLE s_Thread;

/* The window belongs to another thread: its first appearance is answered with WM_CLOSE. */
static VOID CALLBACK
WindowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Object != OBJID_WINDOW || Child != CHILDID_SELF || !Window || Window == s_Owner)
        return;
    if (Event != EVENT_OBJECT_SHOW || s_Dialog || GetAncestor(Window, GA_ROOT) != Window ||
        (GetWindowLongW(Window, GWL_STYLE) & WS_CAPTION) != WS_CAPTION)
        return;
    s_Dialog = Window;
    s_Shown++;
    ok(Thread != GetCurrentThreadId(), "The window belongs to the thread of the caller\n");
    s_Thread = OpenThread(SYNCHRONIZE, FALSE, Thread);
    ok(s_Thread != NULL, "OpenThread failed: %lu\n", GetLastError());
    PostMessageW(Window, WM_CLOSE, 0, 0);
    /* GetMessage calls this function and goes on waiting: only a message ends it */
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

/* Windows 11 ignores a call made while the thread of the last window is still ending */
static VOID
WaitForDialog(VOID)
{
    ULONGLONG End = GetTickCount64() + WAIT_LIMIT;
    DWORD Result = WAIT_OBJECT_0;
    MSG Message;

    while (!s_Dialog && Result == WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        if (!s_Dialog)
            Result = WaitWithMessages(0, NULL, QS_ALLINPUT, End);
    }
    if (!s_Thread)
        return;
    End = GetTickCount64() + WAIT_LIMIT;
    while ((Result = WaitWithMessages(1, &s_Thread, QS_ALLINPUT, End)) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(Result == WAIT_OBJECT_0, "The thread of the window does not end, %lu\n", Result);
    CloseHandle(s_Thread);
    s_Thread = NULL;
}

static VOID
Expect(HRESULT Result, PCSTR What)
{
    ok(Result == S_OK, "%s: 0x%lx\n", What, Result);
    ok(s_Shown == 0, "%s: the call waited for the window\n", What);
    if (Result == S_OK)
        WaitForDialog();
    ok(s_Shown == 1, "%s: %lu windows\n", What, s_Shown);
    ok(IsWindowEnabled(s_Owner), "%s: the owner stays disabled\n", What);
    s_Dialog = NULL;
    s_Shown = 0;
}

START_TEST(SHStartNetConnectionDialog)
{
    typedef HRESULT (WINAPI *START_A)(HWND, LPCSTR, DWORD);
    typedef HRESULT (WINAPI *START_W)(HWND, LPCWSTR, DWORD);
    HMODULE Shell = GetModuleHandleW(L"shell32.dll");
    HWINEVENTHOOK Hook;
    HRESULT hr;

    START_A StartA = (START_A)GetProcAddress(Shell, MAKEINTRESOURCEA(12));
    START_W StartW = (START_W)GetProcAddress(Shell, MAKEINTRESOURCEA(14));
    ok(StartA && StartW, "Ordinals 12 and 14 are missing: %p %p\n", StartA, StartW);
    if (!StartA || !StartW)
        return;
    CoInitialize(NULL);
    s_Owner = CreateWindowW(L"static", L"owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 200, NULL, NULL, NULL, NULL);
    ok(s_Owner != NULL, "CreateWindowW failed: %lu\n", GetLastError());
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowEvent, GetCurrentProcessId(), 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
    if (!Hook)
        return;

    /* these have no window: the next one to appear is the only one */
    hr = StartW(NULL, NULL, RESOURCETYPE_PRINT);
    ok(hr == S_OK, "Printers: 0x%lx\n", hr);
    hr = StartW(NULL, NULL, RESOURCETYPE_ANY);
    ok(hr == S_OK, "Any type: 0x%lx\n", hr);
    hr = StartW(NULL, NULL, 77);
    ok(hr == S_OK, "Unknown type: 0x%lx\n", hr);

    Expect(StartW(NULL, NULL, RESOURCETYPE_DISK), "Without an owner");
    Expect(StartW(s_Owner, NULL, RESOURCETYPE_DISK), "With an owner");
    Expect(StartW(s_Owner, L"\\\\lnt-test-server\\share", RESOURCETYPE_DISK), "With a remote name");
    Expect(StartA(s_Owner, "\\\\lnt-test-server\\share", RESOURCETYPE_DISK), "ANSI");

    UnhookWinEvent(Hook);
    DestroyWindow(s_Owner);
    CoUninitialize();
}
