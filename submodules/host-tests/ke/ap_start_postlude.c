/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic ARM64 AP-start ownership scenarios
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static VOID ResetHalScenario(VOID)
{
    HalpArm64GicInfo.GiccEntryCount = 2;
    HalpArm64GicInfo.GiccEntries[0].Mpidr = 0;
    HalpArm64GicInfo.GiccEntries[0].Flags = 1;
    HalpArm64GicInfo.GiccEntries[1].Mpidr = 1;
    HalpArm64GicInfo.GiccEntries[1].Flags = 1;
    HalpArm64PsciInfo.Present = FALSE;
    HalpStartedProcessorCount = 1;
    ScenarioSpinRelease = FALSE;
    ScenarioParkingWake = FALSE;
    ScenarioSync = FALSE;
    ScenarioPsciResult = -1;
    SpinReleaseCalls = 0;
    ParkingWakeCalls = 0;
    PsciCalls = 0;
    WaitCalls = 0;
    SawWakeIssued = 0;
}

static int CheckWakeOwningResult(const char *Name, int ExpectStarted)
{
    struct _KPROCESSOR_STATE State;
    BOOLEAN Result;
    ULONG Before;

    State.ContextFrame.Pc = 1;
    State.ContextFrame.Sp = 2;
    Before = HalpStartedProcessorCount;
    Result = HalStartNextProcessor(&LoaderBlockObject, &State);

    if (!SawWakeIssued)
    {
        if (Result == FALSE && HalpStartedProcessorCount == Before)
        {
            printf("PASS %s with no wake issued remains safe-to-free\n", Name);
            return 0;
        }
        printf("FAIL %s with no wake issued: result=%d count %lu->%lu\n",
               Name, Result, Before, HalpStartedProcessorCount);
        return 1;
    }

    if (ExpectStarted && Result != FALSE && HalpStartedProcessorCount == Before + 1)
    {
        printf("PASS %s keeps wake-issued uncertain startup out of safe-to-free cleanup\n", Name);
        return 0;
    }

    printf("FAIL %s after wake was issued: result=%d count %lu->%lu\n",
           Name, Result, Before, HalpStartedProcessorCount);
    return 1;
}

int main(void)
{
    int Failures = 0;

    ResetHalScenario();
    ScenarioSpinRelease = TRUE;
    ScenarioSync = FALSE;
    Failures += CheckWakeOwningResult("spin-table sync timeout", TRUE);

    ResetHalScenario();
    ScenarioParkingWake = TRUE;
    ScenarioSync = FALSE;
    Failures += CheckWakeOwningResult("parking sync timeout", TRUE);

    ResetHalScenario();
    HalpArm64PsciInfo.Present = TRUE;
    ScenarioPsciResult = PSCI_SUCCESS;
    ScenarioSync = FALSE;
    Failures += CheckWakeOwningResult("PSCI sync timeout", TRUE);

    ResetHalScenario();
    ScenarioParkingWake = FALSE;
    ScenarioSync = FALSE;
    Failures += CheckWakeOwningResult("no successful wake", TRUE);

    ResetHalScenario();
    HalpArm64PsciInfo.Present = TRUE;
    ScenarioPsciResult = -1;
    ScenarioSync = FALSE;
    Failures += CheckWakeOwningResult("PSCI wake rejection", TRUE);

    ResetHalScenario();
    ScenarioSpinRelease = TRUE;
    ScenarioSync = TRUE;
    Failures += CheckWakeOwningResult("spin-table sync success", TRUE);

    KeLoaderBlock->Prcb = 1;
    FreedMask = 0;
    RunKernelTimeoutAndCleanup();
    if ((FreedMask & (FREE_APINFO | FREE_KERNEL | FREE_DPC | FREE_INTERRUPT | FREE_PANIC)) != 0)
    {
        printf("FAIL handshake-timeout cleanup freed retained resources mask=0x%lx\n", FreedMask);
        Failures++;
    }
    else
    {
        printf("PASS handshake-timeout cleanup retains all potentially owned resources\n");
    }

    FreedMask = 0;
    RunKernelCleanupOnly();
    if (FreedMask == (FREE_APINFO | FREE_KERNEL | FREE_DPC | FREE_INTERRUPT | FREE_PANIC))
    {
        printf("PASS pre-wake failure cleanup releases every allocated resource\n");
    }
    else
    {
        printf("FAIL pre-wake failure cleanup mask=0x%lx\n", FreedMask);
        Failures++;
    }

    if (Failures)
    {
        printf("ke.arm64_ap_start_ownership: FAIL\n");
        return 1;
    }
    printf("PASS: ARM64 AP startup resources cross the wake ownership boundary safely\n");
    return 0;
}
