/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what is left in the TEB when the call of a window procedure fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/rtlfuncs.h>

/* Larger than the callback table of any known version of user32 */
#define CALLBACK_COUNT 512

typedef NTSTATUS (NTAPI *PCALLBACK)(PVOID Arguments, ULONG Length);

static PCALLBACK Failing[CALLBACK_COUNT];
static ULONG Failures, Messages;

static NTSTATUS NTAPI FailCallback(PVOID Arguments, ULONG Length)
{
    Failures++;
    return STATUS_UNSUCCESSFUL;
}

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    Messages++;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* win32k keeps the window whose procedure runs in here */
static ULONG CountInTeb(HWND Window)
{
    PTEB Teb = NtCurrentTeb();
    ULONG Count = 0, i;

    for (i = 0; i < RTL_NUMBER_OF(Teb->Win32ClientInfo); i++)
    {
        if (Teb->Win32ClientInfo[i] == (ULONG_PTR)Window)
            Count++;
    }
    return Count;
}

START_TEST(WindowProcCallbackFailure)
{
    PPEB Peb = NtCurrentPeb();
    WNDCLASSW Class = { 0 };
    PVOID Table;
    HWND Window;
    ULONG i, Seen;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"WindowProcCallbackFailure";
    ok(RegisterClassW(&Class), "no class: %lu\n", GetLastError());
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "no window: %lu\n", GetLastError());
    if (!Window)
        return;

    ok(CountInTeb(Window) == 0, "the window is in the TEB %lu times before the test\n", CountInTeb(Window));
    Messages = 0;
    SetWindowPos(Window, NULL, 1, 1, 100, 100, SWP_NOZORDER | SWP_NOACTIVATE);
    ok(Messages != 0, "the window procedure was not called\n");
    ok(CountInTeb(Window) == 0, "the window is in the TEB %lu times after a call\n", CountInTeb(Window));

    for (i = 0; i < CALLBACK_COUNT; i++)
        Failing[i] = FailCallback;
    Table = Peb->KernelCallbackTable;
    Messages = 0;
    Peb->KernelCallbackTable = Failing;
    SetWindowPos(Window, NULL, 2, 2, 100, 100, SWP_NOZORDER | SWP_NOACTIVATE);
    Seen = CountInTeb(Window);
    Peb->KernelCallbackTable = Table;
    ok(Failures != 0, "no callback failed\n");
    ok(Messages == 0, "the window procedure was called %lu times\n", Messages);
    ok(Seen == 0, "the window is in the TEB %lu times after a failed call\n", Seen);

    Messages = 0;
    SetWindowPos(Window, NULL, 3, 3, 100, 100, SWP_NOZORDER | SWP_NOACTIVATE);
    ok(Messages != 0, "the window procedure is not called any more\n");
    ok(CountInTeb(Window) == 0, "the window is in the TEB %lu times at the end\n", CountInTeb(Window));
    ok(DestroyWindow(Window), "the window is not destroyed: %lu\n", GetLastError());
}
