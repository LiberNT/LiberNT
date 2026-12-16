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
}
