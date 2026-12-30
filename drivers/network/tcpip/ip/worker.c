/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Serialized network work and shutdown drain
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "precomp.h"

typedef struct _NETWORK_WORK
{
    LIST_ENTRY Entry;
    VOID (*Run)(PVOID);
    PVOID Context;
} NETWORK_WORK, *PNETWORK_WORK;

static LIST_ENTRY Ready, Priority;
static KSPIN_LOCK QueueLock;
static EX_RUNDOWN_REF Producers;
static NPAGED_LOOKASIDE_LIST WorkItems;
static KEVENT Wake;
static HANDLE Worker;
static BOOLEAN Stopping;

static VOID NTAPI
ProcessWork(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY);
    for (;;)
    {
        PLIST_ENTRY Queue;
        PNETWORK_WORK Item;
        KIRQL Irql;

        KeAcquireSpinLock(&QueueLock, &Irql);
        Queue = IsListEmpty(&Priority) ? &Ready : &Priority;
        if (IsListEmpty(Queue))
        {
            BOOLEAN Stop = Stopping;

            KeReleaseSpinLock(&QueueLock, Irql);
            if (Stop)
                break;
            KeWaitForSingleObject(&Wake, Executive, KernelMode, FALSE, NULL);
            continue;
        }
        Item = CONTAINING_RECORD(RemoveHeadList(Queue), NETWORK_WORK, Entry);
        KeReleaseSpinLock(&QueueLock, Irql);
        ASSERT(Item->Run);
        Item->Run(Item->Context);
        ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
        ExFreeToNPagedLookasideList(&WorkItems, Item);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

NTSTATUS
ChewInit(PDEVICE_OBJECT Device)
{
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device);
    ASSERT(!Worker);
    UNREFERENCED_PARAMETER(Device);
    InitializeListHead(&Ready);
    InitializeListHead(&Priority);
    KeInitializeSpinLock(&QueueLock);
    KeInitializeEvent(&Wake, SynchronizationEvent, FALSE);
    ExInitializeRundownProtection(&Producers);
    ExInitializeNPagedLookasideList(&WorkItems, NULL, NULL, 0, sizeof(NETWORK_WORK), WQ_CONTEXT_TAG, 0);
    Stopping = FALSE;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&Worker, SYNCHRONIZE, &Attributes, NULL, NULL, ProcessWork, NULL);
    if (!NT_SUCCESS(Status))
    {
        Worker = NULL;
        ExWaitForRundownProtectionRelease(&Producers);
        ExDeleteNPagedLookasideList(&WorkItems);
    }
    return Status;
}

VOID
ChewShutdown(VOID)
{
    NTSTATUS Status;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Worker);
    ExWaitForRundownProtectionRelease(&Producers);
    KeAcquireSpinLock(&QueueLock, &Irql);
    ASSERT(!Stopping);
    Stopping = TRUE;
    KeReleaseSpinLock(&QueueLock, Irql);
    KeSetEvent(&Wake, IO_NO_INCREMENT, FALSE);
    Status = ZwWaitForSingleObject(Worker, FALSE, NULL);
    ASSERT(Status == STATUS_SUCCESS);
    ZwClose(Worker);
    Worker = NULL;
    ASSERT(IsListEmpty(&Ready));
    ASSERT(IsListEmpty(&Priority));
    ExDeleteNPagedLookasideList(&WorkItems);
}

static BOOLEAN
QueueWork(PLIST_ENTRY Queue, VOID (*Run)(PVOID), PVOID Context)
{
    KIRQL Irql;
    PNETWORK_WORK Item;
    BOOLEAN Notify;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Run);
    if (!ExAcquireRundownProtection(&Producers))
        return FALSE;
    Item = ExAllocateFromNPagedLookasideList(&WorkItems);
    if (!Item)
    {
        ExReleaseRundownProtection(&Producers);
        return FALSE;
    }
    Item->Run = Run;
    Item->Context = Context;
    KeAcquireSpinLock(&QueueLock, &Irql);
    ASSERT(!Stopping);
    Notify = IsListEmpty(&Ready) && IsListEmpty(&Priority);
    InsertTailList(Queue, &Item->Entry);
    KeReleaseSpinLock(&QueueLock, Irql);
    if (Notify)
        KeSetEvent(&Wake, IO_NO_INCREMENT, FALSE);
    ExReleaseRundownProtection(&Producers);
    return TRUE;
}

BOOLEAN
ChewCreate(VOID (*Run)(PVOID), PVOID Context)
{
    return QueueWork(&Ready, Run, Context);
}

BOOLEAN
ChewCreateHighPriority(VOID (*Run)(PVOID), PVOID Context)
{
    return QueueWork(&Priority, Run, Context);
}
