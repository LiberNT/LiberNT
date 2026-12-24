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
TestFaults(void)
{
    DWM_GPU_FAULTS Faults = {0};

    ok_int(DwmGpuFault(&Faults, 5000), DwmGpuRecoverNative);
    ok_int(Faults.Count, 1);
    ok_int(Faults.Since, 5000);
    ok_int(DwmGpuFault(&Faults, 5000 + DWM_GPU_GIVE_UP_MS), DwmGpuRecoverNative);
    ok_int(Faults.Since, 5000);

    Faults.Count = 0;
    ok_int(DwmGpuFault(&Faults, 1000), DwmGpuRecoverNative);
    ok_int(DwmGpuFault(&Faults, 1200), DwmGpuRecoverNative);
    ok_int(DwmGpuFault(&Faults, 1600), DwmGpuRecoverNative);
    ok_int(DwmGpuFault(&Faults, 3999), DwmGpuRecoverNative);
    ok_int(DwmGpuFault(&Faults, 4000), DwmGpuRecoverSoftware);
    ok_int(DwmGpuFault(&Faults, 10999), DwmGpuRecoverSoftware);
    ok_int(DwmGpuFault(&Faults, 11000), DwmGpuRecoverNever);

    Faults.Count = 0;
    ok_int(DwmGpuFault(&Faults, 20000), DwmGpuRecoverNative);
    ok_int(Faults.Since, 20000);

    Faults.Count = 0;
    DwmGpuFault(&Faults, 30000);
    DwmGpuFault(&Faults, 60000);
    ok_int(DwmGpuFault(&Faults, 90000), DwmGpuRecoverSoftware);
    ok_int(DwmGpuFault(&Faults, 90200), DwmGpuRecoverNever);

    Faults.Count = 0;
    DwmGpuFault(&Faults, 0xFFFFFFFFu - 999);
    DwmGpuFault(&Faults, 0xFFFFFFFFu);
    ok_int(DwmGpuFault(&Faults, 1999), DwmGpuRecoverNative);
    ok_int(DwmGpuFault(&Faults, 2000), DwmGpuRecoverSoftware);
    ok_int(DwmGpuFault(&Faults, 9000), DwmGpuRecoverNever);

    ok_int(DwmGpuAttachAgain(DwmGpuRecoverNative, FALSE), DwmGpuRecoverSoftware);
    ok_int(DwmGpuAttachAgain(DwmGpuRecoverNative, TRUE), DwmGpuRecoverNever);
    ok_int(DwmGpuAttachAgain(DwmGpuRecoverSoftware, FALSE), DwmGpuRecoverNever);
    ok_int(DwmGpuAttachAgain(DwmGpuRecoverSoftware, TRUE), DwmGpuRecoverNever);
}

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

START_TEST(gpu_retry)
{
    TestFaults();
    TestStart();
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
