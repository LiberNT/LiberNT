/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The first requests to a USB device: its descriptor, its address, what its link can do, and its end when one fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_devices.h"

#define USB2 USB_MINIPORT_FLAGS_USB2
#define USB3 USB_MINIPORT_FLAGS_USB3

#define LOW_SPEED    0x0201
#define FULL_SPEED   0x0001
#define HIGH_SPEED   0x0401
#define SUPER_SPEED  0x1001
#define PORT         3
#define BOS(Length)  5, 15, (Length) & 0xFF, (Length) >> 8, 1
#define EXTENSION_20 7, 16, 2, 2, 0, 0, 0
#define CONTAINER_ID 20, 16, 4, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16
#define SUPERSPEED(U1, U2) 10, 16, 3, 0, 0x0E, 0, 1, U1, (U2) & 0xFF, (U2) >> 8

/* What the device answers */
static USB_DEVICE_DESCRIPTOR Descriptor;
static UCHAR Bos[600];
static ULONG BosReads, BadBosRead, Reads, BadReads, BadLength;
static USBD_STATUS BadStatus, AddressStatus;

static PUSBPORT_DEVICE_HANDLE New, Hub, InnerHub;
static ULONG FreeTime[32], PacketSize, FirstPacketSize;
static LONG BlocksBefore;
static ULONG EndpointsBefore, AddressesBefore, Resets, BadReset;
static USHORT ResetPort;
static LONGLONG LastAnswer;

static USBD_STATUS AnswerNew(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Setup, PULONG Length)
{
    PVOID Data = &Descriptor;
    ULONG Size = sizeof(Descriptor);

    if (Hub && Endpoint->DeviceHandle == Hub)
    {
        Record("hub%04x.%u ", Setup->wValue.W, Setup->wIndex.W);
        return USBD_STATUS_SUCCESS;
    }

    HOST_CHECK_MSG(!IsSemaphoreFree, "a request to a new device without DeviceSemaphore");
    if (Setup->bmRequestType.B == 0 && Setup->bRequest == USB_REQUEST_SET_ADDRESS)
    {
        HOST_CHECK_MSG(!Endpoint->EndpointProperties.DeviceAddress && Setup->wValue.W && Setup->wValue.W < 128 && !Setup->wIndex.W && !*Length,
                       "the device at %u gets the address %u", Endpoint->EndpointProperties.DeviceAddress, Setup->wValue.W);
        LastAnswer = WaitedTime;
        return AddressStatus;
    }

    HOST_CHECK(Setup->bmRequestType.B == 0x80 && Setup->bRequest == USB_REQUEST_GET_DESCRIPTOR && !Setup->wValue.LowByte && !Setup->wIndex.W);
    if (Setup->wValue.HiByte == USB_BOS_DESCRIPTOR_TYPE)
    {
        Data = Bos;
        Size = Bos[2] | Bos[3] << 8;
        if (++BosReads == BadBosRead)
        {
            memcpy(ControlData, Data, min(*Length, BadLength));
            *Length = min(*Length, BadLength);
            return BadStatus;
        }
    }
    else
    {
        HOST_CHECK(Setup->wValue.HiByte == USB_DEVICE_DESCRIPTOR_TYPE && *Length <= sizeof(Descriptor));
        /* A device sends as much in a packet as it says, so the controller has to know */
        HOST_CHECK_MSG(*Length <= 8 || (Endpoint->EndpointProperties.MaxPacketSize == PacketSize && Endpoint->EndpointProperties.TotalMaxPacketSize == PacketSize),
                       "%u bytes are read in packets of %u, %u", (unsigned)*Length, (unsigned)Endpoint->EndpointProperties.MaxPacketSize,
                       (unsigned)Endpoint->EndpointProperties.TotalMaxPacketSize);
        /* USB 2.0, 9.2.6.3 gives a device 2 ms to take its address, many need more */
        HOST_CHECK_MSG(*Length <= 8 || (WaitedTime - LastAnswer >= 10 * 10000 && LastWait >= -USBPORT_GetDueTime(10)), "a device is asked %d us after its last answer",
                       (int)((WaitedTime - LastAnswer) / 10));
        LastAnswer = WaitedTime;
        if (!Reads)
            FirstPacketSize = Endpoint->EndpointProperties.MaxPacketSize;
        if (BadReads & 1 << Reads++)
        {
            memcpy(ControlData, Data, min(*Length, BadLength));
            *Length = min(*Length, BadLength);
            return BadStatus;
        }
    }
    *Length = min(*Length, Size);
    memcpy(ControlData, Data, *Length);
    return USBD_STATUS_SUCCESS;
}

static MPSTATUS NTAPI ResetInController(PVOID MiniPortExtension, USHORT Port)
{
    CHECK_EXTENSION();
    HOST_CHECK(!IsSemaphoreFree && KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    ResetPort = Port;
    Record("resetport%u ", Port);
    return ++Resets == BadReset ? MP_STATUS_FAILURE : MP_STATUS_SUCCESS;
}

static VOID Start(ULONG MiniportFlags)
{
    StartBus(MiniportFlags, MiniportFlags & (USB2 | USB3) ? TOTAL_USB20_BUS_BANDWIDTH : TOTAL_USB11_BUS_BANDWIDTH);
    memcpy(FreeTime, Extension->Bandwidth, sizeof(FreeTime));
    memset(&Descriptor, 0, sizeof(Descriptor));
    Descriptor.bLength = sizeof(Descriptor);
    Descriptor.bDescriptorType = USB_DEVICE_DESCRIPTOR_TYPE;
    Descriptor.bcdUSB = 0x0200;
    Descriptor.bMaxPacketSize0 = 64;
    Descriptor.idVendor = 0x1234;
    Descriptor.idProduct = 0x5678;
    Descriptor.bNumConfigurations = 1;
    PacketSize = 64;
    BosReads = BadBosRead = Reads = BadReads = BadLength = Resets = BadReset = 0;
    BadStatus = USBD_STATUS_STALL_PID;
    AddressStatus = USBD_STATUS_SUCCESS;
    memset(Bos, 0, sizeof(Bos));
    ControlHook = AnswerNew;
    New = Hub = InnerHub = NULL;
    Calls[0] = 0;
    BlocksBefore = PoolBlocks;
    EndpointsBefore = CountList(&Extension->EndpointList);
    AddressesBefore = CountAddresses();
}

static VOID AddHub(VOID)
{
    Hub = Attach(Root, 1, UsbHighSpeed);
    HOST_CHECK(USBPORT_Initialize20Hub(&Fdo, Hub, 1) == STATUS_SUCCESS);
    Settle();
    Calls[0] = 0;
    BlocksBefore = PoolBlocks;
    EndpointsBefore = CountList(&Extension->EndpointList);
    AddressesBefore = CountAddresses();
}

static NTSTATUS CreateAt(PUSBPORT_DEVICE_HANDLE Parent, USHORT Port, USHORT PortStatus)
{
    PUSB_DEVICE_HANDLE Handle = NULL;
    NTSTATUS Status;

    Status = USBPORT_CreateDevice(&Handle, &Fdo, Parent, PortStatus, Port);
    New = NT_SUCCESS(Status) ? (PUSBPORT_DEVICE_HANDLE)Handle : NULL;
    HOST_CHECK(New || !NT_SUCCESS(Status));
    HOST_CHECK(IsSemaphoreFree && !HeldCount);
    return Status;
}

static NTSTATUS Create(USHORT PortStatus)
{
    return CreateAt(Root, PORT, PortStatus);
}

static VOID CheckNothing(const char *Name)
{
    ULONG i;

    Settle();
    HOST_CHECK_MSG(IsSemaphoreFree && !HeldCount && Root->DeviceHandleLock == 0 && (!Hub || Hub->DeviceHandleLock == 0), "%s: something stays held", Name);
    HOST_CHECK_MSG(PoolBlocks == BlocksBefore && CountList(&Extension->EndpointList) == EndpointsBefore, "%s: %d blocks of memory and %d endpoints are left", Name,
                   (int)(PoolBlocks - BlocksBefore), (int)(CountList(&Extension->EndpointList) - EndpointsBefore));
    HOST_CHECK_MSG(CountAddresses() == AddressesBefore, "%s: %u addresses are taken, not %u", Name, (unsigned)CountAddresses(), (unsigned)AddressesBefore);
    HOST_CHECK_MSG(CountList(&Extension->DeviceHandleList) == 1 + (Hub != NULL) + (InnerHub != NULL), "%s: %u devices are known", Name,
                   (unsigned)CountList(&Extension->DeviceHandleList));
    if (!Hub)
    {
        for (i = 0; i < 32 && Extension->Bandwidth[i] == FreeTime[i]; i++)
            ;
        HOST_CHECK_MSG(i == 32, "%s: frame %u has %u bit times free", Name, (unsigned)i, (unsigned)Extension->Bandwidth[i % 32]);
    }
    HOST_CHECK_MSG(!SubmittedCount, "%s: the controller still has a transfer", Name);
    CheckLockOrder();
}

static VOID CheckRefused(NTSTATUS Status, NTSTATUS Expected, const char *Name)
{
    HOST_CHECK_MSG(Status == Expected, "%s: 0x%x, not 0x%x", Name, (unsigned)Status, (unsigned)Expected);
    if (NT_SUCCESS(Status) && New)
        USBPORT_RemoveDevice(&Fdo, New, 0);
    New = NULL;
    CheckNothing(Name);
}

static VOID End(const char *Name)
{
    if (New)
        HOST_CHECK(USBPORT_RemoveDevice(&Fdo, New, 0) == STATUS_SUCCESS);
    New = NULL;
    CheckNothing(Name);
}

/* The hubs end as well */
static VOID EndHub(const char *Name)
{
    if (InnerHub)
        USBPORT_RemoveDevice(&Fdo, InnerHub, 0);
    if (Hub)
        USBPORT_RemoveDevice(&Fdo, Hub, 0);
    Hub = InnerHub = NULL;
    BlocksBefore = 0;
    EndpointsBefore = 0;
    AddressesBefore = 1;
    CheckNothing(Name);
}

static NTSTATUS Initialize(VOID)
{
    NTSTATUS Status = USBPORT_InitializeDevice(New, &Fdo);

    HOST_CHECK(IsSemaphoreFree && !HeldCount);
    return Status;
}

static VOID TestDevice(ULONG MiniportFlags, USHORT PortStatus, ULONG Speed, UCHAR RawSize, ULONG FirstSize, ULONG Size)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties;

    Start(MiniportFlags);
    Descriptor.bcdUSB = Speed == UsbSuperSpeed ? 0x0320 : 0x0210;
    Descriptor.bMaxPacketSize0 = RawSize;
    PacketSize = Size;
    HOST_CHECK_MSG(Create(PortStatus) == STATUS_SUCCESS, "speed %u, size %u", (unsigned)Speed, RawSize);
    if (!New)
        return CheckNothing("a new device");
    Properties = &New->PipeHandle.Endpoint->EndpointProperties;
    HOST_CHECK(USBPORT_ValidateDeviceHandle(&Fdo, New) && New->HubDeviceHandle == Root && New->PortNumber == PORT && !New->DeviceAddress);
    HOST_CHECK_MSG(New->DeviceSpeed == Speed && Properties->DeviceSpeed == Speed, "speed %u, not %u", (unsigned)New->DeviceSpeed, (unsigned)Speed);
    HOST_CHECK(CountList(&New->PipeHandleList) == 1 && IsListEmpty(&New->TtList) && !New->ConfigHandle && !New->Flags && !New->DeviceHandleLock);
    HOST_CHECK(New->PipeHandle.EndpointDescriptor.bLength == 7 && New->PipeHandle.EndpointDescriptor.bDescriptorType == USB_ENDPOINT_DESCRIPTOR_TYPE &&
               !New->PipeHandle.EndpointDescriptor.bmAttributes && !New->PipeHandle.EndpointDescriptor.bEndpointAddress);
    HOST_CHECK(New->DeviceDescriptor.bLength == sizeof(Descriptor) && New->DeviceDescriptor.bMaxPacketSize0 == RawSize);
    HOST_CHECK_MSG(strstr(Calls, "open00@0 activate request80.6@0 ") && CountAddresses() == AddressesBefore, "speed %u: \"%s\"", (unsigned)Speed, Calls);
    HOST_CHECK_MSG(Reads == 1, "the descriptor is read %u times at address 0", (unsigned)Reads);
    HOST_CHECK_MSG(FirstPacketSize == FirstSize, "speed %u: the first read is in packets of %u", (unsigned)Speed, (unsigned)FirstPacketSize);

    Calls[0] = 0;
    HOST_CHECK(Initialize() == STATUS_SUCCESS);
    HOST_CHECK_MSG(strstr(Calls, "request00.5@0 ") && strstr(Calls, "open00@1 activate request80.6@1 "), "speed %u: \"%s\"", (unsigned)Speed, Calls);
    HOST_CHECK(New->DeviceAddress == 1 && Properties->DeviceAddress == 1 && CountAddresses() == AddressesBefore + 1);
    HOST_CHECK_MSG(Properties->MaxPacketSize == Size && Properties->TotalMaxPacketSize == Size && New->PipeHandle.EndpointDescriptor.wMaxPacketSize == Size,
                   "speed %u: packets of %u, %u, not %u", (unsigned)Speed, (unsigned)Properties->MaxPacketSize, (unsigned)Properties->TotalMaxPacketSize, (unsigned)Size);
    HOST_CHECK(!memcmp(&New->DeviceDescriptor, &Descriptor, sizeof(Descriptor)) && !New->DeviceHandleLock && !New->Flags);
    HOST_CHECK_MSG(BosReads == (Speed == UsbSuperSpeed) && (New->LpmPolicyComputed || Speed != UsbSuperSpeed), "speed %u: %u requests for the BOS", (unsigned)Speed, (unsigned)BosReads);
    Calls[0] = 0;
    End("a new device");
    HOST_CHECK_MSG(strstr(Calls, "gone1(3,0) ") != NULL, "the controller does not learn of the end: \"%s\"", Calls);
}

static VOID TestDevices(VOID)
{
    static const UCHAR Sizes[] = { 8, 16, 32, 64 };
    ULONG i;

    for (i = 0; i < 4; i++)
        TestDevice(0, FULL_SPEED, UsbFullSpeed, Sizes[i], 8, Sizes[i]);
    TestDevice(0, LOW_SPEED, UsbLowSpeed, 8, 8, 8);
    TestDevice(USB2, HIGH_SPEED, UsbHighSpeed, 64, 64, 64);
    TestDevice(USB3, HIGH_SPEED, UsbHighSpeed, 64, 64, 64);
    TestDevice(USB3, FULL_SPEED, UsbFullSpeed, 16, 8, 16);
    TestDevice(USB3, SUPER_SPEED, UsbSuperSpeed, 9, 512, 512);
}

static VOID TestPortSpeed(VOID)
{
    static const struct
    {
        ULONG Flags;
        USHORT PortStatus;
        ULONG Speed;
    } Cases[] =
    {
        { USB3, 0x1001, UsbSuperSpeed }, { USB3, 0x1401, UsbSuperSpeed }, { USB3, 0x1C01, UsbSuperSpeed }, { USB3, 0x1201, UsbSuperSpeed },
        { USB3, 0x0401, UsbHighSpeed }, { USB3, 0x0201, UsbLowSpeed }, { USB3, 0x0801, UsbFullSpeed }, { USB3, 0x0001, UsbFullSpeed },
        { 0, 0x1001, UsbFullSpeed }, { 0, 0x1201, UsbLowSpeed }, { USB2, 0x1401, UsbHighSpeed }, { 0, 0xE101, UsbFullSpeed }
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Start(Cases[i].Flags);
        Descriptor.bcdUSB = Cases[i].Speed == UsbSuperSpeed ? 0x0300 : 0x0110;
        Descriptor.bMaxPacketSize0 = Cases[i].Speed == UsbSuperSpeed ? 9 : Cases[i].Speed == UsbHighSpeed ? 64 : 8;
        PacketSize = Cases[i].Speed == UsbSuperSpeed ? 512 : Descriptor.bMaxPacketSize0;
        HOST_CHECK_MSG(Create(Cases[i].PortStatus) == STATUS_SUCCESS && New->DeviceSpeed == Cases[i].Speed, "port status %04x on a controller 0x%x", Cases[i].PortStatus,
                       (unsigned)Cases[i].Flags);
        End("the speed of a port");
    }
}

/* USB 2.0, 5.5.3: 8, 16, 32 or 64 bytes. USB 3.2, 9.6.1: 9 stands for 512 bytes. */
static VOID TestPacketSizes(VOID)
{
    static const struct
    {
        ULONG Flags;
        USHORT PortStatus;
        ULONG Speed;
    } Cases[] = { { 0, LOW_SPEED, UsbLowSpeed }, { 0, FULL_SPEED, UsbFullSpeed }, { USB2, HIGH_SPEED, UsbHighSpeed }, { USB3, SUPER_SPEED, UsbSuperSpeed } };
    BOOLEAN IsValid;
    NTSTATUS Status;
    ULONG i, Size;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        for (Size = 0; Size < 256; Size++) /* what bMaxPacketSize0 says */
        {
            IsValid = Cases[i].Speed == UsbSuperSpeed ? Size == 9 : Size == 8 || Size == 16 || Size == 32 || Size == 64;
            Start(Cases[i].Flags);
            Descriptor.bcdUSB = Size == 9 || Cases[i].Speed == UsbSuperSpeed ? 0x0300 : 0x0200;
            Descriptor.bMaxPacketSize0 = (UCHAR)Size;
            PacketSize = Cases[i].Speed == UsbSuperSpeed ? 512 : Size;
            Status = Create(Cases[i].PortStatus);
            HOST_CHECK_MSG(Status == (IsValid ? STATUS_SUCCESS : STATUS_DEVICE_DATA_ERROR), "speed %u: a packet size of %u gives 0x%x", (unsigned)Cases[i].Speed,
                           (unsigned)Size, (unsigned)Status);
            if (New && IsValid)
            {
                Status = Initialize();
                HOST_CHECK_MSG(Status == STATUS_SUCCESS, "speed %u: a device with packets of %u is not initialized", (unsigned)Cases[i].Speed, (unsigned)Size);
                if (!NT_SUCCESS(Status))
                    New = NULL;
            }
            End("a packet size");
        }
    }
}

/* How the read number Read of the device descriptor goes wrong */
static VOID TestBadRead(ULONG Read, UCHAR Length, UCHAR Type, ULONG Sent, USBD_STATUS Status, const char *Name)
{
    Start(0);
    if (Read == 1)
        HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS);
    if (Length)
        Descriptor.bLength = Length;
    if (Type)
        Descriptor.bDescriptorType = Type;
    if (Sent != MAXULONG)
    {
        BadReads = MAXULONG;
        BadLength = Sent;
        BadStatus = Status;
    }
    CheckRefused(Read ? Initialize() : Create(FULL_SPEED), STATUS_DEVICE_DATA_ERROR, Name);
}

static VOID TestBadDescriptors(VOID)
{
    ULONG Read;

    for (Read = 0; Read < 2; Read++)
    {
        TestBadRead(Read, 17, 0, MAXULONG, 0, "a descriptor that is too short");
        TestBadRead(Read, 1, 0, MAXULONG, 0, "a descriptor of one byte");
        TestBadRead(Read, 0, 2, MAXULONG, 0, "a descriptor of another type");
        TestBadRead(Read, 0, 0, 0, USBD_STATUS_STALL_PID, "a device that stalls");
        TestBadRead(Read, 0, 0, 0, USBD_STATUS_TIMEOUT, "a device that does not answer");
        TestBadRead(Read, 0, 0, 7, USBD_STATUS_SUCCESS, "7 bytes of a descriptor");
        if (Read)
        {
            TestBadRead(Read, 0, 0, 17, USBD_STATUS_SUCCESS, "17 bytes of a descriptor");
            TestBadRead(Read, 0, 0, 18, USBD_STATUS_XACT_ERROR, "an error after the last byte");
        }
    }

    /* The first bytes only have to be there */
    Start(0);
    BadReads = 1;
    BadLength = 8;
    BadStatus = USBD_STATUS_XACT_ERROR;
    HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS && Initialize() == STATUS_SUCCESS);
    End("an error after the first bytes");

    /* The packet size is checked once more */
    Start(0);
    HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS);
    Descriptor.bMaxPacketSize0 = 7;
    CheckRefused(Initialize(), STATUS_DEVICE_DATA_ERROR, "a device that changes its packet size");
}

static VOID TestSuperSpeedAttempts(VOID)
{
    ULONG Failures;

    for (Failures = 0; Failures < 5; Failures++)
    {
        Start(USB3);
        Descriptor.bcdUSB = 0x0300;
        Descriptor.bMaxPacketSize0 = 9;
        PacketSize = 512;
        HOST_CHECK(Create(SUPER_SPEED) == STATUS_SUCCESS);
        Reads = 0;
        BadReads = (1 << Failures) - 1;
        if (Failures < 3)
        {
            HOST_CHECK_MSG(Initialize() == STATUS_SUCCESS && Reads == Failures + 1, "%u failures: %u reads", (unsigned)Failures, (unsigned)Reads);
            End("a slow device");
        }
        else
        {
            CheckRefused(Initialize(), STATUS_DEVICE_DATA_ERROR, "a device that is too slow");
            HOST_CHECK_MSG(Reads == 3, "%u reads", (unsigned)Reads);
        }
    }
}

static VOID TestAddress(VOID)
{
    PUSBPORT_DEVICE_HANDLE Last;
    ULONG i;

    Start(0);
    HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS);
    AddressStatus = USBD_STATUS_STALL_PID;
    Calls[0] = 0;
    CheckRefused(Initialize(), STATUS_UNSUCCESSFUL, "a refused address");
    HOST_CHECK_MSG(strstr(Calls, "gone0(3,0) ") != NULL, "a refused address: \"%s\"", Calls);

    Start(0);
    HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS);
    OpenStatus = MP_STATUS_NO_RESOURCES;
    Interface.Packet.OpenEndpoint = OpenEndpoint;
    CheckRefused(Initialize(), STATUS_INSUFFICIENT_RESOURCES, "a pipe that does not open at the new address");

    /* All but one address are taken */
    Start(0);
    for (i = 0; i < 4; i++)
        Extension->UsbAddressBitMap[i] = MAXULONG;
    Extension->UsbAddressBitMap[3] &= ~(1UL << 31);
    AddressesBefore = CountAddresses();
    HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS && Initialize() == STATUS_SUCCESS && New->DeviceAddress == 127);
    Last = New;
    HOST_CHECK(CreateAt(Root, 4, FULL_SPEED) == STATUS_SUCCESS);
    Calls[0] = 0;
    HOST_CHECK_MSG(Initialize() == STATUS_INSUFFICIENT_RESOURCES && !strstr(Calls, "request00.5"), "no address is left: \"%s\"", Calls);
    HOST_CHECK_MSG(CountAddresses() == 128, "no address is left: %u are taken", (unsigned)CountAddresses());
    if (CountList(&Extension->DeviceHandleList) == 3)
        USBPORT_RemoveDevice(&Fdo, New, 0);
    New = Last;
    End("no address is left");
}

/* A device with a link policy works without it as well */
static VOID TestLowMemoryAt(BOOLEAN IsSuperSpeed)
{
    static const UCHAR Capabilities[] = { BOS(15), SUPERSPEED(4, 512) };
    ULONG i, Failures = 0, WithoutPolicy = 0;
    NTSTATUS Status;
    BOOLEAN IsCreated;

    for (i = 0; i < 100; i++)
    {
        Start(IsSuperSpeed ? USB3 : 0);
        if (IsSuperSpeed)
        {
            Descriptor.bcdUSB = 0x0300;
            Descriptor.bMaxPacketSize0 = 9;
            PacketSize = 512;
            memcpy(Bos, Capabilities, sizeof(Capabilities));
        }
        HostPoolFailAfter = i;
        Status = Create(IsSuperSpeed ? SUPER_SPEED : FULL_SPEED);
        IsCreated = NT_SUCCESS(Status);
        if (IsCreated)
            Status = Initialize();
        if (HostPoolFailAfter >= 0)
        {
            HostPoolFailAfter = -1;
            HOST_CHECK(Status == STATUS_SUCCESS && New->LpmAllowU1 == IsSuperSpeed);
            End("enough memory");
            break;
        }
        HostPoolFailAfter = -1;
        Failures++;
        if (IsSuperSpeed && NT_SUCCESS(Status))
        {
            /* Otherwise the second attempt to read the descriptor had enough */
            HOST_CHECK(New->LpmPolicyComputed && New->LpmAllowU1 == New->LpmAllowU2 && !New->SsU1ExitLatency == !New->LpmAllowU1);
            if (!New->LpmAllowU1)
                WithoutPolicy++;
            End("no memory for the policy");
            continue;
        }
        HOST_CHECK_MSG(!NT_SUCCESS(Status), "allocation %u fails: 0x%x", (unsigned)i, (unsigned)Status);
        if (NT_SUCCESS(Status))
            End("low memory");
        New = NULL;
        CheckNothing("low memory");
    }
    HOST_CHECK_MSG(Failures > 8 && i < 100 && (WithoutPolicy > 6) == IsSuperSpeed, "%u allocations, %u of them for the policy", (unsigned)Failures,
                   (unsigned)WithoutPolicy);
}

static VOID TestLowMemory(VOID)
{
    TestLowMemoryAt(FALSE);
    TestLowMemoryAt(TRUE);
}

static VOID RemoveHubBefore(VOID)
{
    if (SemaphoreUses != 1)
        return;
    SemaphoreHook = NULL;
    USBPORT_RemoveDevice(&Fdo, Hub, 0);
    Hub = NULL;
}

static VOID TestLostHub(VOID)
{
    NTSTATUS Status;

    Start(USB2);
    HOST_CHECK(CreateAt((PUSBPORT_DEVICE_HANDLE)&Descriptor, 1, HIGH_SPEED) == STATUS_DEVICE_NOT_CONNECTED && !Calls[0]);
    CheckNothing("an unknown hub");

    /* The hub is unplugged when the device behind it is half created, or else directly afterwards */
    AddHub();
    SemaphoreUses = 0;
    SemaphoreHook = RemoveHubBefore;
    Status = CreateAt(Hub, 2, FULL_SPEED);
    SemaphoreHook = NULL;
    HOST_CHECK(Status == STATUS_SUCCESS);
    if (Hub)
        USBPORT_RemoveDevice(&Fdo, Hub, 0);
    Hub = NULL;
    HOST_CHECK_MSG(!New || !New->HubDeviceHandle, "the device keeps the way to a hub that is gone");
    if (New)
        HOST_CHECK(USBPORT_RemoveDevice(&Fdo, New, 0) == STATUS_SUCCESS);
    New = NULL;
    EndHub("a lost hub");

    /* A device that has ended */
    Start(0);
    HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS);
    USBPORT_RemoveDevice(&Fdo, New, 0);
    HOST_CHECK(Initialize() == STATUS_DEVICE_NOT_CONNECTED);
    New = NULL;
    CheckNothing("a device that has ended");
}

/* Only a miniport with state for every root port wants this */
static VOID TestControllerReset(VOID)
{
    Start(USB2);
    Interface.Packet.ResetDevice = ResetInController;
    HOST_CHECK(Create(HIGH_SPEED) == STATUS_SUCCESS && Resets == 1 && ResetPort == PORT);
    HOST_CHECK_MSG(!strncmp(Calls, "resetport3 query open00@0 ", 26), "\"%s\"", Calls);
    HOST_CHECK(Initialize() == STATUS_SUCCESS && Resets == 2);
    HOST_CHECK_MSG(strstr(Calls, "resetport3 request00.5@0 ") != NULL, "\"%s\"", Calls);
    End("a reset in the controller");

    Start(USB2);
    Interface.Packet.ResetDevice = ResetInController;
    BadReset = 1;
    CheckRefused(Create(HIGH_SPEED), STATUS_DEVICE_DATA_ERROR, "a refused reset");
    HOST_CHECK(!Reads && !strstr(Calls, "open"));

    Start(USB2);
    Interface.Packet.ResetDevice = ResetInController;
    BadReset = 2;
    HOST_CHECK(Create(HIGH_SPEED) == STATUS_SUCCESS);
    CheckRefused(Initialize(), STATUS_DEVICE_DATA_ERROR, "a second reset that is refused");

    /* The port of a hub is not a root port */
    Start(USB2);
    AddHub();
    Interface.Packet.ResetDevice = ResetInController;
    HOST_CHECK(CreateAt(Hub, 2, FULL_SPEED) == STATUS_SUCCESS && Initialize() == STATUS_SUCCESS && !Resets);
    End("a device behind a hub");
    EndHub("the hub");
}

/* USB 2.0, 11.24.2.3: only the buffers of the lost device are cleared, other devices use the same translator */
static VOID CheckTranslator(const char *Name, USHORT Buffer, USHORT Port)
{
    char Expected[64];

    HOST_CHECK_MSG(!strstr(Calls, "request23.9@"), "%s: the whole translator is reset: \"%s\"", Name, Calls);
    sprintf(Expected, "request23.8@%u hub%04x.%u ", Hub->DeviceAddress, Buffer, Port);
    HOST_CHECK_MSG(strstr(Calls, Expected) != NULL, "%s: no \"%s\": \"%s\"", Name, Expected, Calls);
    sprintf(Expected, "request23.8@%u hub%04x.%u ", Hub->DeviceAddress, Buffer ^ 0x8000, Port);
    HOST_CHECK_MSG(strstr(Calls, Expected) != NULL, "%s: no \"%s\": \"%s\"", Name, Expected, Calls);
}

static VOID TestTranslators(VOID)
{
    Start(USB2);
    AddHub();
    HOST_CHECK(CreateAt(Hub, 2, FULL_SPEED) == STATUS_SUCCESS && New->TtExtension && New->PipeHandle.Endpoint->TtExtension == New->TtExtension);
    HOST_CHECK_MSG(New->TtExtension->DeviceAddress == Hub->DeviceAddress, "a wrong translator");
    HOST_CHECK(Initialize() == STATUS_SUCCESS && !strstr(Calls, "hub"));
    End("a device behind a translator");

    BadReads = MAXULONG;
    Calls[0] = 0;
    CheckRefused(CreateAt(Hub, 2, FULL_SPEED), STATUS_DEVICE_DATA_ERROR, "a device that does not answer");
    CheckTranslator("a device that does not answer", 0, 1);

    BadReads = Reads = 0;
    HOST_CHECK(CreateAt(Hub, 2, FULL_SPEED) == STATUS_SUCCESS);
    BadReads = MAXULONG;
    Calls[0] = 0;
    CheckRefused(Initialize(), STATUS_DEVICE_DATA_ERROR, "a device that does not answer any more");
    CheckTranslator("a device that does not answer any more", 2 << 4, 1);

    /* A full speed hub in between has no translator, the one of the high speed hub serves it */
    InnerHub = Attach(Hub, 4, UsbFullSpeed);
    Settle();
    BlocksBefore = PoolBlocks;
    EndpointsBefore = CountList(&Extension->EndpointList);
    AddressesBefore = CountAddresses();
    BadReads = MAXULONG;
    Calls[0] = 0;
    CheckRefused(CreateAt(InnerHub, 3, LOW_SPEED), STATUS_DEVICE_DATA_ERROR, "a device behind two hubs");
    CheckTranslator("a device behind two hubs", 0, 1);

    /* A high speed device does not use it */
    Calls[0] = 0;
    CheckRefused(CreateAt(Hub, 2, HIGH_SPEED), STATUS_DEVICE_DATA_ERROR, "a high speed device");
    HOST_CHECK_MSG(!strstr(Calls, "hub"), "a high speed device: \"%s\"", Calls);
    EndHub("two hubs");

    /* An xHCI controller handles the translators of a hub itself */
    Start(USB3);
    AddHub();
    HOST_CHECK(!IsListEmpty(&Hub->TtList) && CreateAt(Hub, 2, FULL_SPEED) == STATUS_SUCCESS && !New->TtExtension);
    End("a device behind the hub of another controller");
    BadReads = MAXULONG;
    Calls[0] = 0;
    CheckRefused(CreateAt(Hub, 2, FULL_SPEED), STATUS_DEVICE_DATA_ERROR, "a device that does not answer behind it");
    HOST_CHECK_MSG(!strstr(Calls, "request23."), "a device that does not answer behind it: \"%s\"", Calls);
    EndHub("the hub of another controller");

    /* The root hub has its translators in the controller, there is nobody to ask */
    Start(USB2);
    HOST_CHECK(USBPORT_InitializeRootHubTts(&Fdo, Root, 4) == STATUS_SUCCESS);
    BlocksBefore = PoolBlocks;
    memcpy(FreeTime, Extension->Bandwidth, sizeof(FreeTime));
    HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS && New->TtExtension && New->TtExtension->TtNumber == PORT);
    End("a device at a root port with a translator");
    BadReads = MAXULONG;
    Calls[0] = 0;
    CheckRefused(Create(FULL_SPEED), STATUS_DEVICE_DATA_ERROR, "a device that does not answer at a root port");
    HOST_CHECK_MSG(!strstr(Calls, "request23."), "a device that does not answer at a root port: \"%s\"", Calls);
    USBPORT_RemoveTts(Extension, Root);
}

/* Another processor has handed the last transfer to the miniport and gives back its hold on the device only now */
static PUSBPORT_DEVICE_HANDLE Mapped;
static ULONG MappedFrames;

static USBD_STATUS AnswerEarly(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Setup, PULONG Length)
{
    if (Setup->bRequest == USB_REQUEST_GET_DESCRIPTOR && BadReads & 1 << Reads && !Mapped)
    {
        Mapped = Endpoint->DeviceHandle;
        MappedFrames = 0;
        InterlockedIncrement(&Mapped->DeviceHandleLock);
    }
    return AnswerNew(Endpoint, Setup, Length);
}

static VOID GiveBack(VOID)
{
    Serve();
    if (Mapped && ++MappedFrames == 3)
    {
        HOST_CHECK(InterlockedDecrement(&Mapped->DeviceHandleLock) >= 0);
        Mapped = NULL;
    }
}

static VOID TestLastHold(VOID)
{
    ULONG Read, i;

    for (Read = 0; Read < 2; Read++)
    {
        Start(0);
        ControlHook = AnswerEarly;
        Mapped = NULL;
        WaitHook = GiveBack;
        if (Read)
            HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS);
        Reads = Read;
        BadReads = ~0UL << Read;
        HOST_CHECK((Read ? Initialize() : Create(FULL_SPEED)) == STATUS_DEVICE_DATA_ERROR);
        for (i = 0; i < 5; i++)
            GiveBack();
        New = NULL;
        CheckNothing("a hold that ends late");
    }
}

static VOID TestHubFlag(VOID)
{
    Start(USB2);
    Descriptor.bDeviceClass = USB_DEVICE_CLASS_HUB;
    HOST_CHECK(Create(HIGH_SPEED) == STATUS_SUCCESS && Initialize() == STATUS_SUCCESS && New->Flags == DEVICE_HANDLE_FLAG_USB2HUB);
    End("a high speed hub");
    Start(0);
    Descriptor.bDeviceClass = USB_DEVICE_CLASS_HUB;
    HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS && Initialize() == STATUS_SUCCESS && !New->Flags);
    End("a full speed hub");
}

static VOID TestLink(const UCHAR *Data, ULONG Length, BOOLEAN AllowU1, BOOLEAN AllowU2, UCHAR U1, USHORT U2, const char *Name)
{
    Start(USB3);
    Descriptor.bcdUSB = 0x0300;
    Descriptor.bMaxPacketSize0 = 9;
    PacketSize = 512;
    memcpy(Bos, Data, Length);
    HOST_CHECK(Create(SUPER_SPEED) == STATUS_SUCCESS && Initialize() == STATUS_SUCCESS);
    if (!New)
        return;
    HOST_CHECK_MSG(New->LpmPolicyComputed && New->LpmAllowU1 == AllowU1 && New->LpmAllowU2 == AllowU2 && New->SsU1ExitLatency == U1 && New->SsU2ExitLatency == U2,
                   "%s: U1 %u after %u us, U2 %u after %u us", Name, New->LpmAllowU1, New->SsU1ExitLatency, New->LpmAllowU2, New->SsU2ExitLatency);
    HOST_CHECK_MSG(BosReads <= 2, "%s: %u reads", Name, (unsigned)BosReads);
    End(Name);
}

#define LINK(Data, AllowU1, AllowU2, U1, U2, Name) TestLink(Data, sizeof(Data), AllowU1, AllowU2, U1, U2, Name)

/* USB 3.2, 9.6.2: the capabilities come in any order */
static VOID TestLinkPolicy(VOID)
{
    static const UCHAR First[] = { BOS(42), SUPERSPEED(10, 2047), EXTENSION_20, CONTAINER_ID };
    static const UCHAR Second[] = { BOS(42), EXTENSION_20, SUPERSPEED(4, 512), CONTAINER_ID };
    static const UCHAR Last[] = { BOS(42), CONTAINER_ID, EXTENSION_20, SUPERSPEED(1, 1) };
    static const UCHAR Slow[] = { BOS(15), SUPERSPEED(11, 2048) }, SlowU2[] = { BOS(15), SUPERSPEED(10, 2048) }, SlowU1[] = { BOS(15), SUPERSPEED(11, 2047) };
    static const UCHAR Short[] = { BOS(14), 9, 16, 3, 0, 0x0E, 0, 1, 4, 0 }, CutOff[] = { BOS(14), SUPERSPEED(4, 512) };
    static const UCHAR Endless[] = { BOS(25), 0, 16, 3, 0, 0, 0, 0, 0, 0, 0, SUPERSPEED(4, 512) }, OtherType[] = { BOS(15), 10, 17, 3, 0, 0x0E, 0, 1, 4, 0, 2 };
    static const UCHAR OtherCapability[] = { BOS(15), 10, 16, 5, 0, 0x0E, 0, 1, 4, 0, 2 }, Empty[] = { BOS(5) }, NoLength[] = { BOS(0) };
    static const UCHAR NoBos[] = { 5, 14, 15, 0, 1, SUPERSPEED(4, 512) }, ShortBos[] = { 4, 15, 15, 0, SUPERSPEED(4, 512) };
    static const UCHAR Two[] = { BOS(25), SUPERSPEED(4, 512), SUPERSPEED(5, 513) };
    static UCHAR Long[560] = { BOS(560) };
    ULONG i;

    LINK(First, TRUE, TRUE, 10, 2047, "the first capability");
    LINK(Second, TRUE, TRUE, 4, 512, "the second capability");
    LINK(Last, TRUE, TRUE, 1, 1, "the last capability");
    LINK(Slow, FALSE, FALSE, 11, 2048, "slow links");
    LINK(SlowU1, FALSE, TRUE, 11, 2047, "a slow U1");
    LINK(SlowU2, TRUE, FALSE, 10, 2048, "a slow U2");
    LINK(Two, TRUE, TRUE, 4, 512, "two capabilities");
    LINK(Short, FALSE, FALSE, 0, 0, "a capability that is too short");
    LINK(CutOff, FALSE, FALSE, 0, 0, "a capability that is cut off");
    LINK(Endless, FALSE, FALSE, 0, 0, "a capability without a length");
    LINK(OtherType, FALSE, FALSE, 0, 0, "another descriptor");
    LINK(OtherCapability, FALSE, FALSE, 0, 0, "another capability");
    LINK(Empty, FALSE, FALSE, 0, 0, "no capability");
    HOST_CHECK_MSG(BosReads == 1, "%u reads of an empty BOS", (unsigned)BosReads);
    LINK(NoLength, FALSE, FALSE, 0, 0, "a BOS without a length");
    HOST_CHECK_MSG(BosReads == 1, "%u reads of a BOS without a length", (unsigned)BosReads);
    LINK(NoBos, FALSE, FALSE, 0, 0, "no BOS");
    LINK(ShortBos, FALSE, FALSE, 0, 0, "a BOS that is too short");
    for (i = 5; i < 545; i += 20)
        memcpy(Long + i, (const UCHAR[]){ CONTAINER_ID }, 20);
    memcpy(Long + 545, (const UCHAR[]){ SUPERSPEED(4, 512) }, 10);
    LINK(Long, TRUE, TRUE, 4, 512, "a long BOS");

    /* A device that does not tell is used all the same */
    for (i = 1; i < 3; i++)
    {
        Start(USB3);
        Descriptor.bcdUSB = 0x0300;
        Descriptor.bMaxPacketSize0 = 9;
        PacketSize = 512;
        memcpy(Bos, First, sizeof(First));
        BadBosRead = i;
        HOST_CHECK(Create(SUPER_SPEED) == STATUS_SUCCESS && Initialize() == STATUS_SUCCESS && BosReads == i);
        HOST_CHECK(New->LpmPolicyComputed && !New->LpmAllowU1 && !New->LpmAllowU2);
        End("a refused BOS");
    }

    /* Only a part of it arrives, or an error comes with it */
    for (i = 0; i < 4; i++)
    {
        Start(USB3);
        Descriptor.bcdUSB = 0x0300;
        Descriptor.bMaxPacketSize0 = 9;
        PacketSize = 512;
        memcpy(Bos, First, sizeof(First));
        BadBosRead = i < 2 ? 2 : 1;
        BadLength = i == 0 ? 12 : i == 1 ? 42 : i == 2 ? 4 : 5;
        BadStatus = i & 1 ? USBD_STATUS_XACT_ERROR : USBD_STATUS_SUCCESS;
        HOST_CHECK(Create(SUPER_SPEED) == STATUS_SUCCESS && Initialize() == STATUS_SUCCESS && !New->LpmAllowU1 && !New->SsU1ExitLatency);
        HOST_CHECK_MSG(BosReads == BadBosRead, "a part of the BOS: %u reads", (unsigned)BosReads);
        End("a part of the BOS");
    }
}

static USB_DEFAULT_PIPE_SETUP_PACKET Sent;
static ULONG SentFlags, Received, TooMuch;

VOID NTAPI MmBuildMdlForNonPagedPool(PMDL Mdl)
{
    Mdl->MdlFlags |= MDL_SOURCE_IS_NONPAGED_POOL;
}
static USBD_STATUS Reply;

static USBD_STATUS AnswerAny(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Setup, PULONG Length)
{
    PUSBPORT_TRANSFER Transfer = CONTAINING_RECORD(Submitted[SubmittedCount].Parameters, USBPORT_TRANSFER, TransferParameters);

    HOST_CHECK_MSG(Transfer->TimeOut == 5000, "a request has %u ms", (unsigned)Transfer->TimeOut);
    HOST_CHECK(!*Length || (Transfer->TransferBufferMDL && (Transfer->TransferBufferMDL->MdlFlags & MDL_SOURCE_IS_NONPAGED_POOL)));
    HOST_CHECK(Transfer->Urb->UrbHeader.UsbdDeviceHandle == Endpoint->DeviceHandle && Transfer->Urb->UrbHeader.Length == sizeof(struct _URB_CONTROL_TRANSFER));
    Sent = *Setup;
    SentFlags = Submitted[SubmittedCount].Parameters->TransferFlags;
    if (ControlData && Setup->bmRequestType.Dir == BMREQUEST_DEVICE_TO_HOST)
        memset(ControlData, 0x77, min(*Length, Received));
    *Length = min(*Length, Received) + TooMuch;
    return Reply;
}

/* What the other parts of the driver rely on */
static VOID TestSetupPacket(VOID)
{
    static UCHAR Buffer[70000];
    USB_DEFAULT_PIPE_SETUP_PACKET Setup;
    USBD_STATUS UsbdStatus;
    NTSTATUS Status;
    ULONG Length, i;

    Start(0);
    HOST_CHECK(Create(FULL_SPEED) == STATUS_SUCCESS && Initialize() == STATUS_SUCCESS);
    ControlHook = AnswerAny;
    memset(&Setup, 0, sizeof(Setup));
    Setup.bmRequestType.B = 0xA1;
    Setup.bRequest = 0x31;
    Setup.wValue.W = 0x1234;
    Setup.wIndex.W = 0x5678;
    Setup.wLength = 100;

    memset(Buffer, 0, sizeof(Buffer));
    Received = 60;
    Reply = USBD_STATUS_SUCCESS;
    Status = USBPORT_SendSetupPacket(New, &Fdo, &Setup, Buffer, 100, &Length, &UsbdStatus);
    HOST_CHECK(Status == STATUS_SUCCESS && UsbdStatus == USBD_STATUS_SUCCESS && Length == 60 && Buffer[59] == 0x77 && !Buffer[60]);
    HOST_CHECK(!memcmp(&Sent, &Setup, sizeof(Setup)));
    HOST_CHECK_MSG((SentFlags & 3) == (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK), "a read has the flags 0x%x", (unsigned)SentFlags);

    Setup.bmRequestType.B = 0x21;
    Received = 100;
    Status = USBPORT_SendSetupPacket(New, &Fdo, &Setup, Buffer, 100, &Length, NULL);
    HOST_CHECK(Status == STATUS_SUCCESS && Length == 100);
    HOST_CHECK_MSG((SentFlags & 3) == USBD_SHORT_TRANSFER_OK, "a write has the flags 0x%x", (unsigned)SentFlags);

    Setup.wLength = 0;
    HOST_CHECK(USBPORT_SendSetupPacket(New, &Fdo, &Setup, NULL, 0, NULL, NULL) == STATUS_SUCCESS);
    Reply = USBD_STATUS_STALL_PID;
    Received = 0;
    HOST_CHECK(USBPORT_SendSetupPacket(New, &Fdo, &Setup, NULL, 0, &Length, &UsbdStatus) == STATUS_UNSUCCESSFUL && UsbdStatus == USBD_STATUS_STALL_PID && !Length);
    Reply = USBD_STATUS_TIMEOUT;
    HOST_CHECK(USBPORT_SendSetupPacket(New, &Fdo, &Setup, NULL, 0, NULL, &UsbdStatus) == STATUS_UNSUCCESSFUL && UsbdStatus == USBD_STATUS_TIMEOUT);

    /* Whatever memory is missing, the caller learns it from both values */
    Reply = USBD_STATUS_SUCCESS;
    Setup.bmRequestType.B = 0xA1;
    Setup.wLength = 100;
    Received = 100;
    for (i = 0; i < 20; i++)
    {
        UsbdStatus = 0x12345;
        Length = 0x12345;
        HostPoolFailAfter = i;
        Status = USBPORT_SendSetupPacket(New, &Fdo, &Setup, Buffer, 100, &Length, &UsbdStatus);
        if (HostPoolFailAfter >= 0)
            break;
        HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES && UsbdStatus == USBD_STATUS_INSUFFICIENT_RESOURCES && !Length,
                       "allocation %u fails: 0x%x, 0x%x, %u bytes", (unsigned)i, (unsigned)Status, (unsigned)UsbdStatus, (unsigned)Length);
        HOST_CHECK(!New->DeviceHandleLock);
    }
    HostPoolFailAfter = -1;
    HOST_CHECK(i >= 2 && Status == STATUS_SUCCESS && Length == 100);

    TooMuch = 1;
    HOST_CHECK(USBPORT_SendSetupPacket(New, &Fdo, &Setup, Buffer, 100, &Length, NULL) == STATUS_SUCCESS && Length == 100);
    TooMuch = 0;

    Length = 80;
    Received = 25;
    HOST_CHECK(USBPORT_GetUsbDescriptor(New, &Fdo, USB_CONFIGURATION_DESCRIPTOR_TYPE, Buffer, &Length) == STATUS_SUCCESS && Length == 25);
    HOST_CHECK(Sent.bmRequestType.B == 0x80 && Sent.bRequest == USB_REQUEST_GET_DESCRIPTOR && Sent.wValue.W == 0x0200 && !Sent.wIndex.W && Sent.wLength == 80);

    /* The default pipe takes 4 KB at once */
    Length = 0x1001;
    HOST_CHECK(USBPORT_GetUsbDescriptor(New, &Fdo, USB_CONFIGURATION_DESCRIPTOR_TYPE, Buffer, &Length) == STATUS_INSUFFICIENT_RESOURCES && !Length);

    /* wLength has only 16 bits */
    New->PipeHandle.Endpoint->EndpointProperties.MaxTransferSize = 0x20000;
    Length = 65540;
    Received = 4;
    HOST_CHECK(USBPORT_GetUsbDescriptor(New, &Fdo, USB_CONFIGURATION_DESCRIPTOR_TYPE, Buffer, &Length) == STATUS_SUCCESS && Length == 4);
    HOST_CHECK_MSG(Sent.wLength == 65535, "65540 bytes become a request for %u", Sent.wLength);
    ControlHook = AnswerNew;
    End("control requests");
}

static VOID (*const Tests[])(VOID) =
{
    TestDevices, TestPortSpeed, TestPacketSizes, TestBadDescriptors, TestSuperSpeedAttempts, TestAddress, TestLowMemory, TestLostHub, TestControllerReset,
    TestTranslators, TestLastHold, TestHubFlag, TestLinkPolicy, TestSetupPacket
};

/* With a number only that test runs */
int main(int argc, char **argv)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    }
    return HOST_CHECK_DONE();
}
