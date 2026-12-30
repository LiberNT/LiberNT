/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The command slots of a port, the requests that wait for one, and the time a command has
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "ataqueue.h"

/* FUNCTIONS ******************************************************************/

_Requires_lock_held_(PortData->QueueLock)
static
BOOLEAN
AtaPortClaimSlot(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_IO_CONTEXT Device = (PATAPORT_IO_CONTEXT)Request->Device;
    ULONG Slot, Candidates;
    LONG QueueDepth;

    if (PortData->QueueFlags & (PORT_QUEUE_FLAG_EXCLUSIVE_MODE | PORT_QUEUE_FLAG_STOPPED))
        return FALSE;

    if ((Request->Flags & REQUEST_EXCLUSIVE_ACCESS_FLAGS) && PortData->AllocatedSlots != 0)
        return FALSE;

    if (Request->Flags & REQUEST_FLAG_NCQ)
    {
        QueueDepth = (Device->TransportFlags & DEVICE_QUEUE_DEPTH_MASK) >> DEVICE_QUEUE_DEPTH_SHIFT;

        if (PortData->AllocatedSlots < 0 || PortData->AllocatedSlots >= QueueDepth)
            return FALSE;
    }
    else if (PortData->AllocatedSlots > 0)
    {
        return FALSE;
    }

    Candidates = PortData->FreeSlotsBitmap & ~(ULONG)((2ULL << PortData->LastUsedSlot) - 1);
    if (Candidates == 0)
        Candidates = PortData->FreeSlotsBitmap;

    if (!_BitScanForward(&Slot, Candidates))
        return FALSE;

    if (!PortData->AllocateSlot(PortData->ChannelContext, Request, TRUE))
        return FALSE;

    ASSERT(PortData->Slots[Slot] == NULL);

    if (Request->Flags & REQUEST_EXCLUSIVE_ACCESS_FLAGS)
        PortData->QueueFlags |= PORT_QUEUE_FLAG_EXCLUSIVE_MODE;

    if (Request->Flags & REQUEST_FLAG_NCQ)
        PortData->AllocatedSlots++;
    else
        PortData->AllocatedSlots--;

    Request->Slot = Slot;
    PortData->Slots[Slot] = Request;
    PortData->LastUsedSlot = Slot;
    PortData->FreeSlotsBitmap &= ~(1UL << Slot);
    PortData->TimerCount[Slot] = 0;
    PortData->ActiveTimersBitmap |= 1UL << Slot;

    return TRUE;
}

_Requires_lock_held_(PortData->QueueLock)
static
PATA_DEVICE_REQUEST
AtaPortClaimForWaiting(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATA_DEVICE_REQUEST Request;
    PATAPORT_IO_CONTEXT Device;

    if (IsListEmpty(&PortData->PortQueueList) || (PortData->QueueFlags & PORT_QUEUE_FLAG_STOPPED))
        return NULL;

    Request = CONTAINING_RECORD(RemoveHeadList(&PortData->PortQueueList), ATA_DEVICE_REQUEST, PortEntry);
    ASSERT_REQUEST(Request);

    if (!AtaPortClaimSlot(PortData, Request))
    {
        InsertTailList(&PortData->PortQueueList, &Request->PortEntry);
        return NULL;
    }

    Device = (PATAPORT_IO_CONTEXT)Request->Device;
    _InterlockedAnd(&Device->QueueFlags, ~QUEUE_FLAG_FROZEN_SLOT);

    return Request;
}

_Requires_lock_held_(((PATAPORT_IO_CONTEXT)Request->Device)->QueueLock)
BOOLEAN
AtaPortGetSlot(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_IO_CONTEXT Device = (PATAPORT_IO_CONTEXT)Request->Device;
    PATAPORT_PORT_DATA PortData = Device->PortData;
    BOOLEAN HasSlot;

    KeAcquireSpinLockAtDpcLevel(&PortData->QueueLock);

    HasSlot = AtaPortClaimSlot(PortData, Request);
    if (!HasSlot)
    {
        ASSERT(!(Device->QueueFlags & QUEUE_FLAG_FROZEN_SLOT));

        _InterlockedOr(&Device->QueueFlags, QUEUE_FLAG_FROZEN_SLOT);
        InsertTailList(&PortData->PortQueueList, &Request->PortEntry);
    }

    KeReleaseSpinLockFromDpcLevel(&PortData->QueueLock);

    return HasSlot;
}

/* A port is idle when every slot is free or holds a command that was paused */
_Requires_lock_held_(PortData->QueueLock)
static
BOOLEAN
AtaPortIsIdle(
    _In_ PATAPORT_PORT_DATA PortData)
{
    BOOLEAN Idle;
    KIRQL OldIrql;

    OldIrql = KeAcquireInterruptSpinLock(PortData->InterruptObject);
    Idle = AtaPortQueueEmpty(PortData);
    KeReleaseInterruptSpinLock(PortData->InterruptObject, OldIrql);

    return Idle;
}

_Requires_lock_held_(PortData->QueueLock)
static
VOID
AtaPortReportIdle(
    _In_ PATAPORT_PORT_DATA PortData)
{
    if (!(PortData->QueueFlags & PORT_QUEUE_FLAG_SIGNAL_STOP) || !AtaPortIsIdle(PortData))
        return;

    PortData->QueueFlags &= ~PORT_QUEUE_FLAG_SIGNAL_STOP;
    KeSetEvent(&PortData->QueueStoppedEvent, IO_NO_INCREMENT, FALSE);
}

PATA_DEVICE_REQUEST
AtaPortReleaseSlot(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_PORT_DATA PortData = ((PATAPORT_IO_CONTEXT)Request->Device)->PortData;
    PATA_DEVICE_REQUEST Waiting;
    ULONG SlotBit = 1UL << Request->Slot;

    KeAcquireSpinLockAtDpcLevel(&PortData->QueueLock);

    ASSERT(!(PortData->FreeSlotsBitmap & SlotBit));

    PortData->ActiveTimersBitmap &= ~SlotBit;
    PortData->FreeSlotsBitmap |= SlotBit;
    PortData->Slots[Request->Slot] = NULL;

    if (Request->Flags & REQUEST_FLAG_NCQ)
        PortData->AllocatedSlots--;
    else
        PortData->AllocatedSlots++;

    if (Request->Flags & REQUEST_EXCLUSIVE_ACCESS_FLAGS)
        PortData->QueueFlags &= ~PORT_QUEUE_FLAG_EXCLUSIVE_MODE;

    PortData->AllocateSlot(PortData->ChannelContext, Request, FALSE);

    Waiting = AtaPortClaimForWaiting(PortData);
    AtaPortReportIdle(PortData);

    KeReleaseSpinLockFromDpcLevel(&PortData->QueueLock);

    return Waiting;
}

PATA_DEVICE_REQUEST
AtaPortStartWaiting(
    _In_ PATAPORT_PORT_DATA PortData)
{
    PATA_DEVICE_REQUEST Request;

    KeAcquireSpinLockAtDpcLevel(&PortData->QueueLock);
    Request = AtaPortClaimForWaiting(PortData);
    KeReleaseSpinLockFromDpcLevel(&PortData->QueueLock);

    return Request;
}

_Requires_lock_held_(Device->QueueLock)
PATA_DEVICE_REQUEST
AtaPortTakeBack(
    _In_ PATAPORT_IO_CONTEXT Device)
{
    PATAPORT_PORT_DATA PortData = Device->PortData;
    PATA_DEVICE_REQUEST Request, Found = NULL;
    PLIST_ENTRY Entry;

    KeAcquireSpinLockAtDpcLevel(&PortData->QueueLock);

    if (Device->QueueFlags & QUEUE_FLAG_FROZEN_SLOT)
    {
        for (Entry = PortData->PortQueueList.Flink;
             Entry != &PortData->PortQueueList;
             Entry = Entry->Flink)
        {
            Request = CONTAINING_RECORD(Entry, ATA_DEVICE_REQUEST, PortEntry);
            ASSERT_REQUEST(Request);

            if (Request->Device != (PATA_IO_CONTEXT_COMMON)Device)
                continue;

            RemoveEntryList(Entry);
            _InterlockedAnd(&Device->QueueFlags, ~QUEUE_FLAG_FROZEN_SLOT);
            Found = Request;
            break;
        }

        ASSERT(Found != NULL);
    }

    KeReleaseSpinLockFromDpcLevel(&PortData->QueueLock);

    return Found;
}

/* For commands that were paused: they keep their slots, so none of them reports an idle port */
VOID
AtaPortCheckIdle(
    _In_ PATAPORT_PORT_DATA PortData)
{
    KeAcquireSpinLockAtDpcLevel(&PortData->QueueLock);
    AtaPortReportIdle(PortData);
    KeReleaseSpinLockFromDpcLevel(&PortData->QueueLock);
}

/* Waits for the commands under way and takes the slots over, until AtaPortResumeIo gives them back */
VOID
AtaPortStopQueue(
    _In_ PATAPORT_PORT_DATA PortData)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&PortData->QueueLock, &OldIrql);

    while (!AtaPortIsIdle(PortData))
    {
        KeClearEvent(&PortData->QueueStoppedEvent);
        PortData->QueueFlags |= PORT_QUEUE_FLAG_SIGNAL_STOP;

        KeReleaseSpinLock(&PortData->QueueLock, OldIrql);
        KeWaitForSingleObject(&PortData->QueueStoppedEvent, Executive, KernelMode, FALSE, NULL);
        KeAcquireSpinLock(&PortData->QueueLock, &OldIrql);
    }

    PortData->QueueFlags |= PORT_QUEUE_FLAG_STOPPED;

    KeReleaseSpinLock(&PortData->QueueLock, OldIrql);
}

VOID
NTAPI
AtaPortIoTimer(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PATAPORT_PORT_DATA PortData = Context;
    ULONG Slot, Running;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    KeAcquireSpinLockAtDpcLevel(&PortData->QueueLock);

    for (Running = PortData->ActiveTimersBitmap; Running != 0; Running &= Running - 1)
    {
        _BitScanForward(&Slot, Running);

        if (PortData->TimerCount[Slot] <= 0)
            continue;

        PortData->TimerCount[Slot]--;
        if (PortData->TimerCount[Slot] != 0)
            continue;

        OldIrql = KeAcquireInterruptSpinLock(PortData->InterruptObject);
        if (PortData->ActiveSlotsBitmap & (1UL << Slot))
            AtaPortTimeout(PortData, Slot);
        KeReleaseInterruptSpinLock(PortData->InterruptObject, OldIrql);
    }

    KeReleaseSpinLockFromDpcLevel(&PortData->QueueLock);
}
