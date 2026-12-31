/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The bus time a USB pipe reserves, in which frames, and that closing the pipe gives it back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"

#define USB3_FLAGS (USB_MINIPORT_FLAGS_USB3 | USB_MINIPORT_FLAGS_CLOSE_AT_PASSIVE)

static USBPORT_DEVICE_HANDLE Device;

static VOID Close(PUSBPORT_PIPE_HANDLE Pipe)
{
    PUSBPORT_ENDPOINT Endpoint = Pipe->Endpoint;

    USBPORT_RemovePipeHandle(&Device, Pipe);
    USBPORT_FreeBandwidth(&Fdo, Endpoint);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_REMOVE);
    NextFrame();
    USBPORT_WorkerThreadHandler(&Fdo);
}

static BOOLEAN PoolIsFull(VOID)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Controller.Extension.Bandwidth); i++)
    {
        if (Controller.Extension.Bandwidth[i] != Controller.Extension.TotalBusBandwidth)
            return FALSE;
    }
    return TRUE;
}

/* USB 2.0, 5.11.3 and 7.1.9: every byte takes 8 bits and one stuffed bit may follow 6 of them; low speed is 8 times slower */
static VOID TestBusTime(VOID)
{
    static const struct
    {
        ULONG MiniportFlags;
        ULONG BusBandwidth;
        ULONG Speed;
        UCHAR Type;
        UCHAR Address;
        USHORT MaxPacketSize;
        ULONG BusTime;
    } Cases[] =
    {
        { 0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 1023, (1023 + 9) * 56 / 6 },
        { 0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x01, 192, (192 + 9) * 56 / 6 },
        { 0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 64, (64 + 13) * 56 / 6 },
        { 0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x82, 1, (1 + 13) * 56 / 6 },
        { 0, TOTAL_USB11_BUS_BANDWIDTH, UsbLowSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, (8 + 13) * 56 / 6 * 8 },
        { 0, TOTAL_USB11_BUS_BANDWIDTH, UsbFullSpeed, USB_ENDPOINT_TYPE_BULK, 0x81, 64, 0 },
        { 0, TOTAL_USB11_BUS_BANDWIDTH, UsbLowSpeed, USB_ENDPOINT_TYPE_CONTROL, 0, 8, 0 },
        { USB3_FLAGS, TOTAL_USB20_BUS_BANDWIDTH, UsbHighSpeed, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x01, 0x1400, (3072 + 38) * 56 / 6 },
        { USB3_FLAGS, TOTAL_USB20_BUS_BANDWIDTH, UsbHighSpeed, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 1024, (1024 + 18) * 56 / 6 },
        { USB3_FLAGS, TOTAL_USB20_BUS_BANDWIDTH, UsbHighSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x01, 512, (512 + 45) * 56 / 6 },
        { USB3_FLAGS, TOTAL_USB20_BUS_BANDWIDTH, UsbHighSpeed, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 16, (16 + 25) * 56 / 6 },
    };
    USBPORT_PIPE_HANDLE Pipe;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        StartController(Cases[i].MiniportFlags, Cases[i].BusBandwidth);
        InitDevice(&Device, Cases[i].Speed, 1);
        InitPipe(&Pipe, Cases[i].Type, Cases[i].Address, Cases[i].MaxPacketSize, 1);
        OpenEndpointOf(&Device, &Pipe);
        HOST_CHECK_MSG(Pipe.Endpoint->EndpointProperties.UsbBandwidth == Cases[i].BusTime, "case %u reserves %u of a frame, not %u", i,
                       (unsigned)Pipe.Endpoint->EndpointProperties.UsbBandwidth, (unsigned)Cases[i].BusTime);
        HOST_CHECK(PoolIsFull() == !Cases[i].BusTime);
        Close(&Pipe);
        HOST_CHECK_MSG(PoolIsFull() && !PoolBlocks && !Buffers, "case %u did not give everything back", i);
    }
}

/* 2 * 640 bytes take 12114 bits, more than the 12000 of a full speed frame */
static VOID TestFullFrame(VOID)
{
    USBPORT_PIPE_HANDLE First, Second, Third;
    USBD_STATUS UsbdStatus = USBD_STATUS_SUCCESS;
    NTSTATUS Status;
    ULONG Left;

    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 1);
    InitPipe(&First, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 640, 1);
    InitPipe(&Second, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x82, 640, 1);
    InitPipe(&Third, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x83, 1023, 1);
    OpenEndpointOf(&Device, &First);
    Left = Controller.Extension.Bandwidth[0];

    Status = USBPORT_OpenPipe(&Fdo, &Device, &Second, &UsbdStatus);
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL && UsbdStatus == USBD_STATUS_NO_BANDWIDTH,
                   "two pipes that do not fit into a frame were opened: 0x%x, 0x%x", (unsigned)Status, (unsigned)UsbdStatus);
    if (NT_SUCCESS(Status))
        Close(&Second);
    HOST_CHECK(Controller.Extension.Bandwidth[0] == Left && Controller.Extension.Bandwidth[31] == Left);
    Status = USBPORT_OpenPipe(&Fdo, &Device, &Third, &UsbdStatus);
    HOST_CHECK(Status == STATUS_UNSUCCESSFUL && UsbdStatus == USBD_STATUS_NO_BANDWIDTH);
    HOST_CHECK(Controller.Extension.Bandwidth[0] == Left && PoolBlocks == 1);
    Close(&First);
    HOST_CHECK(PoolIsFull() && !PoolBlocks);
}

/* The miniports of USB 1.1 chain 63 heads to a tree, 2 * n + 1 and 2 * n + 2 lead to n. A frame starts at one of the last 32 */
static VOID AddLoad(PULONG Load, PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    ULONG Leaf, Head;

    for (Leaf = 0; Leaf < 32; Leaf++)
    {
        for (Head = 31 + Leaf; Head > Properties->Period - 1u + Properties->ScheduleOffset; Head = (Head - 1) / 2);
        if (Head == Properties->Period - 1u + Properties->ScheduleOffset)
            Load[Leaf] += Properties->UsbBandwidth;
    }
}

/* An interrupt pipe goes to the frames that have the most time left */
static VOID TestSchedule(VOID)
{
    static const struct
    {
        UCHAR Interval;
        ULONG Period;
        ULONG Offset;
    } Cases[] = { { 2, 2, 0 }, { 2, 2, 1 }, { 4, 4, 0 }, { 4, 4, 1 }, { 4, 4, 2 }, { 8, 8, 6 }, { 8, 8, 7 }, { 32, 32, 0 }, { 32, 32, 1 } };
    USBPORT_PIPE_HANDLE Pipes[RTL_NUMBER_OF(Cases)];
    PUSBPORT_ENDPOINT_PROPERTIES Properties;
    ULONG Load[32] = { 0 }, i, j;

    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 1);
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        InitPipe(&Pipes[i], USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 64, Cases[i].Interval);
        Properties = &OpenEndpointOf(&Device, &Pipes[i])->EndpointProperties;
        HOST_CHECK_MSG(Properties->Period == Cases[i].Period && Properties->ScheduleOffset == Cases[i].Offset,
                       "pipe %u goes to every %uth frame from %u", i, Properties->Period, (unsigned)Properties->ScheduleOffset);
        AddLoad(Load, Properties);
        for (j = 0; j < 32; j++)
            HOST_CHECK(Controller.Extension.Bandwidth[j] == Controller.Extension.TotalBusBandwidth - Load[j]);
    }
    HOST_CHECK(Controller.Extension.PeriodicEndpoints == RTL_NUMBER_OF(Cases));
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
        Close(&Pipes[i]);
    HOST_CHECK(PoolIsFull() && !PoolBlocks && !Controller.Extension.PeriodicEndpoints);
}

/* The fullest frame of a branch counts, and that need not be its first one */
static VOID TestFullestLeaf(VOID)
{
    USBPORT_PIPE_HANDLE First, Second, Third;

    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 1);
    InitPipe(&First, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 64, 32);
    InitPipe(&Second, USB_ENDPOINT_TYPE_INTERRUPT, 0x82, 64, 32);
    InitPipe(&Third, USB_ENDPOINT_TYPE_INTERRUPT, 0x83, 64, 16);
    OpenEndpointOf(&Device, &First);
    OpenEndpointOf(&Device, &Second);
    Close(&First);
    HOST_CHECK(Second.Endpoint->EndpointProperties.ScheduleOffset == 1);
    OpenEndpointOf(&Device, &Third);
    HOST_CHECK_MSG(Third.Endpoint->EndpointProperties.ScheduleOffset == 1, "the pipe goes to branch %u, which has a full frame",
                   (unsigned)Third.Endpoint->EndpointProperties.ScheduleOffset);
    Close(&Second);
    Close(&Third);
    HOST_CHECK(PoolIsFull() && !PoolBlocks);
}

/* Pipes are opened until the bus is full: no frame has more than its time */
static VOID TestNoOverload(VOID)
{
    static const UCHAR Intervals[][4] = { { 32, 32, 32, 32 }, { 16, 32, 16, 32 }, { 1, 2, 4, 8 }, { 32, 16, 8, 4 }, { 2, 32, 32, 32 }, { 8, 16, 2, 1 } };
    static USBPORT_PIPE_HANDLE Pipes[1024];
    ULONG Load[32], Count, Refused, i, j, Most;
    USBD_STATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Intervals); i++)
    {
        StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
        InitDevice(&Device, UsbFullSpeed, 1);
        memset(Load, 0, sizeof(Load));
        for (Count = Refused = 0; Refused < 4 && Count < RTL_NUMBER_OF(Pipes);)
        {
            InitPipe(&Pipes[Count], USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 64, Intervals[i][(Count + Refused) % 4]);
            if (!NT_SUCCESS(USBPORT_OpenPipe(&Fdo, &Device, &Pipes[Count], &Status)))
            {
                HOST_CHECK(Status == USBD_STATUS_NO_BANDWIDTH);
                Refused++;
                continue;
            }
            AddLoad(Load, &Pipes[Count++].Endpoint->EndpointProperties);
        }
        for (j = Most = 0; j < 32; j++)
            Most = max(Most, Load[j]);
        HOST_CHECK_MSG(Most <= Controller.Extension.TotalBusBandwidth, "pipes of %u, %u, %u, %u ms: a frame has %u bits for %u", Intervals[i][0],
                       Intervals[i][1], Intervals[i][2], Intervals[i][3], (unsigned)Most, (unsigned)Controller.Extension.TotalBusBandwidth);
        for (j = 0; j < 32; j++)
            HOST_CHECK(Controller.Extension.Bandwidth[j] == Controller.Extension.TotalBusBandwidth - Load[j]);
        while (Count)
            Close(&Pipes[--Count]);
        HOST_CHECK(PoolIsFull() && !PoolBlocks);
    }
}

/* SuperSpeed has no frames to share out, and a root hub is no device on the bus */
static VOID TestNothingReserved(VOID)
{
    USBPORT_PIPE_HANDLE Pipe;

    StartController(USB3_FLAGS, TOTAL_USB20_BUS_BANDWIDTH);
    InitDevice(&Device, UsbSuperSpeed, 1);
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x81, 1024, 1);
    OpenEndpointOf(&Device, &Pipe);
    HOST_CHECK(PoolIsFull() && !Pipe.Endpoint->EndpointProperties.ScheduleOffset);
    Close(&Pipe);
    HOST_CHECK(PoolIsFull());

    InitDevice(&Device, UsbHighSpeed, 1);
    Device.Flags = DEVICE_HANDLE_FLAG_ROOTHUB;
    Device.IsRootHub = TRUE;
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 8);
    OpenEndpointOf(&Device, &Pipe);
    HOST_CHECK(PoolIsFull() && !Pipe.Endpoint->EndpointProperties.ScheduleOffset);
    Close(&Pipe);
    HOST_CHECK(PoolIsFull());
}

int main(void)
{
    TestBusTime();
    TestFullFrame();
    TestSchedule();
    TestFullestLeaf();
    TestNoOverload();
    TestNothingReserved();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
