/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entering a priority region with a resource and leaving it again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ndk/pstypes.h>

NTKERNELAPI VOID NTAPI PsEnterPriorityRegion(VOID);
NTKERNELAPI VOID NTAPI PsLeavePriorityRegion(VOID);
NTKERNELAPI PVOID NTAPI ExEnterPriorityRegionAndAcquireResourceShared(_Inout_ PERESOURCE Resource);

static ERESOURCE Resource;

typedef struct _REGION_COUNTS
{
    LONG Apc;
    LONG Boost;
    LONG QoSBoost;
    LONG Throttle;
} REGION_COUNTS;

static REGION_COUNTS Base;

static
REGION_COUNTS
ReadCounts(VOID)
{
    PETHREAD Thread = PsGetCurrentThread();
    REGION_COUNTS Counts;

    Counts.Apc = Thread->Tcb.KernelApcDisable - Base.Apc;
    Counts.Boost = (LONG)Thread->IoBoostCount - Base.Boost;
    Counts.QoSBoost = (LONG)Thread->IoQoSBoostCount - Base.QoSBoost;
    Counts.Throttle = (LONG)Thread->IoQoSThrottleCount - Base.Throttle;
    return Counts;
}

#define CheckCounts(Step, ExpectedApc, ExpectedBoost) do                         \
{                                                                               \
    REGION_COUNTS Now = ReadCounts();                                           \
    ok(Now.Apc == (ExpectedApc), "%s: kernel APC disable %ld, expected %ld\n",  \
       Step, Now.Apc, (LONG)(ExpectedApc));                                     \
    ok(Now.Boost == (ExpectedBoost), "%s: I/O boost count %ld, expected %ld\n", \
       Step, Now.Boost, (LONG)(ExpectedBoost));                                 \
    ok(Now.QoSBoost == 0, "%s: QoS boost count %ld\n", Step, Now.QoSBoost);     \
    ok(Now.Throttle == 0, "%s: QoS throttle count %ld\n", Step, Now.Throttle);  \
} while (0)

static
VOID
Rebalance(VOID)
{
    REGION_COUNTS Now;
    ULONG Round;

    for (Round = 0; Round < 4; Round++)
    {
        Now = ReadCounts();
        if (Now.Boost <= 0)
            break;
        PsLeavePriorityRegion();
    }
    for (Round = 0; Round < 4; Round++)
    {
        Now = ReadCounts();
        if (Now.Apc < 0)
            KeLeaveCriticalRegion();
        else if (Now.Apc > 0)
            KeEnterCriticalRegion();
        else
            break;
    }
}

static
VOID
NTAPI
PriorityRegionSharedThread(
    _In_ PVOID Context)
{
    PETHREAD Thread = PsGetCurrentThread();
    PVOID Win32Thread;

    UNREFERENCED_PARAMETER(Context);

    Base.Apc = Thread->Tcb.KernelApcDisable;
    Base.Boost = (LONG)Thread->IoBoostCount;
    Base.QoSBoost = (LONG)Thread->IoQoSBoostCount;
    Base.Throttle = (LONG)Thread->IoQoSThrottleCount;
    ok_eq_long(Base.Apc, 0L);
    ok_eq_long(Base.Boost, 0L);
    ExInitializeResourceLite(&Resource);

    PsEnterPriorityRegion();
    CheckCounts("PsEnterPriorityRegion", 0, 1);
    KeEnterCriticalRegion();
    KeLeaveCriticalRegion();
    CheckCounts("a nested critical region", 0, 1);
    PsLeavePriorityRegion();
    CheckCounts("PsLeavePriorityRegion", 0, 0);
    Rebalance();

    Win32Thread = ExEnterPriorityRegionAndAcquireResourceShared(&Resource);
    ok_eq_pointer(Win32Thread, PsGetCurrentThreadWin32Thread());
    CheckCounts("ExEnterPriorityRegionAndAcquireResourceShared", -1, 1);
    ok_eq_ulong(ExIsResourceAcquiredSharedLite(&Resource), 1UL);
    ok_bool_false(ExIsResourceAcquiredExclusiveLite(&Resource), "the resource is held exclusive");
    ExReleaseResourceAndLeaveCriticalRegion(&Resource);
    CheckCounts("ExReleaseResourceAndLeaveCriticalRegion", 0, 1);
    ok_eq_ulong(ExIsResourceAcquiredSharedLite(&Resource), 0UL);
    PsLeavePriorityRegion();
    CheckCounts("PsLeavePriorityRegion after the resource", 0, 0);
    Rebalance();

    ExDeleteResourceLite(&Resource);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

START_TEST(ExPriorityRegionShared)
{
    HANDLE ThreadHandle;
    PVOID Thread;
    NTSTATUS Status;

    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, PriorityRegionSharedThread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, &Thread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ZwClose(ThreadHandle);
    if (!NT_SUCCESS(Status))
        return;

    Status = KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ObDereferenceObject(Thread);
}
