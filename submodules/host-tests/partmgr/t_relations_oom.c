/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bus relations that cannot be allocated are failed without reading the IRP after its completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/partmgr/partmgr.c"
#include <hostrt.h>

static int Completions, Forwarded;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    return NULL;
}

NTSTATUS IssueSyncIoControlRequest(UINT32 IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                   ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                   BOOLEAN InternalDeviceIoControl)
{
    return STATUS_INSUFFICIENT_RESOURCES;
}

/* A completed IRP belongs to its owner again, who may already have changed it */
VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Completions++;
    Irp->IoStatus.Status = (NTSTATUS)0x12345678;
}

NTSTATUS NTAPI ForwardIrpAndForget(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    Forwarded++;
    return STATUS_SUCCESS;
}

int main(void)
{
    static FDO_EXTENSION Fdo;
    static DEVICE_OBJECT Lower;
    static IRP Irp;
    static IO_STACK_LOCATION Stack[2];
    NTSTATUS Status;

    Fdo.EnumeratedPartitionsTotal = 2;
    Fdo.LowerDevice = &Lower;
    KeInitializeEvent(&Fdo.SyncEvent, SynchronizationEvent, TRUE);
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[1];
    Irp.StackCount = 2;
    Irp.CurrentLocation = 2;
    Stack[1].Parameters.QueryDeviceRelations.Type = BusRelations;
    Status = FdoHandleDeviceRelations(&Fdo, &Irp);
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "bus relations that cannot be allocated returned 0x%08x", Status);
    HOST_CHECK_MSG(Completions == 1 && Forwarded == 0, "bus relations that cannot be allocated were not completed once");
    return HOST_CHECK_DONE();
}
