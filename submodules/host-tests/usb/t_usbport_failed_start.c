/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB host controller that fails to start is cleaned up without touching what was never set up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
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
static int Puts, UnsetEvents, Callbacks;
static PKDPC TimerDpc;
static BOOLEAN HasThread, HasCallbacks;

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

BOOLEAN NTAPI KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
{
    TimerDpc = Dpc;
    return FALSE;
}

static VOID NTAPI CountCallback(PVOID MiniPortExtension, PVOID Context)
{
    Callbacks++;
}

/* The miniport asks for a callback. FALSE when the driver does not take the request */
static BOOLEAN RunCallback(VOID)
{
    ULONG Port = 1;
    int Before = Callbacks;
    KIRQL OldIrql;

    TimerDpc = NULL;
    USBPORT_RequestAsyncCallback(Controller.MiniPort, 10, &Port, sizeof(Port), CountCallback);
    if (TimerDpc)
    {
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        TimerDpc->DeferredRoutine(TimerDpc, TimerDpc->DeferredContext, NULL, NULL);
        KeLowerIrql(OldIrql);
    }
    return Callbacks == Before + 1;
}

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                                    HANDLE ProcessHandle, PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine,
                                    PVOID StartContext)
{
    *ThreadHandle = (HANDLE)(ULONG_PTR)0x1234;
    return HasThread ? STATUS_SUCCESS : STATUS_NO_MEMORY;
}

NTSTATUS NTAPI ZwWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER TimeOut)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT DeviceObject, DEVICE_REGISTRY_PROPERTY DeviceProperty, ULONG BufferLength,
                                   PVOID PropertyBuffer, PULONG ResultLength)
{
    *(PULONG)PropertyBuffer = 0;
    return STATUS_SUCCESS;
}

/* The start reads its options after it has set up the controller. There is no memory for what comes next */
NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess, PHANDLE KeyHandle)
{
    HostPoolFailAfter = -1;
    HasCallbacks = RunCallback();
    HostPoolFailAfter = 0;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI IoCsqInitialize(PIO_CSQ Csq, PIO_CSQ_INSERT_IRP InsertIrp, PIO_CSQ_REMOVE_IRP RemoveIrp, PIO_CSQ_PEEK_NEXT_IRP PeekNextIrp,
                               PIO_CSQ_ACQUIRE_LOCK AcquireLock, PIO_CSQ_RELEASE_LOCK ReleaseLock,
                               PIO_CSQ_COMPLETE_CANCELED_IRP CompleteCanceledIrp)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context,
                                      PVOID Environment)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS NTAPI BusPnp(PDEVICE_OBJECT Device, PIRP Irp)
{
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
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
    static DRIVER_OBJECT Bus;
    static DEVICE_OBJECT Fdo, Pdo;
    PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
    NTSTATUS Status;

    RtlZeroMemory(&Controller, sizeof(Controller));
    Fdo.DeviceExtension = Extension;
    Extension->CommonExtension.SelfDevice = &Fdo;
    Extension->CommonExtension.LowerPdoDevice = &Pdo;
    Extension->CommonExtension.LowerDevice = &Pdo;
    Pdo.DriverObject = &Bus;
    Pdo.StackSize = 1;
    Bus.MajorFunction[IRP_MJ_PNP] = BusPnp;
    Extension->MiniPortExt = Controller.MiniPort;
    Extension->MiniPortInterface = &Interface;
    USBPORT_InitializeAsyncCallbacks(Extension);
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
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Status == Expected, "%s: the start returned 0x%08X", Failure, (unsigned)Status);
    HOST_CHECK_MSG(!UnsetEvents, "%s: the cleanup used an event %d times before it was initialized", Failure, UnsetEvents);
    HOST_CHECK_MSG(!RunCallback(), "%s: a callback runs after the cleanup", Failure);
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
    HasThread = TRUE;
    Start("no table of requests", &Dma, STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(HasCallbacks, "a controller that starts gets no callbacks");
    return HOST_CHECK_DONE();
}
