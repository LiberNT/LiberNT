/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     BTHUSB keeps three reads pending on the event pipe and on the ACL pipe
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bluetooth/bthusb/usb.c"
#include <hostrt.h>

#define PIPE_EVENT ((USBD_PIPE_HANDLE)(ULONG_PTR)0x81)
#define PIPE_ACL   ((USBD_PIPE_HANDLE)(ULONG_PTR)0x82)

static ULONG Pending[2];
static PIRP LastIrp[2];

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag) { (void)PoolType; (void)Tag; return calloc(1, NumberOfBytes); }
VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag) { (void)Tag; free(P); }
PIRP NTAPI IoAllocateIrp(CCHAR StackSize, BOOLEAN ChargeQuota) { (void)ChargeQuota; return HostAllocateIrp(StackSize); }
VOID NTAPI IoFreeIrp(PIRP Irp) { free(Irp); }
VOID NTAPI IoReuseIrp(PIRP Irp, NTSTATUS Status) { Irp->IoStatus.Status = Status; }

/* The bus driver holds every read until the test completes it */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PURB Urb = IoGetNextIrpStackLocation(Irp)->Parameters.Others.Argument1;
    ULONG Pipe = Urb->UrbBulkOrInterruptTransfer.PipeHandle == PIPE_ACL;

    (void)DeviceObject;
    HOST_CHECK(Urb->UrbHeader.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER);
    HOST_CHECK(Pipe || Urb->UrbBulkOrInterruptTransfer.PipeHandle == PIPE_EVENT);
    HOST_CHECK(Urb->UrbBulkOrInterruptTransfer.TransferFlags & USBD_TRANSFER_DIRECTION_IN);
    HOST_CHECK(Urb->UrbBulkOrInterruptTransfer.TransferBufferLength != 0);
    Pending[Pipe]++;
    LastIrp[Pipe] = Irp;
    return STATUS_PENDING;
}

int main(void)
{
    static BTHUSB_DEVICE Dev;
    static DEVICE_OBJECT Lower;
    ULONG Pipe;

    Lower.StackSize = 2;
    Dev.LowerDeviceObject = &Lower;
    Dev.EventPipe = PIPE_EVENT;
    Dev.AclInPipe = PIPE_ACL;
    Dev.EventPacketSize = 16;
    KeInitializeEvent(&Dev.IoDrained, NotificationEvent, TRUE);
    HOST_CHECK(NT_SUCCESS(BthUsbStartReads(&Dev)));
    HOST_CHECK_MSG(Pending[0] == 3, "%u reads wait on the event pipe", Pending[0]);
    HOST_CHECK_MSG(Pending[1] == 3, "%u reads wait on the ACL pipe", Pending[1]);
    HOST_CHECK_MSG((ULONG)Dev.ReadsOutstanding == Pending[0] + Pending[1], "%d reads are counted", (int)Dev.ReadsOutstanding);

    for (Pipe = 0; Pipe < 2; Pipe++)
    {
        PIRP Irp = LastIrp[Pipe];
        PBTHUSB_READ Read = IoGetNextIrpStackLocation(Irp)->Context;
        ULONG Before = Pending[Pipe]--;

        Irp->IoStatus.Status = STATUS_SUCCESS;
        Read->Urb.UrbBulkOrInterruptTransfer.TransferBufferLength = 0;
        HOST_CHECK(BthUsbReadComplete(NULL, Irp, Read) == STATUS_MORE_PROCESSING_REQUIRED);
        HOST_CHECK_MSG(Pending[Pipe] == Before, "%u of %u reads wait on pipe %u after one completed", Pending[Pipe], Before, Pipe);
    }
    return HOST_CHECK_DONE();
}
