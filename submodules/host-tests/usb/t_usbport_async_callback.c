/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A miniport's timer callback never runs after its controller is stopped or against a zeroed extension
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
#include "drivers/usb/usbport/power.c"
#include "drivers/usb/usbport/waitwake.c"
#include <hostrt.h>

typedef struct
{
    PULONG Registers;
} MINIPORT, *PMINIPORT;

static struct
{
    USBPORT_DEVICE_EXTENSION Extension;
    MINIPORT MiniPort;
} Controller;
static PKTIMER Armed[8];
static PKDPC ArmedDpc[8];
static int ArmedCount, Callbacks, LateCallbacks, ZeroedCallbacks, CommonBuffers;
static BOOLEAN Stopped;
static ULONG Hardware;

static VOID FireTimers(VOID)
{
    KIRQL OldIrql = KfRaiseIrql(DISPATCH_LEVEL);

    while (ArmedCount)
    {
        ArmedCount--;
        ArmedDpc[ArmedCount]->DeferredRoutine(ArmedDpc[ArmedCount], ArmedDpc[ArmedCount]->DeferredContext, NULL, NULL);
    }
    KeLowerIrql(OldIrql);
}

BOOLEAN NTAPI KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc)
{
    Armed[ArmedCount] = Timer;
    ArmedDpc[ArmedCount++] = Dpc;
    return FALSE;
}

/* A pending timer expires only while the driver waits for it, or when the test lets time pass */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    if (!((PKEVENT)Object)->Header.SignalState)
        FireTimers();
    return STATUS_SUCCESS;
}

static VOID NTAPI StopController(PVOID MiniPortExtension, BOOLEAN IsDoDisableInterrupts)
{
    Stopped = TRUE;
}

static MPSTATUS NTAPI StartController(PVOID MiniPortExtension, PUSBPORT_RESOURCES Resources)
{
    FireTimers();
    ((PMINIPORT)MiniPortExtension)->Registers = &Hardware;
    return 0;
}

static MPSTATUS NTAPI FailResume(PVOID MiniPortExtension)
{
    return 1;
}

static VOID NTAPI MiniportInterrupts(PVOID MiniPortExtension)
{
}

static VOID NTAPI PortDone(PVOID MiniPortExtension, PVOID CallBackContext)
{
    Callbacks++;
    if (Stopped)
        LateCallbacks++;
    if (!((PMINIPORT)MiniPortExtension)->Registers)
        ZeroedCallbacks++;
}

static VOID NTAPI PutDmaAdapter(PDMA_ADAPTER DmaAdapter)
{
    HOST_CHECK_MSG(!CommonBuffers, "%d kept common buffers are lost with the DMA adapter", CommonBuffers);
}

static PVOID NTAPI AllocateCommon(PDMA_ADAPTER DmaAdapter, ULONG Length, PPHYSICAL_ADDRESS LogicalAddress, BOOLEAN CacheEnabled)
{
    static UCHAR Block[2 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));

    HOST_CHECK(Length <= sizeof(Block) && !CommonBuffers);
    CommonBuffers++;
    LogicalAddress->QuadPart = 0x100000;
    return Block;
}

static VOID NTAPI FreeCommon(PDMA_ADAPTER DmaAdapter, ULONG Length, PHYSICAL_ADDRESS LogicalAddress, PVOID VirtualAddress, BOOLEAN Cached)
{
    CommonBuffers--;
}

static VOID Start(PDEVICE_OBJECT Fdo)
{
    static DMA_OPERATIONS Operations = { .Size = sizeof(Operations), .PutDmaAdapter = PutDmaAdapter,
                                         .AllocateCommonBuffer = AllocateCommon, .FreeCommonBuffer = FreeCommon };
    static DMA_ADAPTER Adapter = { .Version = 1, .Size = sizeof(Adapter), .DmaOperations = &Operations };
    static USBPORT_MINIPORT_INTERFACE Interface;
    static UCHAR Resources[64];

    RtlZeroMemory(&Controller, sizeof(Controller));
    Fdo->DeviceExtension = &Controller.Extension;
    Controller.Extension.CommonExtension.SelfDevice = Fdo;
    Controller.Extension.MiniPortExt = &Controller.MiniPort;
    Controller.Extension.MiniPortInterface = &Interface;
    Controller.Extension.UsbPortResources.StartVA = (ULONG_PTR)Resources;
    Controller.Extension.Flags = USBPORT_FLAG_HC_STARTED;
    Controller.Extension.DmaAdapter = &Adapter;
    InitializeListHead(&Controller.Extension.EndpointList);
    InitializeListHead(&Controller.Extension.MapTransferList);
    InitializeListHead(&Controller.Extension.Aux.TransportRegistrationList);
    InitializeListHead(&Controller.Extension.Aux.TimeSyncTrackingList);
    Interface.Packet.StopController = StopController;
    Interface.Packet.StartController = StartController;
    Interface.Packet.ResumeController = FailResume;
    Interface.Packet.EnableInterrupts = MiniportInterrupts;
    Interface.Packet.DisableInterrupts = MiniportInterrupts;
    Interface.Packet.MiniPortExtensionSize = sizeof(MINIPORT);
    Interface.Packet.MiniPortResourcesSize = sizeof(Resources);
    Controller.MiniPort.Registers = &Hardware;
    USBPORT_InitializeKeptBuffers(&Controller.Extension);
    USBPORT_InitializeAsyncCallbacks(&Controller.Extension);
    USBPORT_AllowAsyncCallbacks(&Controller.Extension);
    Callbacks = LateCallbacks = ZeroedCallbacks = 0;
    Stopped = FALSE;
}

int main(void)
{
    static DEVICE_OBJECT Fdo;
    ULONG Port = 1;

    Start(&Fdo);
    USBPORT_RequestAsyncCallback(&Controller.MiniPort, 50, &Port, sizeof(Port), PortDone);
    USBPORT_RequestAsyncCallback(&Controller.MiniPort, 10, &Port, sizeof(Port), PortDone);
    HOST_CHECK_MSG(ArmedCount == 2, "the requests armed %d timers", ArmedCount);
    USBPORT_KeepCommonBuffer(&Fdo, USBPORT_AllocateCommonBuffer(&Fdo, 100));
    HOST_CHECK(CommonBuffers == 1);
    USBPORT_StopDevice(&Fdo);
    FireTimers();
    HOST_CHECK_MSG(Callbacks == 2, "%d of 2 requested callbacks ran", Callbacks);
    HOST_CHECK_MSG(!LateCallbacks, "%d callbacks ran after the controller was stopped", LateCallbacks);

    Start(&Fdo);
    Controller.Extension.Flags |= USBPORT_FLAG_HC_SUSPEND;
    Controller.Extension.MiniPortFlags = USBPORT_MPFLAG_SUSPENDED;
    USBPORT_RequestAsyncCallback(&Controller.MiniPort, 20, &Port, sizeof(Port), PortDone);
    USBPORT_ResumeController(&Fdo);
    FireTimers();
    HOST_CHECK_MSG(Callbacks == 1 && Controller.MiniPort.Registers == &Hardware,
                   "the controller was not restarted or its callback ran %d times", Callbacks);
    HOST_CHECK_MSG(!ZeroedCallbacks, "a callback ran against the zeroed extension of a controller that restarts");

    Stopped = FALSE;
    USBPORT_RequestAsyncCallback(&Controller.MiniPort, 20, &Port, sizeof(Port), PortDone);
    FireTimers();
    HOST_CHECK_MSG(Callbacks == 2, "the restarted controller does not accept callback requests");
    return HOST_CHECK_DONE();
}
