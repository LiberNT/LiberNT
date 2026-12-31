/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB host controller that fails to start is cleaned up without touching what was never set up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/usbport.c"
#include "drivers/usb/usbport/buffer.c"
#include "drivers/usb/usbport/bounce.c"
#include "drivers/usb/usbport/transfer.c"
#include "drivers/usb/usbport/map.c"
#include "drivers/usb/usbport/timer.c"
#include "drivers/usb/usbport/ttclear.c"
#include "drivers/usb/usbport/idle.c"
#include "drivers/usb/usbport/companion.c"
#include "drivers/usb/usbport/interrupt.c"
#include "drivers/usb/usbport/worker.c"
#include "usbport_endpoint.h"
#include "drivers/usb/usbport/pnp.c"
#include "drivers/usb/usbport/debug.c"
#include <hostrt.h>

static struct
{
    USBPORT_DEVICE_EXTENSION Extension;
    UCHAR MiniPort[64];
} Controller;
static PDMA_ADAPTER Adapter;
static int Puts, UnsetEvents;

/* The kernel walks the wait list of an event, which KeInitializeEvent sets up */
static VOID CheckEvent(PVOID Object)
{
    UnsetEvents += !((PKEVENT)Object)->Header.WaitListHead.Flink;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    CheckEvent(Event);
    Event->Header.SignalState = 1;
    return 0;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    CheckEvent(Object);
    return STATUS_SUCCESS;
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG MajorFunction, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER StartingOffset, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    return NULL;
}

PDMA_ADAPTER NTAPI IoGetDmaAdapter(PDEVICE_OBJECT PhysicalDeviceObject, PDEVICE_DESCRIPTION DeviceDescription,
                                   PULONG NumberOfMapRegisters)
{
    return Adapter;
}

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                                    HANDLE ProcessHandle, PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine,
                                    PVOID StartContext)
{
    return STATUS_NO_MEMORY;
}

static VOID NTAPI PutDmaAdapter(PDMA_ADAPTER DmaAdapter)
{
    PUSBPORT_KEPT_BUFFERS Kept = Controller.Extension.KeptBuffers;

    HOST_CHECK_MSG(Kept[0].List.Flink == &Kept[0].List && Kept[1].List.Flink == &Kept[1].List, "the lists of buffers are not set up");
    Puts++;
}

static VOID Start(const char *Failure, PDMA_ADAPTER Dma, NTSTATUS Expected)
{
    static USBPORT_MINIPORT_INTERFACE Interface;
    static DEVICE_OBJECT Fdo, Pdo;
    PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
    NTSTATUS Status;

    RtlZeroMemory(&Controller, sizeof(Controller));
    Fdo.DeviceExtension = Extension;
    Extension->CommonExtension.SelfDevice = &Fdo;
    Extension->CommonExtension.LowerPdoDevice = &Pdo;
    Extension->MiniPortExt = Controller.MiniPort;
    Extension->MiniPortInterface = &Interface;
    InitializeListHead(&Extension->EndpointList);
    InitializeListHead(&Extension->MapTransferList);
    InitializeListHead(&Extension->Aux.TransportRegistrationList);
    InitializeListHead(&Extension->Aux.TimeSyncTrackingList);
    Adapter = Dma;
    Puts = UnsetEvents = 0;
    _SEH2_TRY
    {
        Status = USBPORT_StartDevice(&Fdo, &Extension->UsbPortResources);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    HOST_CHECK_MSG(Status == Expected, "%s: the start returned 0x%08X", Failure, (unsigned)Status);
    HOST_CHECK_MSG(!UnsetEvents, "%s: the cleanup used an event %d times before it was initialized", Failure, UnsetEvents);
    HOST_CHECK_MSG(Puts == (Dma ? 1 : 0) && !Extension->DmaAdapter, "%s: the DMA adapter was given back %d times", Failure,
                   Puts);
}

int main(void)
{
    static DMA_OPERATIONS Operations = { .Size = FIELD_OFFSET(DMA_OPERATIONS, GetDmaAdapterInfo),
                                         .PutDmaAdapter = PutDmaAdapter };
    static DMA_ADAPTER Dma = { .Version = 1, .Size = sizeof(Dma), .DmaOperations = &Operations };

    Start("no DMA adapter", NULL, STATUS_INSUFFICIENT_RESOURCES);
    Start("no worker thread", &Dma, STATUS_NO_MEMORY);
    return HOST_CHECK_DONE();
}
