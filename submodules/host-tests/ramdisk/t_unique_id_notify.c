/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A unique ID change notification cancelled before it is queued is completed, not marked pending
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/class/ramdisk/ramdisk.c"
#include <hostrt.h>

static int CancelLockHeld, RemoveLockHeld, Completions;
static PIRP CompletedWithRoutine;

VOID NTAPI IoAcquireCancelSpinLock(PKIRQL Irql)
{
    *Irql = PASSIVE_LEVEL;
    CancelLockHeld++;
}

VOID NTAPI IoReleaseCancelSpinLock(KIRQL Irql)
{
    CancelLockHeld--;
}

NTSTATUS NTAPI IoAcquireRemoveLockEx(PIO_REMOVE_LOCK RemoveLock, PVOID Tag, PCSTR File, ULONG Line, ULONG RemlockSize)
{
    RemoveLockHeld++;
    return STATUS_SUCCESS;
}

VOID NTAPI IoReleaseRemoveLockEx(PIO_REMOVE_LOCK RemoveLock, PVOID Tag, ULONG RemlockSize)
{
    RemoveLockHeld--;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    if (Irp->CancelRoutine)
        CompletedWithRoutine = Irp;
    Completions++;
}

static NTSTATUS Notify(PRAMDISK_DRIVE_EXTENSION Drive, PIRP Irp, BOOLEAN Cancelled)
{
    static DEVICE_OBJECT Device;
    static IO_STACK_LOCATION Stack[2];
    static UCHAR Input[FIELD_OFFSET(MOUNTDEV_UNIQUE_ID, UniqueId) + sizeof(GUID)];

    RtlZeroMemory(Drive, sizeof(*Drive));
    RtlZeroMemory(Irp, sizeof(*Irp));
    RtlZeroMemory(Stack, sizeof(Stack));
    RtlZeroMemory(Input, sizeof(Input));
    Drive->Type = RamdiskDrive;
    Device.DeviceExtension = Drive;
    ((PMOUNTDEV_UNIQUE_ID)Input)->UniqueIdLength = sizeof(GUID);
    Irp->AssociatedIrp.SystemBuffer = Input;
    Irp->Tail.Overlay.CurrentStackLocation = &Stack[1];
    Irp->Cancel = Cancelled;
    Stack[1].Parameters.DeviceIoControl.IoControlCode = IOCTL_MOUNTDEV_UNIQUE_ID_CHANGE_NOTIFY;
    Stack[1].Parameters.DeviceIoControl.InputBufferLength = sizeof(Input);
    CancelLockHeld = RemoveLockHeld = Completions = 0;
    CompletedWithRoutine = NULL;
    return RamdiskDeviceControl(&Device, Irp);
}

int main(void)
{
    RAMDISK_DRIVE_EXTENSION Drive;
    IRP Irp;
    NTSTATUS Status;

    Status = Notify(&Drive, &Irp, TRUE);
    HOST_CHECK_MSG(Status == STATUS_CANCELLED, "a cancelled notification returned 0x%08x", Status);
    HOST_CHECK_MSG(!(IoGetCurrentIrpStackLocation(&Irp)->Control & SL_PENDING_RETURNED),
                   "a cancelled notification was marked pending and completed");
    HOST_CHECK_MSG(Completions == 1 && Irp.IoStatus.Status == STATUS_CANCELLED, "a cancelled notification was not completed");
    HOST_CHECK_MSG(CompletedWithRoutine == NULL, "a cancelled notification was completed with its cancel routine set");
    HOST_CHECK_MSG(Drive.PendingUniqueIdNotifyIrp == NULL && RemoveLockHeld == 0 && CancelLockHeld == 0,
                   "a cancelled notification left a lock held or the request queued");

    Status = Notify(&Drive, &Irp, FALSE);
    HOST_CHECK_MSG(Status == STATUS_PENDING && (IoGetCurrentIrpStackLocation(&Irp)->Control & SL_PENDING_RETURNED),
                   "a notification was not queued");
    HOST_CHECK_MSG(Completions == 0 && Irp.CancelRoutine == RamdiskCancelUniqueIdNotify,
                   "a queued notification was completed or has no cancel routine");
    HOST_CHECK_MSG(Drive.PendingUniqueIdNotifyIrp == &Irp && RemoveLockHeld == 1 && CancelLockHeld == 0,
                   "a queued notification did not keep the remove lock");
    return HOST_CHECK_DONE();
}
