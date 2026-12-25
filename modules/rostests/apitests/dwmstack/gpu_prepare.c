/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the compositor's background Direct3D device preparation
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/gpuprepare.h"

typedef struct _PREPARE_TEST
{
    DWORD Caller;
    DWORD Runner;
    HANDLE Gate;
    BOOL Result;
} PREPARE_TEST;

static BOOL
PrepareRoutine(void *Context)
{
    PREPARE_TEST *Test = (PREPARE_TEST *)Context;

    Test->Runner = GetCurrentThreadId();
    if (Test->Runner == Test->Caller)
        return FALSE;
    WaitForSingleObject(Test->Gate, INFINITE);
    return Test->Result;
}

static void
TestPrepareOffComposeThread(BOOL Result)
{
    DWM_GPU_PREPARE Prepare;
    PREPARE_TEST Test;
    MSG Message;

    ZeroMemory(&Prepare, sizeof(Prepare));
    ZeroMemory(&Test, sizeof(Test));
    PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    Test.Caller = GetCurrentThreadId();
    Test.Gate = CreateEventW(NULL, TRUE, FALSE, NULL);
    Test.Result = Result;
    ok(Test.Gate != NULL, "CreateEventW failed: %lu\n", GetLastError());
    if (!Test.Gate)
        return;

    DwmGpuPrepareStart(&Prepare, PrepareRoutine, &Test);
    ok_int(DwmGpuPrepareStarted(&Prepare), TRUE);
    ok(DwmGpuPrepareRunning(&Prepare), "Device preparation did not keep running while device creation was blocked\n");
    DwmGpuPrepareStart(&Prepare, PrepareRoutine, &Test);
    SetEvent(Test.Gate);
    ok_int(DwmGpuPrepareFinish(&Prepare), Result);
    ok(Test.Runner != 0 && Test.Runner != Test.Caller, "Device preparation ran on the compose thread\n");
    ok_int(DwmGpuPrepareStarted(&Prepare), FALSE);
    ok_int(DwmGpuPrepareRunning(&Prepare), FALSE);
    ok(PeekMessageW(&Message, NULL, WM_NULL, WM_NULL, PM_REMOVE) && Message.message == WM_NULL,
       "The compose thread was not woken when preparation finished\n");
    ok_int(DwmGpuPrepareFinish(&Prepare), FALSE);
    CloseHandle(Test.Gate);
}

typedef struct _WAIT_TEST
{
    DWM_GPU_PREPARE Prepare;
    HANDLE Stop;
    HANDLE Gate;
    HWND Window;
} WAIT_TEST;

static LRESULT CALLBACK
WaitProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_USER)
        return SetEvent((HANDLE)LParam);
    return DefWindowProcW(Window, Message, WParam, LParam);
}

/* The waiting thread opens the gate itself, from a message sent to it while it waits */
static BOOL
SendingRoutine(void *Context)
{
    WAIT_TEST *Test = (WAIT_TEST *)Context;

    if (Test->Window != NULL)
        SendMessageW(Test->Window, WM_USER, 0, (LPARAM)Test->Gate);
    else
        SetEvent(Test->Stop);
    WaitForSingleObject(Test->Gate, INFINITE);
    return TRUE;
}

static void
TestWait(BOOL Stopped)
{
    WNDCLASSW Class = { 0 };
    WAIT_TEST Test = { { 0 } };

    Class.lpfnWndProc = WaitProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"GpuPrepareWait";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    Test.Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    Test.Gate = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Stopped)
        Test.Window = CreateWindowW(Class.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, Class.hInstance, NULL);
    ok(Test.Stop != NULL && Test.Gate != NULL && (Stopped || Test.Window != NULL), "Setup failed: %lu\n", GetLastError());
    if (Test.Stop != NULL && Test.Gate != NULL && (Stopped || Test.Window != NULL))
    {
        ok_int(DwmGpuPrepareWait(&Test.Prepare, Test.Stop), TRUE);
        DwmGpuPrepareStart(&Test.Prepare, SendingRoutine, &Test);
        ok_int(DwmGpuPrepareWait(&Test.Prepare, Test.Stop), !Stopped);
        ok_int(DwmGpuPrepareRunning(&Test.Prepare), Stopped);
        SetEvent(Test.Gate);
        ok_int(DwmGpuPrepareFinish(&Test.Prepare), TRUE);
    }
    if (Test.Window != NULL)
        DestroyWindow(Test.Window);
    CloseHandle(Test.Gate);
    CloseHandle(Test.Stop);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

START_TEST(gpu_prepare)
{
    LUID Basic = {0x3f4, 0};
    LUID Hardware = {0x3f5, 0};
    LUID HighPart = {0x3f4, 1};

    ok_int(DwmGpuPreparedForPrimary(TRUE, Basic, Basic), TRUE);
    ok_int(DwmGpuPreparedForPrimary(TRUE, Hardware, Basic), FALSE);
    ok_int(DwmGpuPreparedForPrimary(TRUE, HighPart, Basic), FALSE);
    ok_int(DwmGpuPreparedForPrimary(FALSE, Basic, Basic), FALSE);

    TestPrepareOffComposeThread(TRUE);
    TestPrepareOffComposeThread(FALSE);
    TestWait(FALSE);
    TestWait(TRUE);
}
