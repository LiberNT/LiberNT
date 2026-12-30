/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the miniport is told about a USB pipe that is opened, and what is left of one that cannot be opened
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include <unistd.h>

#define USB3_FLAGS (USB_MINIPORT_FLAGS_USB3 | USB_MINIPORT_FLAGS_CLOSE_AT_PASSIVE)

static USBPORT_DEVICE_HANDLE Device;
static USB2_TT_EXTENSION Tt;
static BOOLEAN GrantUsb2;
static ULONG Usb2Reserved;

BOOLEAN NTAPI USBPORT_AllocateBandwidthUSB2(PDEVICE_OBJECT FdoDevice, PUSBPORT_ENDPOINT Endpoint)
{
    HOST_CHECK((PUCHAR)Endpoint->TtEndpoint == (PUCHAR)(Endpoint + 1) + MINIPORT_ENDPOINT_SIZE);
    HOST_CHECK(Endpoint->TtEndpoint->Tt == NULL && Endpoint->TtEndpoint->StartMicroframe == 0);
    Usb2Reserved += GrantUsb2;
    return GrantUsb2;
}

VOID NTAPI USBPORT_FreeBandwidthUSB2(PDEVICE_OBJECT FdoDevice, PUSBPORT_ENDPOINT Endpoint)
{
    Usb2Reserved--;
}

static VOID Start(ULONG MiniportFlags, ULONG BusBandwidth, ULONG Speed)
{
    StartController(MiniportFlags, BusBandwidth);
    InitDevice(&Device, Speed, 5);
    GrantUsb2 = TRUE;
    Usb2Reserved = 0;
}

/* The endpoint is opened for good: nothing may still wait for the miniport, and the device knows its pipe */
static VOID CheckOpened(PUSBPORT_PIPE_HANDLE Pipe, const char *Name)
{
    PUSBPORT_ENDPOINT Endpoint = Pipe->Endpoint;

    HOST_CHECK_MSG(Endpoint->Flags == (ENDPOINT_FLAG_OPENED | ENDPOINT_FLAG_DMA_TYPE | ENDPOINT_FLAG_QUEUENE_EMPTY),
                   "%s: flags 0x%x", Name, (unsigned)Endpoint->Flags);
    HOST_CHECK(Endpoint->StateLast == USBPORT_ENDPOINT_ACTIVE && Endpoint->StateNext == USBPORT_ENDPOINT_ACTIVE);
    HOST_CHECK(Endpoint->EndpointWorker && Endpoint->FdoDevice == &Fdo && Endpoint->DeviceHandle == &Device);
    HOST_CHECK(Endpoint->LockCounter == -1 && !Endpoint->TimeoutPin && !Endpoint->FlushPendingLock);
    HOST_CHECK(!(Pipe->Flags & (PIPE_HANDLE_FLAG_CLOSED | PIPE_HANDLE_FLAG_NULL_PACKET_SIZE)));
    HOST_CHECK(Device.PipeHandleList.Blink == &Pipe->PipeLink && Controller.Extension.EndpointList.Blink == &Endpoint->EndpointLink);
    HOST_CHECK(IsListEmpty(&Controller.Extension.EpStateChangeList) && Controller.Extension.IsrDpcHandlerCounter == -1);
}

static VOID CloseAll(VOID)
{
    PUSBPORT_PIPE_HANDLE Pipe;

    while (!IsListEmpty(&Device.PipeHandleList))
    {
        Pipe = CONTAINING_RECORD(Device.PipeHandleList.Flink, USBPORT_PIPE_HANDLE, PipeLink);
        USBPORT_RemovePipeHandle(&Device, Pipe);
        if (Pipe->Endpoint != (PUSBPORT_ENDPOINT)-1)
            SetStateOf(Pipe->Endpoint, USBPORT_ENDPOINT_REMOVE);
    }
    NextFrame();
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(!PoolBlocks && !Buffers && IsListEmpty(&Controller.Extension.EndpointList), "%u blocks and %u buffers are left",
                   (unsigned)PoolBlocks, (unsigned)Buffers);
    Calls[0] = 0;
}

static VOID TestProperties(VOID)
{
    static const struct
    {
        ULONG Speed;
        UCHAR Type;
        UCHAR Address;
        USHORT MaxPacketSize;
        UCHAR Interval;
        ULONG TransferType;
        ULONG MaxTransferSize;
        ULONG TotalSize;
        UCHAR Transactions;
        UCHAR Period;
    } Cases[] =
    {
        { UsbFullSpeed, USB_ENDPOINT_TYPE_CONTROL, 0x00, 8, 0, USBPORT_TRANSFER_TYPE_CONTROL, 0x1000, 8, 1, 0 },
        { UsbHighSpeed, USB_ENDPOINT_TYPE_CONTROL, 0x03, 64, 0, USBPORT_TRANSFER_TYPE_CONTROL, 0x10000, 64, 1, 0 },
        { UsbHighSpeed, USB_ENDPOINT_TYPE_BULK, 0x82, 512, 0, USBPORT_TRANSFER_TYPE_BULK, 0x2345, 512, 1, 0 },
        { UsbFullSpeed, USB_ENDPOINT_TYPE_BULK, 0x02, 64, 9, USBPORT_TRANSFER_TYPE_BULK, 0x2345, 64, 1, 0 },
        { UsbFullSpeed, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 1023, 4, USBPORT_TRANSFER_TYPE_ISOCHRONOUS, 0x1000000, 1023, 1, 1 },
        { UsbHighSpeed, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 0x1400, 1, USBPORT_TRANSFER_TYPE_ISOCHRONOUS, 0x1000000, 3072, 3, 1 },
        { UsbHighSpeed, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 0x0C00, 4, USBPORT_TRANSFER_TYPE_ISOCHRONOUS, 0x1000000, 2048, 2, 8 },
        { UsbHighSpeed, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 64, 16, USBPORT_TRANSFER_TYPE_ISOCHRONOUS, 0x1000000, 64, 1, 32 },
        { UsbFullSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 0, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 8, 1, 32 },
        { UsbFullSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 1, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 8, 1, 1 },
        { UsbFullSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 10, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 8, 1, 8 },
        { UsbFullSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 31, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 8, 1, 16 },
        { UsbFullSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 32, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 8, 1, 32 },
        { UsbFullSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 255, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 8, 1, 32 },
        { UsbLowSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 4, 1, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 4, 1, 8 },
        { UsbLowSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 4, 10, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 4, 1, 8 },
        { UsbLowSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 4, 24, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 4, 1, 16 },
        { UsbHighSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 0, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 8, 1, 1 },
        { UsbHighSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 1, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 8, 1, 1 },
        { UsbHighSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x01, 0x0C00, 4, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 2048, 2, 8 },
        { UsbHighSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 9, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 8, 1, 32 },
        { UsbSuperSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 1024, 4, USBPORT_TRANSFER_TYPE_INTERRUPT, 0x2345, 1024, 1, 4 },
    };
    PUSBPORT_ENDPOINT_PROPERTIES Properties;
    PUSBPORT_COMMON_BUFFER_HEADER Buffer;
    USBPORT_PIPE_HANDLE Pipe;
    USBD_STATUS UsbdStatus;
    NTSTATUS Status;
    char Name[32];
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        snprintf(Name, sizeof(Name), "pipe %u", i);
        Start(Cases[i].Speed < UsbHighSpeed ? 0 : USB3_FLAGS,
              Cases[i].Speed < UsbHighSpeed ? TOTAL_USB11_BUS_BANDWIDTH : TOTAL_USB20_BUS_BANDWIDTH, Cases[i].Speed);
        InitPipe(&Pipe, Cases[i].Type, Cases[i].Address, Cases[i].MaxPacketSize, Cases[i].Interval);
        Pipe.StreamId = Pipe.StreamCount = 7;
        Pipe.BasePipe = &Pipe;
        Pipe.StreamLink.Flink = Pipe.StreamLink.Blink = &Pipe.StreamLink;
        UsbdStatus = USBD_STATUS_REQUEST_FAILED;
        Status = USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && UsbdStatus == USBD_STATUS_SUCCESS, "%s: 0x%x, 0x%x", Name, (unsigned)Status,
                       (unsigned)UsbdStatus);
        CHECK_CALLS("query open activate sof ", Name);
        HOST_CHECK(Waits == 1);
        CheckOpened(&Pipe, Name);

        Properties = &Pipe.Endpoint->EndpointProperties;
        HOST_CHECK_MSG(Properties->TransferType == Cases[i].TransferType && Properties->MaxTransferSize == Cases[i].MaxTransferSize &&
                       Properties->TotalMaxPacketSize == Cases[i].TotalSize && Properties->Period == Cases[i].Period &&
                       Properties->TransactionPerMicroframe == Cases[i].Transactions,
                       "%s: type %u, %u bytes in a transfer, %u in a frame, %u transactions, every %u frames", Name,
                       (unsigned)Properties->TransferType, (unsigned)Properties->MaxTransferSize, Properties->TotalMaxPacketSize,
                       Properties->TransactionPerMicroframe, Properties->Period);
        HOST_CHECK(Properties->MaxPacketSize == (Cases[i].MaxPacketSize & 0x7FF) && Properties->DeviceSpeed == Cases[i].Speed);
        HOST_CHECK(Properties->Direction == !(Cases[i].Address & USB_ENDPOINT_DIRECTION_MASK));
        HOST_CHECK(Properties->EndpointAddress == Cases[i].Address && Properties->DeviceAddress == 5);
        HOST_CHECK(Properties->Reserved4 == Cases[i].Interval && Properties->PortNumber == 3 && Properties->HubAddr == 0xFFFF);
        HOST_CHECK(!Properties->Reserved3 && !Properties->Reserved6);

        Buffer = Pipe.Endpoint->HeaderBuffer;
        HOST_CHECK(Buffer && Properties->BufferVA == Buffer->VirtualAddress && Properties->BufferPA == Buffer->PhysicalAddress &&
                   Properties->BufferLength == Buffer->BufferLength && Properties->BufferLength >= 0x100);
        HOST_CHECK(!Pipe.StreamId && !Pipe.StreamCount && !Pipe.BasePipe && IsListEmpty(&Pipe.StreamList) && !Pipe.StreamLink.Flink);
        HOST_CHECK(Controller.Extension.PeriodicEndpoints == (Properties->TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS ||
                                                             Properties->TransferType == USBPORT_TRANSFER_TYPE_INTERRUPT));
        HOST_CHECK(!Pipe.Endpoint->TtEndpoint && !Pipe.Endpoint->TtExtension);
        CloseAll();
    }

    Start(0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed);
    Requirements.HeaderBufferSize = 0;
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_BULK, 0x81, 64, 0);
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_SUCCESS);
    CheckOpened(&Pipe, "a pipe without a buffer");
    HOST_CHECK(!Pipe.Endpoint->HeaderBuffer && !Pipe.Endpoint->EndpointProperties.BufferVA && !Buffers);
    CloseAll();
}

/* USB 3.2, 9.6.7: the companion descriptor gives the burst and the bytes of an interval */
static VOID TestSuperSpeed(VOID)
{
    static const struct
    {
        BOOLEAN Computed;
        BOOLEAN AllowU1;
        BOOLEAN AllowU2;
        ULONG Policy;
    } Lpm[] =
    {
        { FALSE, TRUE, TRUE, 0 },
        { TRUE, FALSE, FALSE, 0x80000000 | (0x1234 << 8) | 0x0A },
        { TRUE, TRUE, FALSE, 0xC0000000 | (0x1234 << 8) | 0x0A },
        { TRUE, FALSE, TRUE, 0xA0000000 | (0x1234 << 8) | 0x0A },
    };
    PUSBPORT_ENDPOINT_PROPERTIES Properties;
    USBPORT_PIPE_HANDLE Pipe;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Lpm); i++)
    {
        Start(USB3_FLAGS, TOTAL_USB20_BUS_BANDWIDTH, UsbSuperSpeed);
        Device.LpmPolicyComputed = Lpm[i].Computed;
        Device.LpmAllowU1 = Lpm[i].AllowU1;
        Device.LpmAllowU2 = Lpm[i].AllowU2;
        Device.SsU1ExitLatency = 0x0A;
        Device.SsU2ExitLatency = 0x1234;
        InitPipe(&Pipe, USB_ENDPOINT_TYPE_BULK, 0x81, 1024, 0);
        Pipe.SsCompanionValid = TRUE;
        Pipe.SsCompanionMaxBurst = 15;
        Properties = &OpenEndpointOf(&Device, &Pipe)->EndpointProperties;
        HOST_CHECK(Properties->TransactionPerMicroframe == 16 && Properties->TotalMaxPacketSize == 16384);
        HOST_CHECK_MSG(Properties->Reserved3 == Lpm[i].Policy, "power policy %u is 0x%x, not 0x%x", i, (unsigned)Properties->Reserved3,
                       (unsigned)Lpm[i].Policy);
        CloseAll();
    }

    Start(USB3_FLAGS, TOTAL_USB20_BUS_BANDWIDTH, UsbSuperSpeed);
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 1024, 1);
    Pipe.SsCompanionValid = TRUE;
    Pipe.SsCompanionMaxBurst = 3;
    Pipe.SsCompanionBytesPerInterval = 3000;
    Properties = &OpenEndpointOf(&Device, &Pipe)->EndpointProperties;
    HOST_CHECK(Properties->TransactionPerMicroframe == 4 && Properties->TotalMaxPacketSize == 3000 && Properties->Period == 1);
    CloseAll();
}

static VOID TestNoEndpoint(VOID)
{
    USBPORT_PIPE_HANDLE Pipe;
    USBD_STATUS UsbdStatus = USBD_STATUS_SUCCESS;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed);
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 0, 1);
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_SUCCESS && UsbdStatus == USBD_STATUS_SUCCESS);
    HOST_CHECK(Pipe.Flags == PIPE_HANDLE_FLAG_NULL_PACKET_SIZE && Pipe.Endpoint == (PUSBPORT_ENDPOINT)-1);
    HOST_CHECK(Device.PipeHandleList.Flink == &Pipe.PipeLink && IsListEmpty(&Controller.Extension.EndpointList) && !PoolBlocks);
    CHECK_CALLS("", "a pipe without bus time");
    CloseAll();

    Controller.Extension.Flags &= ~USBPORT_FLAG_HC_STARTED;
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_BULK, 0x81, 64, 0);
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_DEVICE_NOT_CONNECTED);
    HOST_CHECK(UsbdStatus == USBD_STATUS_DEVICE_GONE && (Pipe.Flags & PIPE_HANDLE_FLAG_CLOSED));
    HOST_CHECK(IsListEmpty(&Device.PipeHandleList) && !PoolBlocks);
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, NULL) == STATUS_DEVICE_NOT_CONNECTED);
    CHECK_CALLS("", "a controller that never started");
}

static VOID TestRootHub(VOID)
{
    USBPORT_PIPE_HANDLE Control, Interrupt;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed);
    Device.Flags = DEVICE_HANDLE_FLAG_ROOTHUB;
    Device.IsRootHub = TRUE;
    InitPipe(&Control, USB_ENDPOINT_TYPE_CONTROL, 0, 64, 0);
    InitPipe(&Interrupt, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 1, 255);
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Control, NULL) == STATUS_SUCCESS && !RootHub.Endpoint);
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Interrupt, NULL) == STATUS_SUCCESS && RootHub.Endpoint == Interrupt.Endpoint);
    HOST_CHECK(Interrupt.Endpoint->Flags == ENDPOINT_FLAG_ROOTHUB_EP0 && !Interrupt.Endpoint->EndpointWorker);
    HOST_CHECK(Control.Endpoint->Flags == ENDPOINT_FLAG_ROOTHUB_EP0 && !Control.Endpoint->EndpointWorker);
    HOST_CHECK(StateOf(Interrupt.Endpoint) == USBPORT_ENDPOINT_ACTIVE && StateOf(Control.Endpoint) == USBPORT_ENDPOINT_ACTIVE);
    HOST_CHECK(!Waits && !Controller.Extension.PeriodicEndpoints);
    CHECK_CALLS("", "a root hub");
    CloseAll();
}

static VOID TestUsb2(VOID)
{
    USBPORT_PIPE_HANDLE Pipe;
    USBD_STATUS UsbdStatus;

    Start(USB_MINIPORT_FLAGS_USB2, TOTAL_USB20_BUS_BANDWIDTH, UsbFullSpeed);
    InitializeListHead(&Tt.EndpointList);
    Tt.DeviceAddress = 9;
    Device.TtExtension = &Tt;
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_BULK, 0x81, 64, 0);
    OpenEndpointOf(&Device, &Pipe);
    HOST_CHECK(Tt.EndpointList.Flink == &Pipe.Endpoint->TtLink && Pipe.Endpoint->TtExtension == &Tt);
    HOST_CHECK(Pipe.Endpoint->EndpointProperties.HubAddr == 9 && Usb2Reserved == 1);
    RemoveEntryList(&Pipe.Endpoint->TtLink);
    CloseAll();

    Usb2Reserved = 0;
    GrantUsb2 = FALSE;
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_UNSUCCESSFUL && UsbdStatus == USBD_STATUS_NO_BANDWIDTH);
    HOST_CHECK(IsListEmpty(&Tt.EndpointList) && !Usb2Reserved && !PoolBlocks);

    GrantUsb2 = TRUE;
    OpenStatus = MP_STATUS_NO_RESOURCES;
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(IsListEmpty(&Tt.EndpointList) && !Usb2Reserved && !PoolBlocks && !Buffers);
}

static VOID CheckNothingLeft(PUSBPORT_PIPE_HANDLE Pipe, const char *Name)
{
    ULONG i;

    HOST_CHECK_MSG(!PoolBlocks && !Buffers, "%s: %u blocks and %u buffers are left", Name, (unsigned)PoolBlocks, (unsigned)Buffers);
    HOST_CHECK(IsListEmpty(&Device.PipeHandleList) && IsListEmpty(&Controller.Extension.EndpointList));
    HOST_CHECK(IsListEmpty(&Controller.Extension.EpStateChangeList) && !Controller.Extension.PeriodicEndpoints);
    HOST_CHECK((Pipe->Flags & PIPE_HANDLE_FLAG_CLOSED) && !Pipe->Endpoint);
    for (i = 0; i < 32; i++)
        HOST_CHECK_MSG(Controller.Extension.Bandwidth[i] == Controller.Extension.TotalBusBandwidth, "%s: bus time is lost", Name);
}

static VOID TestRefused(VOID)
{
    static const struct
    {
        MPSTATUS Answer;
        USBD_STATUS UsbdStatus;
        NTSTATUS Status;
    } Cases[] =
    {
        { MP_STATUS_FAILURE, USBD_STATUS_BAD_DESCRIPTOR, STATUS_UNSUCCESSFUL },
        { MP_STATUS_NO_RESOURCES, USBD_STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES },
        { MP_STATUS_NO_BANDWIDTH, USBD_STATUS_NO_BANDWIDTH, STATUS_UNSUCCESSFUL },
        { MP_STATUS_ERROR, USBD_STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES },
        { MP_STATUS_NOT_SUPPORTED, USBD_STATUS_NOT_SUPPORTED, STATUS_NOT_SUPPORTED },
        { MP_STATUS_HW_ERROR, USBD_STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES },
        { MP_STATUS_UNSUCCESSFUL, USBD_STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES },
    };
    USBPORT_PIPE_HANDLE Pipe;
    USBD_STATUS UsbdStatus;
    NTSTATUS Status;
    ULONG i;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed);
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        InitPipe(&Pipe, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 64, 8);
        OpenStatus = Cases[i].Answer;
        Status = USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus);
        HOST_CHECK_MSG(Status == Cases[i].Status && UsbdStatus == Cases[i].UsbdStatus, "miniport status %u gave 0x%x, 0x%x",
                       (unsigned)Cases[i].Answer, (unsigned)Status, (unsigned)UsbdStatus);
        CHECK_CALLS("query open ", "a refused pipe");
        CheckNothingLeft(&Pipe, "a refused pipe");
    }
    OpenStatus = MP_STATUS_SUCCESS;

    InitPipe(&Pipe, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 64, 8);
    HostPoolFailAfter = 0;
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK_CALLS("", "no memory for the endpoint");
    CheckNothingLeft(&Pipe, "no memory for the endpoint");

    FailBuffers = 0;
    UsbdStatus = USBD_STATUS_SUCCESS;
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(UsbdStatus == USBD_STATUS_INSUFFICIENT_RESOURCES);
    CHECK_CALLS("query ", "no memory for the buffer");
    CheckNothingLeft(&Pipe, "no memory for the buffer");

    InitPipe(&Pipe, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 64, 1);
    Interface.Packet.SubmitIsoTransfer = NULL;
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_NOT_SUPPORTED && UsbdStatus == USBD_STATUS_NOT_SUPPORTED);
    CHECK_CALLS("", "a miniport without isochronous transfers");
    CheckNothingLeft(&Pipe, "a miniport without isochronous transfers");
}

/* The controller counts no frames for more than a second: the endpoint is given up, but only a later frame frees it */
static VOID NoFrame(VOID)
{
}

static VOID TestTimeout(VOID)
{
    PUSBPORT_ENDPOINT Endpoint;
    USBPORT_PIPE_HANDLE Pipe;
    USBD_STATUS UsbdStatus;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed);
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 64, 8);
    WaitHook = NoFrame;
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_UNSUCCESSFUL && UsbdStatus == USBD_STATUS_TIMEOUT);
    HOST_CHECK_MSG(Waits == 1000, "the endpoint was given up after %u ms", (unsigned)Waits);
    CHECK_CALLS("query open activate sof remove sof ", "an endpoint that stays paused");
    HOST_CHECK(IsListEmpty(&Device.PipeHandleList) && !Pipe.Endpoint && (Pipe.Flags & PIPE_HANDLE_FLAG_CLOSED));
    HOST_CHECK(Controller.Extension.Bandwidth[0] == Controller.Extension.TotalBusBandwidth);
    HOST_CHECK(Controller.Extension.IsrDpcHandlerCounter == -1 && KeGetCurrentIrql() == PASSIVE_LEVEL);

    HOST_CHECK(CountList(&Controller.Extension.EndpointList) == 1 && PoolBlocks == 1 && Buffers == 1);
    Endpoint = CONTAINING_RECORD(Controller.Extension.EndpointList.Flink, USBPORT_ENDPOINT, EndpointLink);
    HOST_CHECK(Endpoint->StateNext == USBPORT_ENDPOINT_REMOVE && !Endpoint->DeviceHandle);
    HOST_CHECK(Controller.Extension.EpStateChangeList.Flink == &Endpoint->StateChangeLink && CountList(&Controller.Extension.EpStateChangeList) == 1);
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(PoolBlocks == 1 && Buffers == 1, "the endpoint was freed while the controller could still use it");
    NextFrame();
    HOST_CHECK(Signals);
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(!PoolBlocks && !Buffers && IsListEmpty(&Controller.Extension.EndpointList) &&
                   !Controller.Extension.PeriodicEndpoints, "the endpoint was not freed after a frame");
    Calls[0] = 0;
}

/* The controller is reset and its memory cleared while a pipe is being opened: the miniport knows nothing of it any more */
static VOID ResetController(VOID)
{
    WaitHook = NULL;
    USBPORT_NukeAllEndpoints(&Fdo);
    memset(Controller.Miniport, 0, sizeof(Controller.Miniport));
    Calls[0] = 0;
    NextFrame();
}

static VOID TestReset(VOID)
{
    USBPORT_PIPE_HANDLE Pipe;
    USBD_STATUS UsbdStatus;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed);
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 8);
    WaitHook = ResetController;
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, &UsbdStatus) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Pipe.Endpoint->Flags & ENDPOINT_FLAG_NUKE, "the opened endpoint does not know that the controller was reset");
    CHECK_CALLS("", "a reset while the endpoint becomes active");
    InterlockedOr((PLONG)&Pipe.Endpoint->Flags, ENDPOINT_FLAG_NUKE);
    CloseAll();
}

/* Another processor resets the controller while the miniport is in a call without the miniport lock */
static volatile LONG IsCalled, IsReset;
static BOOLEAN IsResetDuringCall;

static void *ResetFromSecond(void *Argument)
{
    while (!__atomic_load_n(&IsCalled, __ATOMIC_SEQ_CST))
        sched_yield();
    USBPORT_NukeAllEndpoints(&Fdo);
    __atomic_store_n(&IsReset, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static VOID LetSecondReset(VOID)
{
    ULONG i;

    __atomic_store_n(&IsCalled, 1, __ATOMIC_SEQ_CST);
    for (i = 0; i < 500 && !__atomic_load_n(&IsReset, __ATOMIC_SEQ_CST); i++)
        usleep(100);
    IsResetDuringCall = __atomic_load_n(&IsReset, __ATOMIC_SEQ_CST) != 0;
}

static MPSTATUS NTAPI OpenDuringReset(PVOID MiniPortExtension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID MiniPortEndpoint)
{
    LetSecondReset();
    return OpenEndpoint(MiniPortExtension, Properties, MiniPortEndpoint);
}

static VOID NTAPI CloseDuringReset(PVOID MiniPortExtension, PVOID MiniPortEndpoint, BOOLEAN DisablePeriodic)
{
    LetSecondReset();
    CloseEndpoint(MiniPortExtension, MiniPortEndpoint, DisablePeriodic);
}

/* A frame is counted by the processor that opens or closes, the other one only waits */
static pthread_t Opener;

static VOID NextFrameOfOpener(VOID)
{
    if (pthread_equal(pthread_self(), Opener))
        NextFrame();
    else
        usleep(100);
}

static VOID TestResetDuringCall(BOOLEAN IsClose, const char *Name)
{
    USBPORT_PIPE_HANDLE Pipe;
    pthread_t Second;

    Start(USB3_FLAGS, TOTAL_USB20_BUS_BANDWIDTH, UsbHighSpeed);
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_BULK, 0x81, 512, 0);
    Opener = pthread_self();
    WaitHook = NextFrameOfOpener;
    if (IsClose)
    {
        OpenEndpointOf(&Device, &Pipe);
        Interface.Packet.CloseEndpoint = CloseDuringReset;
    }
    else
    {
        Interface.Packet.OpenEndpoint = OpenDuringReset;
    }
    IsCalled = IsReset = 0;
    IsResetDuringCall = FALSE;
    pthread_create(&Second, NULL, ResetFromSecond, NULL);
    if (IsClose)
        CloseAll();
    else
        HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, NULL) == STATUS_SUCCESS);
    pthread_join(Second, NULL);
    HOST_CHECK_MSG(!IsResetDuringCall, "%s: the controller was reset under the miniport", Name);
    if (!IsClose)
    {
        HOST_CHECK_MSG(Pipe.Endpoint->Flags & ENDPOINT_FLAG_NUKE, "%s: the endpoint does not know of the reset", Name);
        CloseAll();
    }
}

/* Between the reset and the start of the controller nothing is opened or closed */
static ULONG ResumeWaits;

static VOID FinishResume(VOID)
{
    if (Controller.Extension.TimerFlags & USBPORT_TMFLAG_HC_RESUME)
        HOST_CHECK(!strstr(Calls, "open") && !strstr(Calls, "close"));
    if (++ResumeWaits == 3)
        Controller.Extension.TimerFlags &= ~USBPORT_TMFLAG_HC_RESUME;
    NextFrame();
}

static VOID TestOpenDuringResume(VOID)
{
    USBPORT_PIPE_HANDLE Pipe;

    Start(USB3_FLAGS, TOTAL_USB20_BUS_BANDWIDTH, UsbHighSpeed);
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_BULK, 0x81, 512, 0);
    WaitHook = FinishResume;
    ResumeWaits = 0;
    Controller.Extension.TimerFlags = USBPORT_TMFLAG_HC_RESUME;
    USBPORT_NukeAllEndpoints(&Fdo);
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, &Device, &Pipe, NULL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(ResumeWaits >= 3, "a pipe is opened before the controller runs again");
    HOST_CHECK(!(Pipe.Endpoint->Flags & ENDPOINT_FLAG_NUKE));
    Calls[0] = 0;

    ResumeWaits = 0;
    WaitHook = NULL;
    USBPORT_RemovePipeHandle(&Device, &Pipe);
    SetStateOf(Pipe.Endpoint, USBPORT_ENDPOINT_REMOVE);
    NextFrame();
    WaitHook = FinishResume;
    Controller.Extension.TimerFlags = USBPORT_TMFLAG_HC_RESUME;
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(ResumeWaits == 3 && strstr(Calls, "close"), "an endpoint is closed before the controller runs again");
    HOST_CHECK(!PoolBlocks && !Buffers);
}

int main(void)
{
    TestProperties();
    TestSuperSpeed();
    TestNoEndpoint();
    TestRootHub();
    TestUsb2();
    TestRefused();
    TestTimeout();
    TestReset();
    TestResetDuringCall(FALSE, "opening an endpoint");
    TestResetDuringCall(TRUE, "closing an endpoint");
    TestOpenDuringResume();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
