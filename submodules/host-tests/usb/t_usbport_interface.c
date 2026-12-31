/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the root hub answers to the drivers of hubs and devices that ask for its interfaces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_devices.h"
#include "usbport_interface.h"

#define UNTOUCHED 0xA5
#define NAME_LENGTH (sizeof(L"USB#ROOT_HUB#1") - sizeof(WCHAR))

static USB_BUS_INTERFACE_HUB_V5 Hub;
static USB_BUS_INTERFACE_USBDI_V2 Bus;
static NTSTATUS NameStatus;

NTSTATUS NTAPI USBPORT_GetSymbolicName(PDEVICE_OBJECT Pdo, PUNICODE_STRING Name)
{
    HOST_CHECK(Pdo == &RootHubPdo);
    memset(Name, 0, sizeof(*Name));
    if (!NT_SUCCESS(NameStatus))
        return NameStatus;
    Name->Buffer = ExAllocatePoolWithTag(PagedPool, NAME_LENGTH + sizeof(WCHAR), USB_PORT_TAG);
    memcpy(Name->Buffer, L"USB#ROOT_HUB#1", NAME_LENGTH + sizeof(WCHAR));
    Name->Length = NAME_LENGTH;
    Name->MaximumLength = NAME_LENGTH + sizeof(WCHAR);
    return STATUS_SUCCESS;
}

VOID NTAPI USBPORT_RootHubPowerAndChirpAllCcPorts(PDEVICE_OBJECT FdoDevice) {}

static VOID Start(ULONG MiniportFlags, ULONG BusBandwidth)
{
    BlockCount = 0;
    StartBus(MiniportFlags, BusBandwidth);
    RootHub.FdoDevice = &Fdo;
    NameStatus = STATUS_SUCCESS;
    Hub = QueryHubInterface(&RootHubPdo);
    memset(&Bus, 0, sizeof(Bus));
    HOST_CHECK(QueryInterface(&RootHubPdo, &USB_BUS_INTERFACE_USBDI_GUID, 2, &Bus, sizeof(Bus)) == STATUS_SUCCESS);
}

static BOOLEAN IsUntouched(PVOID Buffer, SIZE_T Offset, SIZE_T Size)
{
    for (; Offset < Size; Offset++)
        if (((PUCHAR)Buffer)[Offset] != UNTOUCHED)
            return FALSE;
    return TRUE;
}

static VOID TestVersions(VOID)
{
    static const USHORT HubSizes[] = { 0x20, 0x58, 0x88, 0x90, 0x98, 0xa0 };
    static const USHORT BusSizes[] = { 0x40, 0x48, 0x50 };
    static const GUID Other = { 1, 2, 3, { 4 } };
    UCHAR Buffer[0x200];
    PINTERFACE Interface = (PINTERFACE)Buffer;
    USHORT Version;
    NTSTATUS Status;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    for (Version = 0; Version < RTL_NUMBER_OF(HubSizes); Version++)
    {
        memset(Buffer, UNTOUCHED, sizeof(Buffer));
        Status = QueryInterface(&RootHubPdo, &USB_BUS_INTERFACE_HUB_GUID, Version, Buffer, sizeof(Buffer));
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Interface->Size == HubSizes[Version] && Interface->Version == Version,
                       "hub version %u: status %x, %u bytes", Version, (unsigned)Status, Interface->Size);
        HOST_CHECK(Interface->Context == &RootHubPdo && Interface->InterfaceReference && Interface->InterfaceDereference);
        HOST_CHECK_MSG(IsUntouched(Buffer, HubSizes[Version], sizeof(Buffer)), "hub version %u is too long", Version);
        HOST_CHECK(!memcmp(Buffer + 0x10, (PUCHAR)&Hub + 0x10, min(HubSizes[Version], 0x48) - 0x10));
        if (Version)
            HOST_CHECK(!memcmp(Buffer + 0x50, (PUCHAR)&Hub + 0x50, HubSizes[Version] - 0x50));
        Interface->InterfaceReference(Interface->Context);
        Interface->InterfaceDereference(Interface->Context);
    }
    for (Version = 0; Version < RTL_NUMBER_OF(BusSizes); Version++)
    {
        memset(Buffer, UNTOUCHED, sizeof(Buffer));
        Status = QueryInterface(&RootHubPdo, &USB_BUS_INTERFACE_USBDI_GUID, Version, Buffer, sizeof(Buffer));
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Interface->Size == BusSizes[Version] && Interface->Version == Version,
                       "device version %u: status %x, %u bytes", Version, (unsigned)Status, Interface->Size);
        HOST_CHECK(Interface->Context == &RootHubPdo && Interface->InterfaceReference && Interface->InterfaceDereference);
        HOST_CHECK_MSG(IsUntouched(Buffer, BusSizes[Version], sizeof(Buffer)), "device version %u is too long", Version);
        HOST_CHECK(!memcmp(Buffer + 0x10, (PUCHAR)&Bus + 0x10, BusSizes[Version] - 0x10));
    }
    HOST_CHECK(QueryInterface(&RootHubPdo, &Other, 0, Buffer, sizeof(Buffer)) == STATUS_NOT_SUPPORTED);
}

static USBD_STATUS SendConfiguration(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Setup, PULONG Length)
{
    *Length = min(*Length, 9);
    memset(ControlData, 0x42, *Length);
    return USBD_STATUS_SUCCESS;
}

static VOID TestDescriptors(VOID)
{
    PUSBPORT_DEVICE_HANDLE Device;
    UCHAR First[32], Second[32];
    ULONG FirstLength, SecondLength;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    Device = Attach(Root, 1, UsbFullSpeed);
    ControlHook = SendConfiguration;
    Calls[0] = 0;
    FirstLength = SecondLength = sizeof(First);
    memset(First, UNTOUCHED, sizeof(First));
    HOST_CHECK(Hub.GetUsbDescriptors(&RootHubPdo, Device, First, &FirstLength, Second, &SecondLength) == STATUS_SUCCESS);
    HOST_CHECK(FirstLength == sizeof(USB_DEVICE_DESCRIPTOR) && !memcmp(First, &Device->DeviceDescriptor, FirstLength));
    HOST_CHECK(IsUntouched(First, FirstLength, sizeof(First)) && SecondLength == 9 && Second[8] == 0x42);
    CHECK_CALLS("request80.6@1 ", "both descriptors");

    FirstLength = 4;
    memset(First, UNTOUCHED, sizeof(First));
    SecondLength = 0;
    HOST_CHECK(Hub.GetUsbDescriptors(&RootHubPdo, Device, First, &FirstLength, Second, &SecondLength) == STATUS_SUCCESS);
    HOST_CHECK(FirstLength == 4 && !memcmp(First, &Device->DeviceDescriptor, 4) && IsUntouched(First, 4, sizeof(First)));
    CHECK_CALLS("", "a buffer of no length for the configuration");
}

static NTSTATUS QueryDevice(PUSBPORT_DEVICE_HANDLE Device, PVOID Buffer, ULONG Length, PULONG Copied)
{
    *Copied = 0x1234;
    return Hub.QueryDeviceInformation(&RootHubPdo, Device, Buffer, Length, Copied);
}

static VOID TestDevice(VOID)
{
    static const PIPE First[] = { { USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 8, 2 }, { USB_ENDPOINT_TYPE_BULK, 0x02, 64 } };
    static const PIPE Second[] = { { USB_ENDPOINT_TYPE_INTERRUPT, 0x83, 16, 32 }, { USB_ENDPOINT_TYPE_BULK, 0x04, 0 } };
    static const UCHAR Addresses[] = { 0x81, 0x02, 0x83, 0x04 };
    PUSBPORT_INTERFACE_HANDLE Interfaces[2];
    PUSBPORT_DEVICE_HANDLE Device, Plain;
    union
    {
        USB_DEVICE_INFORMATION_0 Device;
        UCHAR Bytes[256];
    } Buffer;
    ULONG Copied, Length, Offset, i;
    NTSTATUS Status;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    Plain = Attach(Root, 2, UsbLowSpeed);
    Device = Attach(Root, 1, UsbFullSpeed);
    Interfaces[0] = AddInterface(Device, 0, 0, First, RTL_NUMBER_OF(First));
    Interfaces[1] = AddInterface(Device, 1, 0, Second, RTL_NUMBER_OF(Second));
    Interfaces[0]->PipeHandle[0].Endpoint->EndpointProperties.ScheduleOffset = 7;
    Interfaces[1]->PipeHandle[0].Endpoint->EndpointProperties.ScheduleOffset = 21;

    memset(&Buffer, UNTOUCHED, sizeof(Buffer));
    Buffer.Device.InformationLevel = 0;
    HOST_CHECK(QueryDevice(Device, &Buffer, 7, &Copied) == STATUS_BUFFER_TOO_SMALL && !Copied);
    Buffer.Device.InformationLevel = 1;
    HOST_CHECK(QueryDevice(Device, &Buffer, sizeof(Buffer), &Copied) == STATUS_NOT_SUPPORTED && !Copied);
    Buffer.Device.InformationLevel = 0;
    Length = FIELD_OFFSET(USB_DEVICE_INFORMATION_0, PipeList) + 4 * sizeof(USB_PIPE_INFORMATION_0);
    HOST_CHECK(Length == 0x34 + 4 * 12);
    HOST_CHECK(QueryDevice(Device, &Buffer, Length - 1, &Copied) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Copied == sizeof(USB_LEVEL_INFORMATION) && Buffer.Device.ActualLength == Length && IsUntouched(&Buffer, 8, sizeof(Buffer)));

    SemaphoreUses = 0;
    HOST_CHECK(QueryDevice(Device, &Buffer, Length, &Copied) == STATUS_SUCCESS && Copied == Length);
    HOST_CHECK_MSG(SemaphoreUses == 1 && IsSemaphoreFree, "the configuration can change while the pipes are listed");
    HOST_CHECK(Buffer.Device.ActualLength == Length && Buffer.Device.NumberOfOpenPipes == 4 && IsUntouched(&Buffer, Length, sizeof(Buffer)));
    HOST_CHECK(Buffer.Device.DeviceAddress == Device->DeviceAddress && Buffer.Device.CurrentConfigurationValue == 5);
    HOST_CHECK(Buffer.Device.DeviceSpeed == UsbFullSpeed && Buffer.Device.DeviceType == Usb11Device);
    HOST_CHECK(!memcmp(&Buffer.Device.DeviceDescriptor, &Device->DeviceDescriptor, sizeof(USB_DEVICE_DESCRIPTOR)));
    for (i = 0; i < 4; i++)
    {
        Offset = i == 0 ? 7 : i == 2 ? 21 : i == 1 ? Interfaces[0]->PipeHandle[1].Endpoint->EndpointProperties.ScheduleOffset : 1;
        HOST_CHECK_MSG(Buffer.Device.PipeList[i].EndpointDescriptor.bEndpointAddress == Addresses[i] &&
                       Buffer.Device.PipeList[i].ScheduleOffset == Offset, "pipe %u is %02x with offset %u, not %02x with %u", (unsigned)i,
                       Buffer.Device.PipeList[i].EndpointDescriptor.bEndpointAddress, (unsigned)Buffer.Device.PipeList[i].ScheduleOffset,
                       Addresses[i], (unsigned)Offset);
    }

    /* Without a configuration */
    HOST_CHECK(QueryDevice(Plain, &Buffer, sizeof(Buffer), &Copied) == STATUS_SUCCESS && Copied == 0x34);
    HOST_CHECK(!Buffer.Device.NumberOfOpenPipes && !Buffer.Device.CurrentConfigurationValue && Buffer.Device.DeviceSpeed == UsbLowSpeed);

    /* The hub driver can ask for a device that is on its way out */
    Device->Flags |= DEVICE_HANDLE_FLAG_REMOVED;
    Status = QueryDevice(Device, &Buffer, sizeof(Buffer), &Copied);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_CONNECTED && !Copied && IsSemaphoreFree, "a removed device: status %x", (unsigned)Status);
}

static VOID TestDeviceType(VOID)
{
    USB_DEVICE_INFORMATION_0 Information = { 0 };
    PUSBPORT_DEVICE_HANDLE Device;
    ULONG Copied;

    Start(USB_MINIPORT_FLAGS_USB2, TOTAL_USB20_BUS_BANDWIDTH);
    Device = Attach(Root, 1, UsbHighSpeed);
    HOST_CHECK(QueryDevice(Device, &Information, sizeof(Information), &Copied) == STATUS_SUCCESS);
    HOST_CHECK(Information.DeviceSpeed == UsbHighSpeed && Information.DeviceType == Usb20Device);
}

static VOID TestController(VOID)
{
    USB_CONTROLLER_INFORMATION_0 Information;
    ULONG Copied, i;
    NTSTATUS Status;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    HOST_CHECK(sizeof(Information) == 10);
    for (i = 0; i < 2; i++)
    {
        if (i)
            Extension->Flags |= USBPORT_FLAG_SELECTIVE_SUSPEND;
        memset(&Information, UNTOUCHED, sizeof(Information));
        Information.InformationLevel = 0;
        HOST_CHECK(Hub.GetControllerInformation(&RootHubPdo, &Information, sizeof(Information), &Copied) == STATUS_SUCCESS);
        HOST_CHECK(Copied == 10 && Information.ActualLength == 10 && Information.SelectiveSuspendEnabled == i);
    }
    HOST_CHECK(Hub.GetControllerInformation(&RootHubPdo, &Information, 7, &Copied) == STATUS_BUFFER_TOO_SMALL && !Copied);
    memset(&Information, UNTOUCHED, sizeof(Information));
    Information.InformationLevel = 0;
    Status = Hub.GetControllerInformation(&RootHubPdo, &Information, 8, &Copied);
    HOST_CHECK_MSG(Status == STATUS_BUFFER_OVERFLOW, "a buffer for the length alone: status %x", (unsigned)Status);
    HOST_CHECK(Copied == 10 && Information.ActualLength == 10 && IsUntouched(&Information, 8, sizeof(Information)));
    Information.InformationLevel = 1;
    HOST_CHECK(Hub.GetControllerInformation(&RootHubPdo, &Information, 10, &Copied) == STATUS_NOT_SUPPORTED && Copied == 8);
}

static VOID TestName(VOID)
{
    WCHAR Name[20];
    ULONG Length;
    NTSTATUS Status;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    memset(Name, UNTOUCHED, sizeof(Name));
    HOST_CHECK(Hub.GetRootHubSymbolicName(&RootHubPdo, Name, NAME_LENGTH, &Length) == STATUS_SUCCESS && Length == NAME_LENGTH);
    HOST_CHECK(!memcmp(Name, L"USB#ROOT_HUB#1", NAME_LENGTH) && IsUntouched(Name, NAME_LENGTH, sizeof(Name)));
    memset(Name, UNTOUCHED, sizeof(Name));
    Status = Hub.GetRootHubSymbolicName(&RootHubPdo, Name, NAME_LENGTH - 1, &Length);
    HOST_CHECK_MSG(Status == STATUS_BUFFER_OVERFLOW, "a name that does not fit: status %x", (unsigned)Status);
    HOST_CHECK(Length == NAME_LENGTH && !Name[0] && IsUntouched(Name, 2, sizeof(Name)));
    memset(Name, UNTOUCHED, sizeof(Name));
    Hub.GetRootHubSymbolicName(&RootHubPdo, Name, 0, &Length);
    HOST_CHECK_MSG(Length == NAME_LENGTH && IsUntouched(Name, 0, sizeof(Name)), "a buffer of no length is written to");
    HOST_CHECK(!PoolBlocks);
    NameStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(Hub.GetRootHubSymbolicName(&RootHubPdo, Name, sizeof(Name), &Length) == STATUS_UNSUCCESSFUL && !Length);
}

static VOID CheckBandwidth(PCSTR Name, ULONG Consumed)
{
    WCHAR Controller[] = L"\\DosDevices\\HCD0";
    union
    {
        USB_BUS_INFORMATION_LEVEL_0 Level0;
        USB_BUS_INFORMATION_LEVEL_1 Level1;
        UCHAR Bytes[128];
    } Buffer;
    ULONG Level, Length, Size, Actual;
    NTSTATUS Status;

    Extension->CommonExtension.SymbolicLinkName.Buffer = Controller;
    Extension->CommonExtension.SymbolicLinkName.Length = sizeof(Controller) - sizeof(WCHAR);
    for (Level = 0; Level < 2; Level++)
    {
        Size = Level ? 16 + sizeof(Controller) - sizeof(WCHAR) : 8;
        Length = Actual = 0;
        Status = Bus.QueryBusInformation(&RootHubPdo, Level, NULL, &Length, &Actual);
        HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL && Actual == Size,
                       "%s, level %u: the hub driver asks for the length and gets %u, status %x", Name, (unsigned)Level, (unsigned)Actual,
                       (unsigned)Status);
        memset(&Buffer, UNTOUCHED, sizeof(Buffer));
        Length = Size - 1;
        HOST_CHECK(Bus.QueryBusInformation(&RootHubPdo, Level, &Buffer, &Length, &Actual) == STATUS_BUFFER_TOO_SMALL);
        HOST_CHECK(Actual == Size && Length == Size - 1 && IsUntouched(&Buffer, 0, sizeof(Buffer)));
        Length = sizeof(Buffer);
        HOST_CHECK(Bus.QueryBusInformation(&RootHubPdo, Level, &Buffer, &Length, Level ? &Actual : NULL) == STATUS_SUCCESS);
        HOST_CHECK(Actual == (Level ? Size : 8) && Length == Size);
        HOST_CHECK_MSG(Buffer.Level0.TotalBandwidth == Extension->TotalBusBandwidth && Buffer.Level0.ConsumedBandwidth == Consumed,
                       "%s, level %u: %u of %u are used, not %u", Name, (unsigned)Level, (unsigned)Buffer.Level0.ConsumedBandwidth,
                       (unsigned)Buffer.Level0.TotalBandwidth, (unsigned)Consumed);
        if (Level)
            HOST_CHECK(Buffer.Level1.ControllerNameLength == sizeof(Controller) - sizeof(WCHAR) &&
                       !memcmp(Buffer.Level1.ControllerNameUnicodeString, Controller, sizeof(Controller) - sizeof(WCHAR)));
    }
    HOST_CHECK(Bus.QueryBusInformation(&RootHubPdo, 2, &Buffer, &Length, &Actual) == STATUS_NOT_SUPPORTED);
}

/* An idle USB 2 bus is free, on a USB 1.1 bus a tenth is kept back and counts as used */
static VOID TestBandwidth(VOID)
{
    static const PIPE Pipes[] = { { USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 64, 1 } };
    PUSBPORT_DEVICE_HANDLE Device;
    ULONG IsUsb2, Reserve, i;
    USHORT Used;

    for (IsUsb2 = 0; IsUsb2 < 2; IsUsb2++)
    {
        Start(IsUsb2 ? USB_MINIPORT_FLAGS_USB2 : 0, IsUsb2 ? TOTAL_USB20_BUS_BANDWIDTH : TOTAL_USB11_BUS_BANDWIDTH);
        Extension->TotalBusBandwidth = Interface.Packet.MiniPortBusBandwidth;
        Reserve = Extension->TotalBusBandwidth - Extension->Bandwidth[0];
        HOST_CHECK(Reserve == Extension->TotalBusBandwidth / 10);
        CheckBandwidth(IsUsb2 ? "an idle USB 2 bus" : "an idle USB 1.1 bus", IsUsb2 ? 0 : Reserve);
        Device = Attach(Root, 1, IsUsb2 ? UsbHighSpeed : UsbFullSpeed);
        AddInterface(Device, 0, 0, Pipes, 1);
        for (Used = 0, i = 0; IsUsb2 && i < USB2_SCHEDULE_LENGTH; i++)
            Used = max(Used, Usb2.BusTime[i]);
        HOST_CHECK(Used || !IsUsb2);
        CheckBandwidth(IsUsb2 ? "a USB 2 bus with a pipe" : "a USB 1.1 bus with a pipe",
                       IsUsb2 ? Used * 64 : Extension->TotalBusBandwidth - Extension->Bandwidth[0]);
    }
}

static ULONG FrameReads;

static ULONG NTAPI CountFrameRead(PVOID MiniPortExtension)
{
    CHECK_LOCKED("Get32BitFrameNumber");
    FrameReads++;
    return 0x12345;
}

static VOID TestTime(VOID)
{
    ULONG Time = 77;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    Interface.Packet.Get32BitFrameNumber = CountFrameRead;
    HOST_CHECK(Bus.QueryBusTime(&RootHubPdo, NULL) == STATUS_INVALID_PARAMETER && !FrameReads);
    HOST_CHECK(Bus.QueryBusTime(&RootHubPdo, &Time) == STATUS_SUCCESS && Time == 0x12345 && FrameReads == 1);
    Extension->Flags |= USBPORT_FLAG_HC_SUSPEND;
    HOST_CHECK(Bus.QueryBusTime(&RootHubPdo, &Time) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Time && FrameReads == 1, "a sleeping controller is asked for its frame number, the time is %x", (unsigned)Time);
}

static VOID TestVersion(VOID)
{
    USBD_VERSION_INFORMATION Version;
    ULONG Capabilities, i;
    URB Urb;

    for (i = 0; i < 2; i++)
    {
        Start(i ? USB_MINIPORT_FLAGS_USB2 : 0, i ? TOTAL_USB20_BUS_BANDWIDTH : TOTAL_USB11_BUS_BANDWIDTH);
        Capabilities = 5;
        Bus.GetUSBDIVersion(&RootHubPdo, &Version, &Capabilities);
        HOST_CHECK(Version.USBDI_Version == 0x600 && Version.Supported_USB_Version == (i ? 0x200 : 0x110) && !Capabilities);
        Bus.GetUSBDIVersion(&RootHubPdo, NULL, NULL);
        HOST_CHECK(Bus.IsDeviceHighSpeed(&RootHubPdo) == i);
    }
    memset(&Urb, UNTOUCHED, sizeof(Urb));
    HOST_CHECK(Bus.SubmitIsoOutUrb(&RootHubPdo, &Urb) == STATUS_NOT_SUPPORTED);
    HOST_CHECK_MSG(IsUntouched(&Urb, 0, sizeof(Urb)), "a request that is not taken is changed");
    HOST_CHECK(Bus.EnumLogEntry(&RootHubPdo, 1, 2, 3, 4) == STATUS_SUCCESS);
    Hub.FlushTransfers(&RootHubPdo, NULL);
    Hub.SetDeviceHandleData(&RootHubPdo, Root, &RootHubPdo);
    HOST_CHECK(Hub.GetDeviceBusContext(&RootHubPdo, Root) == &RootHubPdo);
}

/* Windows leaves the switch to the registry */
static VOID TestSelectiveSuspend(VOID)
{
    ULONG i;
    NTSTATUS Status;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    for (i = 0; i < 2; i++)
    {
        Extension->Flags = USBPORT_FLAG_HC_STARTED | (i ? 0 : USBPORT_FLAG_SELECTIVE_SUSPEND);
        Status = Hub.ControllerSelectiveSuspend(&RootHubPdo, i != 0);
        HOST_CHECK_MSG(Status == STATUS_NOT_SUPPORTED && !!(Extension->Flags & USBPORT_FLAG_SELECTIVE_SUSPEND) == !i,
                       "a hub driver switches selective suspend %s: status %x", i ? "on" : "off", (unsigned)Status);
    }
}

static VOID NTAPI OnRootHubStart(PVOID Context) {}

static VOID TestNotification(VOID)
{
    USBPORT_ROOT_HUB_CALLBACK_DATA Data = { 0 };

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    HOST_CHECK(Hub.RootHubInitNotification(&RootHubPdo, &Data, OnRootHubStart) == STATUS_INVALID_DEVICE_STATE);
    RootHub.RootHubCallbackData = &Data;
    HostSetInterruptTime(4711);
    HOST_CHECK(Hub.RootHubInitNotification(&RootHubPdo, &Data, OnRootHubStart) == STATUS_SUCCESS);
    HOST_CHECK(Data.Callback == OnRootHubStart && Data.Context == &Data && Data.Timestamp == 4711);
    HOST_CHECK(Extension->Flags & USBPORT_FLAG_RH_INIT_CALLBACK);
    HOST_CHECK(Hub.RootHubInitNotification(&RootHubPdo, &Data, NULL) == STATUS_SUCCESS);
    HOST_CHECK(!Data.Callback && !Data.Context && !Data.Timestamp);
}

static VOID TestRemoval(VOID)
{
    PUSBPORT_DEVICE_HANDLE Device;

    Start(0, TOTAL_USB11_BUS_BANDWIDTH);
    Device = Attach(Root, 1, UsbFullSpeed);
    HOST_CHECK(USBPORT_ValidateDeviceHandle(&Fdo, Device));
    HOST_CHECK(Hub.RemoveUsbDevice(&RootHubPdo, Device, 0) == STATUS_SUCCESS);
    HOST_CHECK(!USBPORT_ValidateDeviceHandle(&Fdo, Device));
}

int main(int argc, char **argv)
{
    static VOID (*const Tests[])(VOID) = { TestVersions, TestDescriptors, TestDevice, TestDeviceType, TestController, TestName,
                                           TestBandwidth, TestTime, TestVersion, TestSelectiveSuspend, TestNotification, TestRemoval };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    return HOST_CHECK_DONE();
}
