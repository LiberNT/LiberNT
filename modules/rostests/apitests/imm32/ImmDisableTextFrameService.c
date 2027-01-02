/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that ImmDisableTextFrameService changes nothing, before and after the thread gets text services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <imm.h>
#include <immdev.h>
#include <imm32_undoc.h>
#include <apitest.h>

typedef struct _CASE
{
    const char *Name;
    DWORD Thread;
    BOOL CurrentThread;
    BOOL Focused;
} CASE;

static void
ReadMessages(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static void
CheckState(const CASE *Case, const char *When, BOOL Started)
{
    BOOL Cicero = CtfImmIsCiceroStartedInThread(), Com = CtfImmIsComStartedInThread();

    ok(!CtfImmIsTextFrameServiceDisabled(), "%s, %s: text services are disabled\n", Case->Name, When);
    ok(!Cicero == !Started, "%s, %s: text services %d, expected %d\n", Case->Name, When, Cicero, Started);
    ok(!Com == !Started, "%s, %s: COM %d, expected %d\n", Case->Name, When, Com, Started);
}

static HWND
CreateFocusedWindow(void)
{
    HWND Window = CreateWindowExW(0, L"EDIT", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL,
                                  GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed with error %lu\n", GetLastError());
    SetForegroundWindow(Window);
    SetFocus(Window);
    ReadMessages();
    ok(GetFocus() == Window, "the focus is %p, expected %p\n", GetFocus(), Window);
    return Window;
}

static DWORD WINAPI
CaseThread(void *Parameter)
{
    const CASE *Case = Parameter;
    HWND Window = NULL;
    BOOL Result;

    if (Case->Focused)
        Window = CreateFocusedWindow();
    CheckState(Case, "before", Case->Focused);
    Result = ImmDisableTextFrameService(Case->CurrentThread ? GetCurrentThreadId() : Case->Thread);
    ok(Result == FALSE, "%s: ImmDisableTextFrameService returned %d\n", Case->Name, Result);
    CheckState(Case, "after", Case->Focused);
    if (!Case->Focused)
    {
        Window = CreateFocusedWindow();
        CheckState(Case, "with a window after it", TRUE);
    }
    DestroyWindow(Window);
    return 0;
}

START_TEST(ImmDisableTextFrameService)
{
    static const CASE Cases[] =
    {
        { "thread 1", 1, FALSE, FALSE },
        { "current thread", 0, TRUE, FALSE },
        { "thread 0", 0, FALSE, FALSE },
        { "all threads", (DWORD)-1, FALSE, FALSE },
        { "thread 1 with focus", 1, FALSE, TRUE },
        { "current thread with focus", 0, TRUE, TRUE },
        { "thread 0 with focus", 0, FALSE, TRUE },
        { "all threads with focus", (DWORD)-1, FALSE, TRUE },
    };
    HANDLE Thread;
    UINT i;

    for (i = 0; i < _countof(Cases); i++)
    {
        Thread = CreateThread(NULL, 0, CaseThread, (void *)&Cases[i], 0, NULL);
        ok(Thread != NULL, "CreateThread failed with error %lu\n", GetLastError());
        if (!Thread)
            return;
        ok(WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0, "the wait for the thread failed\n");
        CloseHandle(Thread);
    }
}
