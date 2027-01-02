/*
 * PROJECT:     LiberNT graphics kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start priority preemption on a software DMA engine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "../dxgmms2/priority_preemption.h"

static BOOLEAN
VidSchpPriorityEnabled(VOID)
{
    RTL_QUERY_REGISTRY_TABLE Query[2] = {0};
    ULONG Enabled = 1;
    ULONG Default = 1;

    PAGED_CODE();
    Query[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
    Query[0].Name = L"EnablePreemption";
    Query[0].EntryContext = &Enabled;
    Query[0].DefaultType = (REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_DWORD;
    Query[0].DefaultData = &Default;
    Query[0].DefaultLength = sizeof(Default);
    (VOID)RtlQueryRegistryValues(RTL_REGISTRY_CONTROL, L"GraphicsDrivers\\Scheduler", Query, NULL, NULL);
    return Enabled != 0;
}

static ULONG NTAPI
VidSchpPacketClass(_In_ ULONGLONG Cookie)
{
    PVIDSCH_DMA_PACKET Packet = VidSchpPacketFromCookie(Cookie);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Packet != NULL);
    if (!Packet->Device || !Packet->Context || !Packet->VirtualAddressing ||
        (Packet->SubmitFlags & VIDSCH_SUBMITFLAG_PAGING) || VidSchpPacketMustFail(Packet) ||
        ReadAcquire(&Packet->Faulted) || ReadAcquire(&Packet->FencePending))
        return MAXULONG;
    if (Packet->UnboundFence)
    {
        if (Packet->TrackerOwnsDmaBuffer)
            return MAXULONG;
        ASSERT(!Packet->TrackerReservation || Packet->Tracked);
        ASSERT(Packet->FenceIdentityReserved);
    }
    return (ULONG)ReadAcquire(&Packet->Device->PriorityClass);
}

static VOID
VidSchpCheckPriority(_In_ PVIDSCH_ENGINE Engine)
{
    PDXGKRNL_ADAPTER Adapter = Engine->Adapter;
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched = VidSchpScheduler(Adapter);
    DXGMMS2_PREEMPTION_STATE State = {0};
    DXGKARG_PREEMPTCOMMAND Args = {0};
    LARGE_INTEGER Zero = {0};
    NTSTATUS Status;
    KIRQL OldIrql;
    ULONG Node = Engine->SchedulerOrdinal;

    if (!Sched || !Engine->Scheduler || !Engine->Scheduler->BeginPreemption ||
        KeGetCurrentIrql() != PASSIVE_LEVEL || VidSchpReadState(Engine) != VidSchEngineRunning ||
        !VidSchpAcquireCall(Adapter))
        return;
    if (!DxgkAcquireKmdCall(Adapter))
    {
        VidSchpReleaseCall(Adapter);
        return;
    }

    DxgkEnterSchedulerClass(Adapter);
    /* A context worker holds StreamAdmissionMutex, opposite the admission order. */
    if (KeWaitForSingleObject(&Adapter->SubmissionOrderMutex, Executive, KernelMode, FALSE, &Zero) != STATUS_SUCCESS)
    {
        InterlockedExchange(&Adapter->RetryAfterSubmission, 1);
        if (KeWaitForSingleObject(&Adapter->SubmissionOrderMutex, Executive, KernelMode, FALSE, &Zero) != STATUS_SUCCESS)
        {
            DxgkLeaveSchedulerClass(Adapter);
            DxgkReleaseKmdCall(Adapter);
            VidSchpReleaseCall(Adapter);
            return;
        }
    }
    KeAcquireSpinLock(&Engine->QueueLock, &OldIrql);
    State.NodeOrdinal = Node;
    State.SchedulingCaps.Value = Adapter->SchedulingCaps.Value;
    State.PreemptionCaps = Engine->Scheduler->PreemptionCaps;
    State.SoftwareDma = TRUE;
    State.PreemptCommandAvailable = DXGK_CB_FULL(Adapter, DxgkDdiPreemptCommand) != NULL;
    State.PendingFenceId = (ULONG)ReadAcquire(&Engine->PendingPreemptionFenceId);
    State.Completing = ReadAcquire(&Engine->CompletionActive) || ReadAcquire(&Engine->CompletionPending);
    if (State.Completing)
        InterlockedExchange(&Engine->RetryAfterCompletion, 1);
    State.ResetHeld = VidSchpEngineHeldForReset(Engine);
    State.Stopping = ReadAcquire(&Adapter->VidSchStopping) ||
                     VidSchpReadSchedulerState(Engine->Scheduler) != VidSchSchedulerRunning;
    Args.PreemptionFenceId = Engine->Scheduler->BeginPreemption(Sched->SchedulerHandle, &State, VidSchpPacketClass);
    if (Args.PreemptionFenceId)
    {
        PDXGKRNL_NODE_STATISTICS Owner;

        ASSERT(VidSchpReadState(Engine) == VidSchEnginePreempting);
        ASSERT(!State.PendingFenceId);
        Args.NodeOrdinal = Node;
        Engine->PendingPreemptionEngineOrdinal = 0;
        Engine->CompletedPreemptionEngineOrdinal = 0;
        InterlockedExchange(&Engine->CompletedPreemptionFenceId, 0);
        KeResetEvent(&Engine->PreemptionCompletedEvent);
        Engine->PreserveFences = FALSE;
        Engine->PriorityRequest = Args.PreemptionFenceId;
        Engine->PriorityStart = KeQueryInterruptTime();
        InterlockedExchange(&Engine->PreemptionDdiState, 1);
        InterlockedExchange(&Engine->PendingPreemptionFenceId, (LONG)Args.PreemptionFenceId);
        Owner = VidSchpPacketOwnerNodeStatistics(Adapter, VidSchpFirstActivePacketLocked(Engine), Node);
        if (Owner)
            InterlockedIncrement64(&Owner->PreemptionsRequested);
        InterlockedIncrement64(&Adapter->NodeStatistics[Node].PreemptionsRequested);
    }
    KeReleaseSpinLock(&Engine->QueueLock, OldIrql);
    VidSchpReleaseSubmissionOrder(Adapter);
    if (Args.PreemptionFenceId)
    {
        KeRaiseIrql(VidSchPolicyPreemptCommandIrql((BOOLEAN)State.SchedulingCaps.LowIrqlPreemptCommand), &OldIrql);
        Status = DXGK_CB_FULL(Adapter, DxgkDdiPreemptCommand)(Adapter->MiniportDeviceContext, &Args);
        DxgkLeaveSchedulerClass(Adapter);
        KeLowerIrql(OldIrql);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_ERR("VidSch: priority preemption failed 0x%08lX node=%lu\n", Status, Node);
            KeBugCheckEx(0x119, 0x2, (ULONG_PTR)Status, (ULONG_PTR)&Args, (ULONG_PTR)Engine);
        }
        KeAcquireSpinLock(&Engine->QueueLock, &OldIrql);
        if (Engine->PriorityRequest == Args.PreemptionFenceId)
            InterlockedCompareExchange(&Engine->PreemptionDdiState, 2, 1);
        KeReleaseSpinLock(&Engine->QueueLock, OldIrql);
    }
    else
    {
        DxgkLeaveSchedulerClass(Adapter);
        if (State.Completing && !ReadAcquire(&Engine->CompletionActive) && !ReadAcquire(&Engine->CompletionPending) &&
            InterlockedExchange(&Engine->RetryAfterCompletion, 0))
            DxgkQueueEngineKick(Adapter);
    }
    DxgkReleaseKmdCall(Adapter);
    VidSchpReleaseCall(Adapter);
}
