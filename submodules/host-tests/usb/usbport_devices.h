/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Devices on the bus of usbport_fixture.h: they answer control requests, and the miniport knows who is there
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "usbport_fixture.h"
#define ExAllocatePoolWithTag(Type, Size, Tag) USBPORT_AllocPoolWithTagDbg(Type, Size, Tag, __FILE__, __LINE__)
#define ExFreePoolWithTag(P, Tag) USBPORT_FreePoolWithTagDbg(P, Tag, __FILE__, __LINE__)
#include "drivers/usb/usbport/streams.c"
#include "drivers/usb/usbport/devhandle.c"
#include "drivers/usb/usbport/restore.c"
#include "drivers/usb/usbport/tt.c"
#include "drivers/usb/usbport/config.c"
#include "drivers/usb/usbport/setup.c"
#include "drivers/usb/usbport/bos.c"
#include "drivers/usb/usbport/newdevice.c"
#include "drivers/usb/usbport/usb2.c"
#undef ExAllocatePoolWithTag
#undef ExFreePoolWithTag

#define MAX_SUBMITTED 16
#define MAX_PIPES     4

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static PUSBPORT_DEVICE_HANDLE Root = &RootHub.DeviceHandle;
static USB2_HC_EXTENSION Usb2;

static struct
{
    PUSBPORT_ENDPOINT Endpoint;
    PUSBPORT_TRANSFER_PARAMETERS Parameters;
} Submitted[MAX_SUBMITTED];
static ULONG SubmittedCount;

/* What the devices and the miniport answer */
typedef USBD_STATUS CONTROL_HOOK(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Setup, PULONG Length);
static CONTROL_HOOK *ControlHook;
static PUCHAR ControlData; /* the caller's buffer of the request that ControlHook answers */
static MPSTATUS ReopenStatus;
static USHORT FailedOpen; /* the endpoint address that OpenEndpoint refuses */

static BOOLEAN IsSemaphoreFree;
static ULONG SemaphoreUses;
static VOID (*SemaphoreHook)(VOID);
static PUSBPORT_DEVICE_HANDLE DumpOld[2], DumpNew[2];
static ULONG Retargets;

VOID USBPORT_DetachDumpEndpoint(PUSBPORT_DUMP_CONTEXT Context, PUSBPORT_ENDPOINT Endpoint) {}

VOID USBPORT_RetargetDumpContext(PUSBPORT_DUMP_CONTEXT Context, PUSBPORT_DEVICE_HANDLE OldHandle, PUSBPORT_DEVICE_HANDLE NewHandle)
{
    HOST_CHECK(IsHeld(&Extension->EndpointListSpinLock));
    if (Retargets < RTL_NUMBER_OF(DumpOld))
    {
        DumpOld[Retargets] = OldHandle;
        DumpNew[Retargets] = NewHandle;
    }
    Retargets++;
}

VOID NTAPI USBPORT_DumpingEndpointProperties(PUSBPORT_ENDPOINT_PROPERTIES Properties) {}
VOID NTAPI USBPORT_DumpingTtEndpoint(PUSB2_TT_ENDPOINT TtEndpoint) {}

/* These come with every frame, Calls has what is asked for the devices */
static VOID NTAPI PollQuietly(PVOID MiniPortExtension, PVOID MiniPortEndpoint)
{
    CHECK_LOCKED("PollEndpoint");
    HOST_CHECK_MSG(*(PULONG)MiniPortEndpoint == 0x4F50454E, "PollEndpoint got an endpoint that is not open");
}

static VOID NTAPI InterruptQuietly(PVOID MiniPortExtension)
{
    CHECK_LOCKED("InterruptNextSOF");
}

static MPSTATUS NTAPI SubmitToDevice(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PUSBPORT_TRANSFER_PARAMETERS Parameters,
                                     PVOID MiniPortTransfer, PUSBPORT_SCATTER_GATHER_LIST SgList)
{
    CHECK_LOCKED("SubmitTransfer");
    if (SubmittedCount == MAX_SUBMITTED)
        HostFail("too many transfers");
    Submitted[SubmittedCount].Endpoint = (PUSBPORT_ENDPOINT)MiniPortEndpoint - 1;
    Submitted[SubmittedCount++].Parameters = Parameters;
    return MP_STATUS_SUCCESS;
}

static VOID NTAPI AbortAtDevice(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PVOID MiniPortTransfer, PULONG CompletedLength)
{
    PUSBPORT_TRANSFER_PARAMETERS Parameters = &USBPORT_GetMiniportTransferHeader(MiniPortTransfer)->Transfer->TransferParameters;
    ULONG i;

    CHECK_LOCKED("AbortTransfer");
    for (i = 0; i < SubmittedCount && Submitted[i].Parameters != Parameters; i++)
        ;
    HOST_CHECK_MSG(i < SubmittedCount, "a transfer that the controller does not have is taken back");
    if (i < SubmittedCount)
        Submitted[i] = Submitted[--SubmittedCount];
    Record("abort@%u ", ((PUSBPORT_ENDPOINT)MiniPortEndpoint - 1)->EndpointProperties.DeviceAddress);
}

static MPSTATUS NTAPI OpenAtDevice(PVOID MiniPortExtension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID MiniPortEndpoint)
{
    MPSTATUS Status;

    OpenStatus = FailedOpen && Properties->EndpointAddress == FailedOpen ? MP_STATUS_NO_RESOURCES : MP_STATUS_SUCCESS;
    Status = OpenEndpoint(MiniPortExtension, Properties, MiniPortEndpoint);
    Calls[strlen(Calls) - 1] = 0;
    Record("%02x@%u ", Properties->EndpointAddress, Properties->DeviceAddress);
    return Status;
}

static MPSTATUS NTAPI ReopenAtDevice(PVOID MiniPortExtension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID MiniPortEndpoint)
{
    CHECK_LOCKED("ReopenEndpoint");
    HOST_CHECK_MSG(*(PULONG)MiniPortEndpoint == 0x4F50454E, "ReopenEndpoint got an endpoint that is not open");
    Record("reopen%02x@%u ", Properties->EndpointAddress, Properties->DeviceAddress);
    return ReopenStatus;
}

static VOID NTAPI SetToggle(PVOID MiniPortExtension, PVOID MiniPortEndpoint, ULONG Toggle)
{
    CHECK_LOCKED("SetEndpointDataToggle");
    Record("toggle%u ", (unsigned)Toggle);
}

static VOID NTAPI RemoveFromController(PVOID MiniPortExtension, USHORT DeviceAddress, USHORT RootPort, ULONG RouteString)
{
    CHECK_EXTENSION();
    CHECK_PASSIVE("RemoveUsbDevice");
    Record("gone%u(%u,%x) ", DeviceAddress, RootPort, (unsigned)RouteString);
}

static USBD_STATUS AnswerControl(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Setup, PULONG Length)
{
    HOST_CHECK_MSG(Setup->wLength == *Length, "a request for %u bytes has a buffer of %u", Setup->wLength, (unsigned)*Length);
    if (Setup->bmRequestType.B == 0 && Setup->bRequest == USB_REQUEST_SET_CONFIGURATION && !Setup->wIndex.W)
        Record("config%u@%u ", Setup->wValue.W, Endpoint->EndpointProperties.DeviceAddress);
    else if (Setup->bmRequestType.B == 1 && Setup->bRequest == USB_REQUEST_SET_INTERFACE)
        Record("if%u.%u@%u ", Setup->wIndex.W, Setup->wValue.W, Endpoint->EndpointProperties.DeviceAddress);
    else
        Record("request%02x.%u@%u ", Setup->bmRequestType.B, Setup->bRequest, Endpoint->EndpointProperties.DeviceAddress);
    return ControlHook ? ControlHook(Endpoint, Setup, Length) : USBD_STATUS_SUCCESS;
}

/* A frame passes: the devices answer their control requests, the interrupt and the worker thread do their part */
static VOID Serve(VOID)
{
    PUSBPORT_TRANSFER_PARAMETERS Parameters;
    PUSBPORT_ENDPOINT Endpoint;
    USBD_STATUS Status;
    ULONG i, Length;
    KIRQL OldIrql;

    for (i = 0; i < SubmittedCount;)
    {
        Endpoint = Submitted[i].Endpoint;
        Parameters = Submitted[i].Parameters;
        if (Endpoint->EndpointProperties.TransferType != USBPORT_TRANSFER_TYPE_CONTROL)
        {
            i++;
            continue;
        }
        Submitted[i] = Submitted[--SubmittedCount];
        Length = Parameters->TransferBufferLength;
        ControlData = CONTAINING_RECORD(Parameters, USBPORT_TRANSFER, TransferParameters)->Urb->UrbControlTransfer.TransferBuffer;
        Status = AnswerControl(Endpoint, (PUSB_DEFAULT_PIPE_SETUP_PACKET)&Parameters->SetupPacket, &Length);
        KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
        USBPORT_MiniportCompleteTransfer(Controller.Miniport, Endpoint + 1, Parameters, Status, Length);
        KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
    }
    KeRemoveQueueDpc(&Extension->TransferFlushDpc);
    USBPORT_FlushDoneTransfers(&Fdo);
    NextFrame();
    USBPORT_WorkerThreadHandler(&Fdo);
}

PMDL NTAPI IoAllocateMdl(PVOID VirtualAddress, ULONG Length, BOOLEAN SecondaryBuffer, BOOLEAN ChargeQuota, PIRP Irp)
{
    SIZE_T Size = sizeof(MDL) + ADDRESS_AND_SIZE_TO_SPAN_PAGES(VirtualAddress, Length) * sizeof(PFN_NUMBER);
    PMDL Mdl = USBPORT_AllocPoolWithTagDbg(NonPagedPool, Size, USB_PORT_TAG, __FILE__, __LINE__);

    if (!Mdl)
        return NULL;
    memset(Mdl, 0, Size); /* pages that every controller reaches */
    Mdl->StartVa = PAGE_ALIGN(VirtualAddress);
    Mdl->ByteOffset = BYTE_OFFSET(VirtualAddress);
    Mdl->ByteCount = Length;
    return Mdl;
}

VOID NTAPI IoFreeMdl(PMDL Mdl)
{
    USBPORT_FreePoolWithTagDbg(Mdl, USB_PORT_TAG, __FILE__, __LINE__);
}

/* The controller sees the memory as it is */
static NTSTATUS NTAPI GetChannel(PDMA_ADAPTER DmaAdapter, PDEVICE_OBJECT DeviceObject, ULONG Count, PDRIVER_CONTROL Routine, PVOID Context)
{
    HOST_CHECK(DmaAdapter == &Adapter && KeGetCurrentIrql() == DISPATCH_LEVEL && !HeldCount);
    HOST_CHECK(Routine(DeviceObject, NULL, &Adapter, Context) == DeallocateObjectKeepRegisters);
    return STATUS_SUCCESS;
}

static PHYSICAL_ADDRESS NTAPI MapPage(PDMA_ADAPTER DmaAdapter, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, PULONG Length, BOOLEAN WriteToDevice)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = (ULONG_PTR)CurrentVa;
    *Length = min(*Length, PAGE_SIZE - BYTE_OFFSET(CurrentVa));
    return Address;
}

static BOOLEAN NTAPI FlushPages(PDMA_ADAPTER DmaAdapter, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, ULONG Length, BOOLEAN WriteToDevice)
{
    return TRUE;
}

static VOID NTAPI FreeRegisters(PDMA_ADAPTER DmaAdapter, PVOID MapRegisterBase, ULONG Count) {}

static VOID SetSignal(PRKEVENT Event)
{
    Event->Header.SignalState = 1;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    ULONG Frames;

    CHECK_PASSIVE("KeWaitForSingleObject");
    HOST_CHECK(Mode == KernelMode && !Alertable && !Timeout);

    if (Object == &Extension->DeviceSemaphore)
    {
        if (SemaphoreHook)
            SemaphoreHook();
        if (!IsSemaphoreFree)
            HostFail("DeviceSemaphore is taken twice");
        IsSemaphoreFree = FALSE;
        SemaphoreUses++;
        return STATUS_SUCCESS;
    }

    for (Frames = 0; !((PRKEVENT)Object)->Header.SignalState; Frames++)
    {
        if (Frames == 100)
            HostFail("a request never ends");
        Serve();
    }
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseSemaphore(PRKSEMAPHORE Semaphore, KPRIORITY Increment, LONG Adjustment, BOOLEAN Wait)
{
    HOST_CHECK(Semaphore == &Extension->DeviceSemaphore && Adjustment == 1 && !Wait);
    HOST_CHECK_MSG(!IsSemaphoreFree, "DeviceSemaphore is given back twice");
    IsSemaphoreFree = TRUE;
    return 0;
}

static VOID StartBus(ULONG MiniportFlags, ULONG BusBandwidth)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &Interface.Packet;

    StartController(MiniportFlags, BusBandwidth);
    InitializeListHead(&Extension->DeviceHandleList);
    Extension->UsbAddressBitMap[0] = 1;
    Packet->OpenEndpoint = OpenAtDevice;
    Packet->PollEndpoint = PollQuietly;
    Packet->InterruptNextSOF = InterruptQuietly;
    Packet->SubmitTransfer = SubmitToDevice;
    Packet->AbortTransfer = AbortAtDevice;
    Packet->ReopenEndpoint = ReopenAtDevice;
    Packet->SetEndpointDataToggle = SetToggle;
    Packet->RemoveUsbDevice = RemoveFromController;
    AdapterOperations.AllocateAdapterChannel = GetChannel;
    AdapterOperations.MapTransfer = MapPage;
    AdapterOperations.FlushAdapterBuffers = FlushPages;
    AdapterOperations.FreeMapRegisters = FreeRegisters;
    Extension->NumberMapRegs = 64;
    if (MiniportFlags & USB_MINIPORT_FLAGS_USB2)
    {
        USB2_InitController(&Usb2);
        Extension->Usb2Extension = &Usb2;
    }

    memset(Root, 0, sizeof(*Root));
    Root->IsRootHub = TRUE;
    Root->Flags = DEVICE_HANDLE_FLAG_ROOTHUB;
    Root->DeviceSpeed = UsbFullSpeed;
    InitializeListHead(&Root->PipeHandleList);
    InitializeListHead(&Root->TtList);
    USBPORT_AddDeviceHandle(&Fdo, Root);

    IsSemaphoreFree = TRUE;
    SemaphoreHook = NULL;
    ControlHook = NULL;
    ReopenStatus = MP_STATUS_SUCCESS;
    FailedOpen = 0;
    SubmittedCount = SemaphoreUses = Retargets = 0;
    EventHook = SetSignal;
    WaitHook = Serve;
}

static ULONG CountAddresses(VOID)
{
    ULONG i, Count = 0;

    for (i = 0; i < 128; i++)
        Count += Extension->UsbAddressBitMap[i / 32] >> (i % 32) & 1;
    return Count;
}

/* A device that has got its address */
static PUSBPORT_DEVICE_HANDLE Attach(PUSBPORT_DEVICE_HANDLE Hub, USHORT Port, ULONG Speed)
{
    PUSBPORT_DEVICE_HANDLE Device, TtHub;
    USHORT TtPort = Port;

    Device = USBPORT_AllocPoolWithTagDbg(NonPagedPool, sizeof(*Device), USB_PORT_TAG, __FILE__, __LINE__);
    InitDevice(Device, Speed, USBPORT_AllocateUsbAddress(&Fdo));
    InitializeListHead(&Device->TtList);
    Device->HubDeviceHandle = Hub;
    Device->PortNumber = Port;
    Device->DeviceDescriptor.bLength = sizeof(Device->DeviceDescriptor);
    Device->DeviceDescriptor.idVendor = 0x1234;
    if ((Interface.Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2) && Speed != UsbHighSpeed)
        Device->TtExtension = USBPORT_GetTt(&Fdo, Hub, &TtPort, &TtHub);
    InitPipe(&Device->PipeHandle, USB_ENDPOINT_TYPE_CONTROL, 0, Speed == UsbHighSpeed ? 64 : 8, 0);
    OpenEndpointOf(Device, &Device->PipeHandle);
    USBPORT_AddDeviceHandle(&Fdo, Device);
    return Device;
}

typedef struct _PIPE
{
    UCHAR Type;
    UCHAR Address;
    USHORT MaxPacketSize;
    UCHAR Interval; /* 0 stands for 8 */
} PIPE;

static PUSBPORT_INTERFACE_HANDLE AddInterface(PUSBPORT_DEVICE_HANDLE Device, UCHAR Number, UCHAR Setting, const PIPE *Pipes, ULONG Count)
{
    PUSBPORT_CONFIGURATION_HANDLE Config = Device->ConfigHandle;
    PUSBPORT_INTERFACE_HANDLE Handle;
    ULONG i;

    if (!Config)
    {
        Config = USBPORT_AllocPoolWithTagDbg(NonPagedPool, sizeof(*Config) + sizeof(USB_CONFIGURATION_DESCRIPTOR), USB_PORT_TAG, __FILE__, __LINE__);
        InitializeListHead(&Config->InterfaceHandleList);
        Config->ConfigurationDescriptor = (PUSB_CONFIGURATION_DESCRIPTOR)(Config + 1);
        memset(Config + 1, 0, sizeof(USB_CONFIGURATION_DESCRIPTOR));
        Config->ConfigurationDescriptor->bConfigurationValue = 5;
        Device->ConfigHandle = Config;
    }
    Handle = USBPORT_AllocPoolWithTagDbg(NonPagedPool, sizeof(*Handle) + MAX_PIPES * sizeof(USBPORT_PIPE_HANDLE), USB_PORT_TAG, __FILE__, __LINE__);
    memset(Handle, 0, sizeof(*Handle) + MAX_PIPES * sizeof(USBPORT_PIPE_HANDLE));
    Handle->HasAlternates = Setting != 0;
    Handle->InterfaceDescriptor.bInterfaceNumber = Number;
    Handle->InterfaceDescriptor.bAlternateSetting = Setting;
    Handle->InterfaceDescriptor.bNumEndpoints = (UCHAR)Count;
    for (i = 0; i < Count; i++)
    {
        InitPipe(&Handle->PipeHandle[i], Pipes[i].Type, Pipes[i].Address, Pipes[i].MaxPacketSize, Pipes[i].Interval ? Pipes[i].Interval : 8);
        if (Pipes[i].MaxPacketSize)
            OpenEndpointOf(Device, &Handle->PipeHandle[i]);
        else
            HOST_CHECK(USBPORT_OpenPipe(&Fdo, Device, &Handle->PipeHandle[i], NULL) == STATUS_SUCCESS);
    }
    InsertTailList(&Config->InterfaceHandleList, &Handle->InterfaceLink);
    return Handle;
}

typedef struct _REQUEST
{
    URB Urb;
    KEVENT Event;
} REQUEST;

/* A request of the device's driver without a buffer. It is under way when this returns. */
static VOID Send(REQUEST *Request, PUSBPORT_DEVICE_HANDLE Device, PUSBPORT_PIPE_HANDLE Pipe)
{
    memset(Request, 0, sizeof(*Request));
    KeInitializeEvent(&Request->Event, NotificationEvent, FALSE);
    Request->Urb.UrbHeader.Length = sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER);
    Request->Urb.UrbHeader.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    Request->Urb.UrbHeader.UsbdDeviceHandle = Device;
    Request->Urb.UrbBulkOrInterruptTransfer.PipeHandle = Pipe;
    if (USBPORT_AllocateTransfer(&Fdo, &Request->Urb, Device, NULL, &Request->Event) != USBD_STATUS_SUCCESS)
        HostFail("no transfer");
    InterlockedIncrement(&Device->DeviceHandleLock);
    USBPORT_QueueTransferUrb(&Request->Urb);
    Serve();
}

/* The worker thread deletes the endpoints that were closed */
static VOID Settle(VOID)
{
    ULONG i;

    for (i = 0; i < 5; i++)
        Serve();
}
