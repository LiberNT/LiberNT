/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A LAN95xx USB network adapter that is gone is not asked for data again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/smsc95xx/smsc95xx.c"
#include <hostrt.h>

#define MANY 50

static SMSC_ADAPTER Adapter;
static UCHAR Data[0x10000];
static ULONG Requests;
static NTSTATUS Answer;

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

    memset(&Adapter, 0, sizeof(Adapter));
    Bus.StackSize = 1;
    Adapter.LowerDeviceObject = &Bus;
    Adapter.InterruptIn.PipeHandle = Adapter.BulkIn.PipeHandle = &Bus;
    Adapter.InterruptBuffer = Adapter.RxBuffer = Data;
    KeInitializeEvent(&Adapter.RemoveEvent, NotificationEvent, TRUE);
    NdisAllocateSpinLock(&Adapter.StateLock);
    KeInitializeDpc(&Adapter.RxResubmitDpc, SmscRxResubmitDpc, &Adapter);
    KeInitializeDpc(&Adapter.InterruptResubmitDpc, SmscInterruptResubmitDpc, &Adapter);
    Answer = Status;
    Requests = 0;
}

static VOID Check(NTSTATUS Status, ULONG Expected)
{
    ULONG i;

    Start(Status);
    SmscStartInterruptRead(&Adapter);
    for (i = 0; i < MANY - 1 && Adapter.InterruptResubmitDpc.DpcData; i++)
        HostRunDpc(&Adapter.InterruptResubmitDpc);
    HOST_CHECK_MSG(Requests == Expected, "0x%08x: %u requests for the link state, not %u", (unsigned)Status, (unsigned)Requests, (unsigned)Expected);

    Start(Status);
    SmscStartBulkRead(&Adapter);
    for (i = 0; i < MANY - 1 && Adapter.RxResubmitDpc.DpcData; i++)
        HostRunDpc(&Adapter.RxResubmitDpc);
    HOST_CHECK_MSG(Requests == Expected, "0x%08x: %u requests for data, not %u", (unsigned)Status, (unsigned)Requests, (unsigned)Expected);
}

int main(void)
{
    Check(STATUS_NO_SUCH_DEVICE, 1);
    Check(STATUS_DEVICE_NOT_CONNECTED, 1);
    Check(STATUS_UNSUCCESSFUL, MANY);
    Check(STATUS_SUCCESS, MANY);
    return HOST_CHECK_DONE();
}
