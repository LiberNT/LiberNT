/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests how the compositor paces its attempts to bring Direct3D back
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/gpuretry.h"

static void
TestStart(void)
{
    DWM_GPU_START Start = {0};
    ULONG Attempt;

    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_FAILED, 10), FALSE);

    ZeroMemory(&Start, sizeof(Start));
    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_PENDING, 10), TRUE);
    ok_int(Start.Preparing, TRUE);
    ok_int(Start.Failures, 0);
    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_OUTPUT_FAILED, 20), TRUE);
    ok_int(Start.Preparing, FALSE);
    ok_int(Start.Failures, 1);
    ok_int(Start.Last, 20);
    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_READY, 30), TRUE);
    ok_int(Start.Started, TRUE);
    ok_int(Start.Failures, 0);

    ZeroMemory(&Start, sizeof(Start));
    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_PENDING, 10), TRUE);
    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_FAILED, 20), FALSE);

    ZeroMemory(&Start, sizeof(Start));
    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_PENDING, 10), TRUE);
    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_OUTPUT_FAILED, 20), TRUE);
    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_PENDING, 30), TRUE);
    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_FAILED, 40), TRUE);
    ok_int(Start.Failures, 2);

    ZeroMemory(&Start, sizeof(Start));
    for (Attempt = 1; Attempt < DWM_GPU_START_MAX_FAILURES; Attempt++)
    {
        ok(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_OUTPUT_FAILED, Attempt), "Gave up after %lu failures\n", Attempt);
        ok_int(Start.Failures, Attempt);
    }
    ok(!DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_OUTPUT_FAILED, Attempt), "Did not give up after %u failures\n", DWM_GPU_START_MAX_FAILURES);

    Start.Started = TRUE;
    ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_FAILED, 70), TRUE);
    ok_int(Start.Failures, DWM_GPU_START_MAX_FAILURES + 1);
    for (Attempt = 0; Attempt < DWM_GPU_RETRY_MAX_DOUBLINGS; Attempt++)
        ok_int(DwmGpuStartContinues(&Start, DWM_GPU_INITIALIZE_OUTPUT_FAILED, 80), TRUE);
    ok_int(Start.Failures, DWM_GPU_RETRY_MAX_DOUBLINGS);
}

static void
TestWindowFailure(void)
{
    ULONG Frames = 0, Index;

    ok_int(DwmGpuWindowFailure(FALSE, FALSE), DWM_WINDOW_LEFT_OUT);
    ok_int(DwmGpuWindowFailure(TRUE, FALSE), DWM_WINDOW_RETRY_FRAME);
    ok_int(DwmGpuWindowFailure(FALSE, TRUE), DWM_WINDOW_DEVICE_FAILED);
    ok_int(DwmGpuWindowFailure(TRUE, TRUE), DWM_WINDOW_DEVICE_FAILED);
    for (Index = 0; Index < DWM_GPU_LEFT_OUT_REDRAWS; Index++)
        ok_int(DwmGpuRedrawAfterLeftOut(&Frames, TRUE), TRUE);
    ok_int(DwmGpuRedrawAfterLeftOut(&Frames, TRUE), FALSE);
    ok_int(DwmGpuRedrawAfterLeftOut(&Frames, FALSE), FALSE);
    ok_int(Frames, 0);
    ok_int(DwmGpuRedrawAfterLeftOut(&Frames, TRUE), TRUE);
}

static void
TestOccludedFetch(void)
{
    ok_int(DwmGpuOccludedFetchDue(TRUE, FALSE, 0), FALSE);
    ok_int(DwmGpuOccludedFetchDue(TRUE, FALSE, 7), TRUE);
    ok_int(DwmGpuOccludedFetchDue(TRUE, TRUE, 0), TRUE);
    ok_int(DwmGpuOccludedFetchDue(TRUE, TRUE, 7), TRUE);
    ok_int(DwmGpuOccludedFetchDue(FALSE, FALSE, 0), TRUE);
}

START_TEST(gpu_retry)
{
    TestStart();
    TestWindowFailure();
    TestOccludedFetch();
    ok_int(DwmGpuInitializeFailed(DWM_GPU_INITIALIZE_FAILED), TRUE);
    ok_int(DwmGpuInitializeFailed(DWM_GPU_INITIALIZE_READY), FALSE);
    ok_int(DwmGpuInitializeFailed(DWM_GPU_INITIALIZE_PENDING), FALSE);
    ok_int(DwmGpuInitializeFailed(DWM_GPU_INITIALIZE_OUTPUT_FAILED), TRUE);
    ok_int(DwmGpuRetryDelay(0), 200);
    ok_int(DwmGpuRetryDelay(1), 400);
    ok_int(DwmGpuRetryDelay(5), 6400);
    ok_int(DwmGpuRetryDelay(6), 12800);
    ok_int(DwmGpuRetryDelay(7), 12800);
    ok_int(DwmGpuRetryDelay(~0UL), 12800);
    ok_int(DwmGpuRetryDue(1199, 1000, 0), FALSE);
    ok_int(DwmGpuRetryDue(1200, 1000, 0), TRUE);
    ok_int(DwmGpuRetryDue(1399, 1000, 1), FALSE);
    ok_int(DwmGpuRetryDue(1400, 1000, 1), TRUE);
    ok_int(DwmGpuRetryDue(100, 0xFFFFFFFFu - 50, 0), FALSE);
    ok_int(DwmGpuRetryDue(150, 0xFFFFFFFFu - 50, 0), TRUE);
}
