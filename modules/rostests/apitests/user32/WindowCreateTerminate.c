/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test a thread terminated while win32k is still creating its window
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define TERMINATE_ROUNDS 5

typedef struct
{
    WCHAR ClassName[64];
    BOOL Created;
} CREATE_CONTEXT;

static DWORD WINAPI
CreateThreadProc(PVOID Param)
{
    CREATE_CONTEXT *Context = Param;
    HWND Window;

    Window = CreateWindowExW(0, Context->ClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 10, 10,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    Context->Created = Window != NULL;
    if (Window)
        DestroyWindow(Window);
    return 0;
}

static BOOL CALLBACK
CountWindowProc(HWND Window, LPARAM Param)
{
    ++*(ULONG *)Param;
    return TRUE;
}

static BOOL
TerminateRound(ULONG Round)
{
    WCHAR Name[96];
    WNDCLASSW Class = { 0 };
    CREATE_CONTEXT Context = { 0 };
    HANDLE Thread, Arrived = NULL, Release = NULL;
    DWORD ThreadId, Wait, ExitCode = 0;
    ULONG Windows = 0;
    BOOL Paused = FALSE;

    wsprintfW(Context.ClassName, L"LntCreateTerminate%lu_%lu", GetCurrentProcessId(), Round);
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hIcon = LoadIconW(NULL, (PCWSTR)IDI_APPLICATION);
    Class.lpszClassName = Context.ClassName;
    ok(Class.hIcon != NULL, "LoadIconW failed: %lu\n", GetLastError());
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    Thread = CreateThread(NULL, 0, CreateThreadProc, &Context, CREATE_SUSPENDED, &ThreadId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        goto cleanup;

    wsprintfW(Name, L"Global\\LiberNTWindowCreateArrived-%lu", ThreadId);
    Arrived = CreateEventW(NULL, FALSE, FALSE, Name);
    wsprintfW(Name, L"Global\\LiberNTWindowCreateRelease-%lu", ThreadId);
    Release = CreateEventW(NULL, TRUE, FALSE, Name);
    if (!Arrived || !Release)
    {
        skip("Creating the pause events needs the global namespace: %lu\n", GetLastError());
        TerminateThread(Thread, 1);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        goto cleanup;
    }

    ResumeThread(Thread);
    Wait = WaitForSingleObject(Arrived, 5000);
    if (Wait != WAIT_OBJECT_0)
    {
        SetEvent(Release);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        skip("This build has no window creation pause hook\n");
        goto cleanup;
    }
    Paused = TRUE;

    ok(TerminateThread(Thread, 0x2a), "TerminateThread failed: %lu\n", GetLastError());
    SetEvent(Release);
    ok(WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0, "the terminated thread did not exit\n");
    ok(GetExitCodeThread(Thread, &ExitCode), "GetExitCodeThread failed: %lu\n", GetLastError());
    ok(ExitCode == 0x2a, "the thread exited with %lu\n", ExitCode);
    ok(!Context.Created, "the window creation returned to the terminated thread\n");
    EnumThreadWindows(ThreadId, CountWindowProc, (LPARAM)&Windows);
    ok(Windows == 0, "the terminated thread still owns %lu windows\n", Windows);
    CloseHandle(Thread);

cleanup:
    if (Release)
        CloseHandle(Release);
    if (Arrived)
        CloseHandle(Arrived);
    ok(UnregisterClassW(Context.ClassName, GetModuleHandleW(NULL)),
       "UnregisterClassW failed: %lu\n", GetLastError());
    return Paused;
}

START_TEST(WindowCreateTerminate)
{
    HWND Window;
    ULONG Round;

    for (Round = 0; Round < TERMINATE_ROUNDS; Round++)
    {
        if (!TerminateRound(Round))
            break;
    }

    Window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "a window cannot be created after the terminated creations: %lu\n", GetLastError());
    if (Window)
        DestroyWindow(Window);
}
