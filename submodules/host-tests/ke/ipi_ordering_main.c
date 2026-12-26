/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic ARM64 IPI synchronizing-load scenarios
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static void ResetPacket(void)
{
    KiArm64IpiPacket.Function = 0;
    KiArm64IpiPacket.Argument = 0;
    KiArm64IpiPacket.TargetCount = 1;
    KiArm64IpiPacket.Arrived = 0;
    KiArm64IpiPacket.Release = 0;
    KiArm64IpiPacket.Busy = 0;
    AcquireReads = 0;
    SpinWaits = 0;
    Mode = 0;
    WorkerCalls = 0;
}

int main(void)
{
    int failures = 0;

    ResetPacket();
    Mode = 1;
    RunReleaseWait();
    if (WorkerCalls != 1 || SpinWaits != 1 || AcquireReads == 0)
    {
        printf("FAIL release wait reached dependent work with acquire reads=%d spin waits=%d worker calls=%lu\n",
               AcquireReads, SpinWaits, WorkerCalls);
        failures++;
    }
    else
    {
        printf("PASS release wait used acquire ordering before dependent work\n");
    }

    ResetPacket();
    Mode = 2;
    RunArrivedWait();
    if (WorkerCalls != 1 || SpinWaits != 1 || AcquireReads == 0)
    {
        printf("FAIL arrival barrier completed with acquire reads=%d spin waits=%d worker calls=%lu\n",
               AcquireReads, SpinWaits, WorkerCalls);
        failures++;
    }
    else
    {
        printf("PASS arrival barrier used acquire ordering before release\n");
    }

    ResetPacket();
    Mode = 3;
    RunCompletionWait();
    if (WorkerCalls != 1 || SpinWaits != 1 || AcquireReads == 0)
    {
        printf("FAIL completion wait finished with acquire reads=%d spin waits=%d worker calls=%lu\n",
               AcquireReads, SpinWaits, WorkerCalls);
        failures++;
    }
    else
    {
        printf("PASS completion wait used acquire ordering before completion\n");
    }

    if (failures)
    {
        printf("ke.arm64_ipi_ordering: FAIL\n");
        return 1;
    }
    printf("PASS: ARM64 IPI synchronization waits use acquire loads\n");
    return 0;
}
