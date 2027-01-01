/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB network adapter that is gone is not asked for data again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbrndis/rndisusb.c"
#include <hostrt.h>

#define MANY 50

static RNDIS_ADAPTER Adapter;
static ULONG Requests;
static NTSTATUS Answer;

VOID RndisDecrementPendingIo(PRNDIS_ADAPTER Owner)
{
    HOST_CHECK(Owner == &Adapter && InterlockedDecrement(&Adapter.PendingIoCount) == 0);
}

/* The bus ends the request before it returns */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    PURB Urb = Stack->Parameters.Others.Argument1;

    HOST_CHECK(DeviceObject == Adapter.LowerDeviceObject && Stack->CompletionRoutine);
    Requests++;
    Urb->UrbBulkOrInterruptTransfer.TransferBufferLength = 0;
    Urb->UrbHeader.Status = NT_SUCCESS(Answer) ? USBD_STATUS_SUCCESS : USBD_STATUS_DEVICE_GONE;
    Irp->IoStatus.Status = Answer;
    HOST_CHECK(Stack->CompletionRoutine(NULL, Irp, Stack->Context) == STATUS_MORE_PROCESSING_REQUIRED);
    return Answer;
}

static VOID Start(NTSTATUS Status)
{
    static DEVICE_OBJECT Bus;
    static UCHAR Data[64];

    memset(&Adapter, 0, sizeof(Adapter));
    Bus.StackSize = 1;
    Adapter.LowerDeviceObject = &Bus;
    Adapter.InterruptEndpoint.PipeHandle = Adapter.BulkInEndpoint.PipeHandle = &Bus;
    Adapter.InterruptBuffer = Adapter.RxHot.RxBuffer = (PVOID)Data;
    Adapter.InterruptBufferLength = Adapter.RxHot.RxBufferSize = sizeof(Data);
    NdisAllocateSpinLock(&Adapter.InterruptLock);
    NdisAllocateSpinLock(&Adapter.RxLock);
    RndisInitializeInterruptDpc(&Adapter);
    RndisInitializeRxDpc(&Adapter);
    Answer = Status;
    Requests = 0;
}

static VOID Check(NTSTATUS Status, ULONG Interrupts, ULONG Reads)
{
    ULONG i;

    Start(Status);
    RndisUsbSubmitInterruptRead(&Adapter);
    for (i = 0; i < MANY - 1 && Adapter.InterruptResubmitDpc.DpcData; i++)
        HostRunDpc(&Adapter.InterruptResubmitDpc);
    HOST_CHECK_MSG(Requests == Interrupts, "0x%08x: %u requests for a notification, not %u", (unsigned)Status, (unsigned)Requests, (unsigned)Interrupts);

    Start(Status);
    RndisUsbSubmitBulkRead(&Adapter);
    for (i = 0; i < MANY - 1 && HostTimerSet(&Adapter.RxDelayTimer); i++)
    {
        HostExpireTimer(&Adapter.RxDelayTimer);
        HostRunDpc(&Adapter.RxDelayDpc);
    }
    HOST_CHECK_MSG(Requests == Reads && !Adapter.RxResubmitDpc.DpcData, "0x%08x: %u requests for data, not %u", (unsigned)Status, (unsigned)Requests,
                   (unsigned)Reads);
    HOST_CHECK(!HostTimerSet(&Adapter.RxBackoffTimer) || Reads != 1);
}

int main(void)
{
    Check(STATUS_NO_SUCH_DEVICE, 1, 1);
    Check(STATUS_DEVICE_NOT_CONNECTED, 1, 1);
    Check(STATUS_SUCCESS, MANY, MANY);
    return HOST_CHECK_DONE();
}
