/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An engine queues as many packets to the hardware as its driver allows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgmms2/scheduler_core.c"
#include "drivers/directx/dxgmms2/scheduler.c"
#include <windef.h>
#include <d3dkmddi.h>
#include <hostrt.h>

#define DEFAULT_PACKETS 2
#define PACKETS 40

static DXGMMS2_ADAPTER_CONTEXT Context;

PDXGMMS2_ADAPTER_CONTEXT
Dxgmms2ReferenceAdapterContext(DXGMMS2_ADAPTER_HANDLE Handle)
{
    return (PDXGMMS2_ADAPTER_CONTEXT)Handle;
}

VOID
Dxgmms2DereferenceAdapterContext(PDXGMMS2_ADAPTER_CONTEXT Adapter)
{
    UNREFERENCED_PARAMETER(Adapter);
}

static BOOLEAN
Dispatch(DXGMMS2_SCHEDULER_INTERFACE_V1 *Scheduler, ULONG Engine, PULONG Fence)
{
    DXGMMS2_SCHEDULER_CLAIM_V1 Claim;

    RtlZeroMemory(&Claim, sizeof(Claim));
    Claim.Size = sizeof(Claim);
    Claim.Version = DXGMMS2_SCHEDULER_VERSION_1;
    if (!NT_SUCCESS(Scheduler->ClaimNextPacket(Scheduler->SchedulerHandle, Engine, &Claim)))
        return FALSE;
    HOST_CHECK(Scheduler->PublishDispatch(Scheduler->SchedulerHandle, Engine, Claim.ClaimToken) == STATUS_SUCCESS);
    HOST_CHECK(Scheduler->CompleteDispatch(Scheduler->SchedulerHandle, Engine, Claim.ClaimToken, STATUS_SUCCESS) == STATUS_SUCCESS);
    *Fence = Claim.SubmissionFenceId;
    return TRUE;
}

static VOID
Start(DXGMMS2_SCHEDULER_INTERFACE_V1 *Scheduler, ULONG Version, ULONG Cap)
{
    DXGK_VIDSCHCAPS Caps;

    RtlZeroMemory(&Context, sizeof(Context));
    Context.Signature = DXGMMS2_ADAPTER_SIGNATURE;
    Dxgmms2SchedulerInitializeContext(&Context);
    Caps.Value = 0;
    Caps.MultiEngineAware = 1;
    Caps.LowIrqlPreemptCommand = 1;
    Caps.HwQueuePacketCap = Cap;
    Context.MiniportDdiVersion = Version;
    Context.SchedulingCaps = Caps.Value;
    HOST_CHECK(Dxgmms2SchedulerStartAdapter(&Context, 2) == STATUS_SUCCESS);
    RtlZeroMemory(Scheduler, sizeof(*Scheduler));
    Scheduler->Size = DXGMMS2_SCHEDULER_INTERFACE_V1_SIZE;
    Scheduler->Version = DXGMMS2_SCHEDULER_VERSION_1;
    HOST_CHECK(Dxgmms2QuerySchedulerInterface((DXGMMS2_ADAPTER_HANDLE)&Context, Scheduler) == STATUS_SUCCESS);
}

static VOID
CheckOldest(DXGMMS2_SCHEDULER_INTERFACE_V1 *Scheduler, ULONG Expected)
{
    ULONG Engine, Fence;
    ULONGLONG Cookie;

    HOST_CHECK(Scheduler->GetOldestDispatched(Scheduler->SchedulerHandle, &Engine, &Fence, &Cookie));
    HOST_CHECK(Engine == 0);
    HOST_CHECK_MSG(Fence == Expected, "a hang is blamed on packet %u, expected %u", Fence, Expected);
    HOST_CHECK(Scheduler->GetOldestDispatchedOnEngine(Scheduler->SchedulerHandle, 0, &Fence, &Cookie));
    HOST_CHECK(Fence == Expected);
    HOST_CHECK(Cookie == Expected);
}

static VOID
CheckRetired(DXGMMS2_SCHEDULER_INTERFACE_V1 *Scheduler, ULONG First, ULONG Expected, BOOLEAN Completed)
{
    DXGMMS2_SCHEDULER_RETIREMENT_V1 Records[PACKETS];
    ULONG Count, Index;

    HOST_CHECK(NT_SUCCESS(Scheduler->DrainRetirements(Scheduler->SchedulerHandle, Records, RTL_NUMBER_OF(Records), &Count)));
    HOST_CHECK_MSG(Count == Expected, "%u packets were given back, expected %u", Count, Expected);
    for (Index = 0; Index < Count; Index++)
    {
        HOST_CHECK(Records[Index].PacketCookie == First + Index);
        HOST_CHECK((Records[Index].Reason == Dxgmms2RetireCompleted) == Completed);
    }
}

/* Packet 3 is a paging packet; packets 1 to 20 belong to owner 7, the others to owner 8 */
static VOID
CheckManyInFlight(VOID)
{
    DXGMMS2_SCHEDULER_INTERFACE_V1 Scheduler;
    DXGMMS2_SCHEDULER_ADMIT_INFO_V1 Info;
    DXGMMS2_SCHEDULER_RETIREMENT_V1 Records[PACKETS];
    ULONGLONG Cookies[PACKETS];
    ULONG Index, Count, Fence;

    Start(&Scheduler, DXGKDDI_INTERFACE_VERSION_WDDM3_0, 15);
    for (Index = 1; Index <= PACKETS; Index++)
    {
        RtlZeroMemory(&Info, sizeof(Info));
        Info.Size = DXGMMS2_SCHEDULER_ADMIT_INFO_V1_SIZE;
        Info.Version = DXGMMS2_SCHEDULER_VERSION_1;
        Info.PacketCookie = Index;
        Info.OwnerCookie = Index <= 20 ? 7 : 8;
        Info.Priority = Index == 30 ? 10 : 0;
        Info.Flags = Index == 3 ? DXGMMS2_SCHEDULER_ADMIT_PAGING : 0;
        HOST_CHECK(Scheduler.AdmitPacket(Scheduler.SchedulerHandle, &Info, &Fence) == STATUS_SUCCESS);
    }
    for (Index = 1; Index <= 15; Index++)
    {
        HOST_CHECK(Dispatch(&Scheduler, 0, &Fence));
        HOST_CHECK(Fence == Index);
    }
    CheckOldest(&Scheduler, 1);
    CheckRetired(&Scheduler, 0, 0, TRUE);

    HOST_CHECK(NT_SUCCESS(Scheduler.NotifyCompletion(Scheduler.SchedulerHandle, 0, 5)));
    CheckRetired(&Scheduler, 1, 5, TRUE);
    CheckOldest(&Scheduler, 6);

    /* Work at the hardware stays until it finishes, also when its owner goes away */
    HOST_CHECK(NT_SUCCESS(Scheduler.CancelOwnerPackets(Scheduler.SchedulerHandle, 7, STATUS_CANCELLED)));
    CheckRetired(&Scheduler, 16, 5, FALSE);
    CheckOldest(&Scheduler, 6);

    HOST_CHECK(Scheduler.ResetDispatched(Scheduler.SchedulerHandle, 0, Cookies, RTL_NUMBER_OF(Cookies), &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == 10);
    for (Index = 0; Index < Count; Index++)
        HOST_CHECK(Cookies[Index] == 6 + Index);
    HOST_CHECK(!Scheduler.GetOldestDispatchedOnEngine(Scheduler.SchedulerHandle, 0, &Fence, &Cookies[0]));
    for (Index = 6; Index <= 25; Index++)
    {
        if (Index >= 16 && Index <= 20)
            continue;
        HOST_CHECK(Dispatch(&Scheduler, 0, &Fence));
        HOST_CHECK_MSG(Fence == Index, "after a reset packet %u runs, expected %u", Fence, Index);
    }
    HOST_CHECK(!Dispatch(&Scheduler, 0, &Fence));

    HOST_CHECK(NT_SUCCESS(Scheduler.NotifyCompletion(Scheduler.SchedulerHandle, 0, 25)));
    for (Index = 26; Index <= PACKETS; Index++)
    {
        HOST_CHECK(Dispatch(&Scheduler, 0, &Fence));
        HOST_CHECK(Fence == Index);
    }
    HOST_CHECK(!Scheduler.IsIdle(Scheduler.SchedulerHandle));
    HOST_CHECK(NT_SUCCESS(Scheduler.NotifyCompletion(Scheduler.SchedulerHandle, 0, PACKETS)));
    HOST_CHECK(NT_SUCCESS(Scheduler.DrainRetirements(Scheduler.SchedulerHandle, Records, RTL_NUMBER_OF(Records), &Count)));
    HOST_CHECK(Count == PACKETS - 10);
    HOST_CHECK(Scheduler.IsIdle(Scheduler.SchedulerHandle));
}

static VOID
CheckCap(ULONG Version, ULONG Cap, ULONG Expected)
{
    DXGMMS2_SCHEDULER_INTERFACE_V1 Scheduler;
    DXGMMS2_SCHEDULER_ADMIT_INFO_V1 Info;
    ULONG Engine, Index, Count, Fence;

    Start(&Scheduler, Version, Cap);
    for (Engine = 0; Engine < 2; Engine++)
    {
        for (Index = 1; Index <= PACKETS; Index++)
        {
            RtlZeroMemory(&Info, sizeof(Info));
            Info.Size = DXGMMS2_SCHEDULER_ADMIT_INFO_V1_SIZE;
            Info.Version = DXGMMS2_SCHEDULER_VERSION_1;
            Info.NodeOrdinal = Engine;
            Info.EngineOrdinal = Engine;
            Info.PacketCookie = Engine * 1000 + Index;
            Info.OwnerCookie = 7;
            HOST_CHECK(Scheduler.AdmitPacket(Scheduler.SchedulerHandle, &Info, &Fence) == STATUS_SUCCESS);
            HOST_CHECK(Fence == Index);
        }
        for (Count = 0; Dispatch(&Scheduler, Engine, &Fence); Count++)
            HOST_CHECK(Fence == Count + 1);
        HOST_CHECK_MSG(Count == Expected, "version 0x%x, cap %u, engine %u: %u packets at the hardware, expected %u",
           Version, Cap, Engine, Count, Expected);

        /* Each finished packet frees one place */
        for (Index = Count; Index < PACKETS; Index++)
        {
            Scheduler.NotifyCompletion(Scheduler.SchedulerHandle, Engine, Index - Count + 1);
            HOST_CHECK_MSG(Dispatch(&Scheduler, Engine, &Fence), "no place after packet %u finished", Index - Count + 1);
            HOST_CHECK(Fence == Index + 1);
            HOST_CHECK_MSG(!Dispatch(&Scheduler, Engine, &Fence), "more than %u packets at the hardware", Count);
        }
    }
}

int
main(void)
{
    ULONG Cap;

    CheckCap(DXGKDDI_INTERFACE_VERSION_WDDM2_3, 0, DEFAULT_PACKETS);
    for (Cap = 1; Cap <= 15; Cap++)
        CheckCap(DXGKDDI_INTERFACE_VERSION_WDDM2_3, Cap, Cap);
    CheckCap(DXGKDDI_INTERFACE_VERSION_WDDM3_0, 15, 15);
    /* These bits are reserved before WDDM 2.3 */
    CheckCap(DXGKDDI_INTERFACE_VERSION_WDDM2_0, 15, DEFAULT_PACKETS);
    CheckManyInFlight();
    return HOST_CHECK_DONE();
}
