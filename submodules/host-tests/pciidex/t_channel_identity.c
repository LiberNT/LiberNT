/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What an IDE channel tells the PnP manager and the port driver about itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "idestack.h"

static VOID CheckText(PDEVICE_OBJECT Device, UCHAR MinorFunction, ULONG Type, const WCHAR *Expected, SIZE_T Bytes)
{
    IO_STACK_LOCATION Request = { .MinorFunction = MinorFunction };
    ULONG_PTR Information = 0;

    if (MinorFunction == IRP_MN_QUERY_ID)
        Request.Parameters.QueryId.IdType = Type;
    else
        Request.Parameters.QueryDeviceText.DeviceTextType = Type;
    HOST_CHECK(SendPnp(Device, &Request, &Information) == STATUS_SUCCESS && Information);
    if (!Information)
        return;
    HOST_CHECK_MSG(RtlCompareMemory((PVOID)Information, Expected, Bytes) == Bytes, "request %u, type %u of vendor %04x",
                   MinorFunction, (unsigned)Type, Config.Header.VendorID);
    ExFreePool((PVOID)Information);
}

#define CHECK_TEXT(Device, Minor, Type, Text) CheckText(Device, Minor, Type, Text, sizeof(Text))

static VOID Names(VOID)
{
    static const struct
    {
        USHORT VendorId, DeviceId;
        WCHAR Ids[48];
        ULONG Length;
    } Controllers[] =
    {
#define IDS(Vendor, Device, Name) { Vendor, Device, Name L"\0Internal_IDE_Channel\0*PNP0600\0", \
                                    sizeof(Name L"\0Internal_IDE_Channel\0*PNP0600\0") }
        IDS(0x8086, 0x7010, L"Intel-PIIX3"),
        IDS(0x8086, 0x7111, L"Intel-PIIX4"),
        IDS(0x8086, 0x1230, L"Intel-PIIX"),
        IDS(0x8086, 0x24CB, L"Intel-24cb"),
        IDS(0x1039, 0x5513, L"SiS-5513"),
        IDS(0x0E11, 0xAE33, L"Compaq-ae33"),
        IDS(0x10AD, 0x0105, L"WinBond-0105"),
        IDS(0x1050, 0x0105, L"1050-0105"),
        IDS(0x1095, 0x3112, L"CMD-3112"),
        IDS(0x10B9, 0x5229, L"ALi-5229"),
        IDS(0x1234, 0x00FA, L"1234-00fa"),
    };
    PDEVICE_OBJECT Controller, Channels[TEST_CHANNELS];
    PCM_RESOURCE_LIST Resources;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Controllers); i++)
    {
        Resources = LegacyController(Controllers[i].VendorId, Controllers[i].DeviceId);
        Controller = AddController();
        HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
        HOST_CHECK(GetChannels(Controller, Channels) == 2);
        CheckText(Channels[i % 2], IRP_MN_QUERY_ID, BusQueryHardwareIDs, Controllers[i].Ids, Controllers[i].Length);
        CHECK_TEXT(Channels[0], IRP_MN_QUERY_ID, BusQueryDeviceID, L"PCIIDE\\IDEChannel");
        CHECK_TEXT(Channels[0], IRP_MN_QUERY_ID, BusQueryCompatibleIDs, L"*PNP0600\0");
        CHECK_TEXT(Channels[0], IRP_MN_QUERY_ID, BusQueryInstanceID, L"0");
        CHECK_TEXT(Channels[1], IRP_MN_QUERY_ID, BusQueryInstanceID, L"1");
        CHECK_TEXT(Channels[0], IRP_MN_QUERY_DEVICE_TEXT, DeviceTextDescription, L"ATA Channel 0");
        CHECK_TEXT(Channels[1], IRP_MN_QUERY_DEVICE_TEXT, DeviceTextDescription, L"ATA Channel 1");
        CHECK_TEXT(Channels[1], IRP_MN_QUERY_DEVICE_TEXT, DeviceTextLocationInformation, L"Channel 1");
        HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }
}

/* Answers that do not exist leave the status of the request alone */
static VOID NoAnswer(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(0x1234, 0x1111);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];
    IO_STACK_LOCATION Request = { .MinorFunction = IRP_MN_QUERY_ID };
    PCIIDEX_CHANNEL_INTERFACE Interface = { 0 };

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    Request.Parameters.QueryId.IdType = BusQueryContainerID;
    HOST_CHECK(SendPnp(Channels[0], &Request, NULL) == STATUS_NOT_SUPPORTED);
    Request.MinorFunction = IRP_MN_QUERY_DEVICE_TEXT;
    Request.Parameters.QueryDeviceText.DeviceTextType = 5;
    HOST_CHECK(SendPnp(Channels[0], &Request, NULL) == STATUS_NOT_SUPPORTED);
    Request.MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS;
    Request.Parameters.QueryDeviceRelations.Type = BusRelations;
    HOST_CHECK(SendPnp(Channels[0], &Request, NULL) == STATUS_NOT_SUPPORTED);
    Request.Parameters.QueryDeviceRelations.Type = RemovalRelations;
    HOST_CHECK(SendPnp(Controller, &Request, NULL) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_EJECT) == STATUS_NOT_SUPPORTED);

    Request.MinorFunction = IRP_MN_QUERY_INTERFACE;
    Request.Parameters.QueryInterface.InterfaceType = &GUID_PCIIDE_INTERFACE_ROS;
    Request.Parameters.QueryInterface.Version = PCIIDEX_INTERFACE_VERSION;
    Request.Parameters.QueryInterface.Size = sizeof(Interface) - 1;
    Request.Parameters.QueryInterface.Interface = (PINTERFACE)&Interface;
    HOST_CHECK(SendPnp(Channels[0], &Request, NULL) == STATUS_NOT_SUPPORTED && !Interface.StartIo);
    Request.Parameters.QueryInterface.Size = sizeof(Interface);
    Request.Parameters.QueryInterface.Version = PCIIDEX_INTERFACE_VERSION + 1;
    HOST_CHECK(SendPnp(Channels[0], &Request, NULL) == STATUS_NOT_SUPPORTED && !Interface.StartIo);
    Request.Parameters.QueryInterface.Version = PCIIDEX_INTERFACE_VERSION;
    Request.Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    HOST_CHECK(SendPnp(Channels[0], &Request, NULL) == STATUS_NOT_SUPPORTED && !Interface.StartIo);
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
}

/* A channel on the legacy addresses asks for them, one of a controller in native mode has nothing of its own */
static VOID CheckResources(PDEVICE_OBJECT Channel, ULONG Number, ULONG Ranges)
{
    static const ULONG Ports[4][2] = { { 0x1F0, 8 }, { 0x3F6, 1 }, { 0x170, 8 }, { 0x376, 1 } };
    IO_STACK_LOCATION Request = { .MinorFunction = IRP_MN_QUERY_RESOURCES };
    ULONG_PTR Information = 0;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements;
    PIO_RESOURCE_DESCRIPTOR Range;
    PCM_RESOURCE_LIST List;
    ULONG i;

    HOST_CHECK(SendPnp(Channel, &Request, &Information) == (Ranges ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED));
    HOST_CHECK(!Information == !Ranges);
    if (Information)
    {
        List = (PCM_RESOURCE_LIST)Information;
        HOST_CHECK(List->Count == 1 && List->List[0].InterfaceType == Isa && !List->List[0].BusNumber);
        HOST_CHECK(List->List[0].PartialResourceList.Version == 1 && List->List[0].PartialResourceList.Revision == 1);
        HOST_CHECK(List->List[0].PartialResourceList.Count == Ranges + 1);
        for (i = 0; i < Ranges; i++)
        {
            Descriptor = &List->List[0].PartialResourceList.PartialDescriptors[i < 2 ? i : i + 1];
            HOST_CHECK(Descriptor->Type == CmResourceTypePort &&
                       Descriptor->ShareDisposition == CmResourceShareDeviceExclusive);
            HOST_CHECK(Descriptor->Flags == (CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE));
            HOST_CHECK(Descriptor->u.Port.Start.QuadPart == Ports[Number * 2 + i][0]);
            HOST_CHECK(Descriptor->u.Port.Length == Ports[Number * 2 + i][1]);
        }
        Descriptor = &List->List[0].PartialResourceList.PartialDescriptors[2];
        HOST_CHECK(Descriptor->Type == CmResourceTypeInterrupt &&
                   Descriptor->ShareDisposition == CmResourceShareDeviceExclusive);
        HOST_CHECK(Descriptor->Flags == CM_RESOURCE_INTERRUPT_LATCHED && Descriptor->u.Interrupt.Affinity);
        HOST_CHECK(Descriptor->u.Interrupt.Vector == 14 + Number && Descriptor->u.Interrupt.Level == 14 + Number);
        ExFreePool(List);
    }

    Information = 0;
    Request.MinorFunction = IRP_MN_QUERY_RESOURCE_REQUIREMENTS;
    HOST_CHECK(SendPnp(Channel, &Request, &Information) == (Ranges ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED));
    HOST_CHECK(!Information == !Ranges);
    if (Information)
    {
        Requirements = (PIO_RESOURCE_REQUIREMENTS_LIST)Information;
        HOST_CHECK(Requirements->InterfaceType == Isa && Requirements->AlternativeLists == 1);
        HOST_CHECK(!Requirements->BusNumber && !Requirements->SlotNumber);
        HOST_CHECK(Requirements->ListSize == FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors[Ranges + 1]));
        HOST_CHECK(Requirements->List[0].Version == 1 && Requirements->List[0].Revision == 1);
        HOST_CHECK(Requirements->List[0].Count == Ranges + 1);
        for (i = 0; i < Ranges; i++)
        {
            Range = &Requirements->List[0].Descriptors[i < 2 ? i : i + 1];
            HOST_CHECK(!Range->Option && Range->Type == CmResourceTypePort);
            HOST_CHECK(Range->ShareDisposition == CmResourceShareDeviceExclusive);
            HOST_CHECK(Range->Flags == (CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE));
            HOST_CHECK(Range->u.Port.Length == Ports[Number * 2 + i][1] && Range->u.Port.Alignment == 1);
            HOST_CHECK(Range->u.Port.MinimumAddress.QuadPart == Ports[Number * 2 + i][0]);
            HOST_CHECK(Range->u.Port.MaximumAddress.QuadPart ==
                       Ports[Number * 2 + i][0] + Ports[Number * 2 + i][1] - 1);
        }
        Range = &Requirements->List[0].Descriptors[2];
        HOST_CHECK(!Range->Option && Range->Type == CmResourceTypeInterrupt);
        HOST_CHECK(Range->ShareDisposition == CmResourceShareShared && Range->Flags == CM_RESOURCE_INTERRUPT_LATCHED);
        HOST_CHECK(Range->u.Interrupt.MinimumVector == 14 + Number && Range->u.Interrupt.MaximumVector == 14 + Number);
        ExFreePool(Requirements);
    }
}

static VOID LegacyResources(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    CheckResources(Channels[0], 0, 2);
    CheckResources(Channels[1], 1, 2);

    /* The firmware has turned the channel off */
    Config.Bytes[0x43] = 0;
    CheckResources(Channels[1], 1, 0);
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
}

/* With a single channel the addresses of the second one are held as well */
static VOID SingleChannelResources(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_ATI, 0x438C);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 1);
    CheckResources(Channels[0], 0, 4);
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
}

static VOID NativeResources(VOID)
{
    PCM_RESOURCE_LIST Resources = NativeController(FALSE);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    CheckResources(Channels[0], 0, 0);
    CheckResources(Channels[1], 1, 0);
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);

    /* A channel without its two address ranges is no device */
    Resources->List[0].PartialResourceList.PartialDescriptors[3].Type = CmResourceTypeNull;
    Controller = AddController();
    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 1);
    CHECK_TEXT(Channels[0], IRP_MN_QUERY_ID, BusQueryInstanceID, L"0");
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);

    /* In native mode the interrupt is the one of the controller */
    Resources = NativeController(FALSE);
    Resources->List[0].PartialResourceList.PartialDescriptors[5].Type = CmResourceTypeNull;
    Controller = AddController();
    HOST_CHECK(!NT_SUCCESS(Start(Controller, Resources)));
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(!Driver.DeviceObject && !Held.BusReferences);
}

static VOID Relations(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS], Same[TEST_CHANNELS];
    IO_STACK_LOCATION Request = { .MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS };
    DEVICE_CAPABILITIES Capabilities = { .Size = sizeof(Capabilities), .Version = 1 };
    ULONG_PTR Information = 0;
    PDEVICE_RELATIONS List;
    LONG References;

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2 && Channels[0] != Channels[1]);
    HOST_CHECK(GetChannels(Controller, Same) == 2 && Same[0] == Channels[0] && Same[1] == Channels[1]);
    HOST_CHECK(Channels[0]->DeviceType == FILE_DEVICE_CONTROLLER && !(Channels[0]->Flags & DO_DEVICE_INITIALIZING));
    HOST_CHECK(Channels[0]->AlignmentRequirement == ATA_MIN_BUFFER_ALIGNMENT);

    References = HostObjectReferences;
    Request.Parameters.QueryDeviceRelations.Type = TargetDeviceRelation;
    HOST_CHECK(SendPnp(Channels[1], &Request, &Information) == STATUS_SUCCESS && Information);
    List = (PDEVICE_RELATIONS)Information;
    HOST_CHECK(List->Count == 1 && List->Objects[0] == Channels[1] && HostObjectReferences == References + 1);
    ObDereferenceObject(Channels[1]);
    ExFreePool(List);

    /* The capabilities are the ones of the controller, at the address of the channel */
    Request.MinorFunction = IRP_MN_QUERY_CAPABILITIES;
    Request.Parameters.DeviceCapabilities.Capabilities = &Capabilities;
    HOST_CHECK(SendPnp(Channels[1], &Request, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Capabilities.Address == 1 && !Capabilities.UniqueID);
    HOST_CHECK(Capabilities.DeviceState[PowerSystemSleeping3] == PowerDeviceD3);
    HOST_CHECK(HostObjectReferences == References);
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
}

/* A channel with a paging file on it is neither stopped nor removed */
static VOID PagingFile(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];
    PPDO_DEVICE_EXTENSION Channel;

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    Channel = Channels[0]->DeviceExtension;
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_QUERY_STOP_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_CANCEL_STOP_DEVICE) == STATUS_SUCCESS);
    Channel->Common.PageFiles = 1;
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DEVICE_BUSY);
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_QUERY_STOP_DEVICE) == STATUS_DEVICE_BUSY);
    Channel->Common.PageFiles = 0;
    Channel->Common.DumpFiles = 1;
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DEVICE_BUSY);
    Channel->Common.DumpFiles = 0;
    Channel->Common.HibernateFiles = 1;
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DEVICE_BUSY);
    Channel->Common.HibernateFiles = 0;
    HOST_CHECK(SendMinor(Controller, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Controller, IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Controller, IRP_MN_QUERY_PNP_DEVICE_STATE) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
}

/* The bus hears of a paging file once, and the controller and the channel count it */
static VOID UsageNotification(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];
    IO_STACK_LOCATION Request = { .MinorFunction = IRP_MN_DEVICE_USAGE_NOTIFICATION };
    static const DEVICE_USAGE_NOTIFICATION_TYPE Types[] = { DeviceUsageTypePaging, DeviceUsageTypeHibernation,
                                                            DeviceUsageTypeDumpFile };
    PCOMMON_DEVICE_EXTENSION Parent, Child;
    ULONG_PTR State;
    ULONG i;

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    Parent = Controller->DeviceExtension;
    Child = Channels[0]->DeviceExtension;
    for (i = 0; i < RTL_NUMBER_OF(Types); i++)
    {
        Request.Parameters.UsageNotification.Type = Types[i];
        Request.Parameters.UsageNotification.InPath = TRUE;
        BusRequests[IRP_MN_DEVICE_USAGE_NOTIFICATION] = 0;
        HOST_CHECK(SendPnp(Channels[0], &Request, NULL) == STATUS_SUCCESS);
        HOST_CHECK_MSG(BusRequests[IRP_MN_DEVICE_USAGE_NOTIFICATION] == 1, "the bus got the notification %u times",
                       (unsigned)BusRequests[IRP_MN_DEVICE_USAGE_NOTIFICATION]);
        HOST_CHECK(Parent->PageFiles + Parent->HibernateFiles + Parent->DumpFiles == 1);
        HOST_CHECK(Child->PageFiles + Child->HibernateFiles + Child->DumpFiles == 1);
        HOST_CHECK(StateChanges == i * 2 + 1);
        HOST_CHECK(SendMinor(Channels[0], IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DEVICE_BUSY);

        Request.Parameters.UsageNotification.InPath = FALSE;
        HOST_CHECK(SendPnp(Channels[0], &Request, NULL) == STATUS_SUCCESS);
        HOST_CHECK(BusRequests[IRP_MN_DEVICE_USAGE_NOTIFICATION] == 2);
        HOST_CHECK(!Parent->PageFiles && !Parent->HibernateFiles && !Parent->DumpFiles);
        HOST_CHECK(!Child->PageFiles && !Child->HibernateFiles && !Child->DumpFiles);
    }

    /* The bus says no: nobody counts */
    BusUsageStatus = STATUS_INSUFFICIENT_RESOURCES;
    Request.Parameters.UsageNotification.InPath = TRUE;
    BusRequests[IRP_MN_DEVICE_USAGE_NOTIFICATION] = 0;
    HOST_CHECK(SendPnp(Channels[0], &Request, NULL) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(BusRequests[IRP_MN_DEVICE_USAGE_NOTIFICATION] == 1 && !Parent->DumpFiles && !Child->DumpFiles);

    Request.MinorFunction = IRP_MN_QUERY_PNP_DEVICE_STATE;
    Child->PageFiles = Parent->PageFiles = 1;
    HOST_CHECK(SendPnp(Channels[0], &Request, &State) == STATUS_SUCCESS && State == PNP_DEVICE_NOT_DISABLEABLE);
    HOST_CHECK(SendPnp(Controller, &Request, &State) == STATUS_SUCCESS && State == PNP_DEVICE_NOT_DISABLEABLE);
    Child->PageFiles = Parent->PageFiles = 0;
    HOST_CHECK(SendPnp(Channels[0], &Request, &State) == STATUS_SUCCESS && !State);
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
}

static VOID PortInterface(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];
    IO_STACK_LOCATION Request = { .MinorFunction = IRP_MN_QUERY_CAPABILITIES };
    DEVICE_CAPABILITIES Capabilities = { .Size = sizeof(Capabilities), .Version = 1 };
    PCIIDEX_CHANNEL_INTERFACE Interface;
    TEST_INTERRUPT *Interrupt;

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    HOST_CHECK(Start(Channels[1], ChannelResources(1)) == STATUS_SUCCESS);
    Interface = GetInterface(Channels[1]);
    Interrupt = (TEST_INTERRUPT *)Interface.InterruptObject;
    HOST_CHECK(Interface.Channel == 1 && Interface.ChannelObject == Channels[1] && Interface.ChannelContext);
    HOST_CHECK(Interface.TransferModeSupported == (PIO_ALL | SWDMA_MODE2 | MWDMA_MODES(1, 2)));
    HOST_CHECK(Interface.MaximumTransferLength == ATA_MAX_TRANSFER_LENGTH);
    HOST_CHECK(Interface.MaximumPhysicalPages == AdapterPages && Interface.DmaAdapter);
    HOST_CHECK(Interface.QueueDepth == 1 && Interface.MaxTargetId == 2 && !Interface.Flags && !Interface.HwSyncObject);
    HOST_CHECK(Interface.AttachChannel && Interface.AbortChannel && Interface.ResetChannel && Interface.EnumerateChannel);
    HOST_CHECK(Interface.IdentifyDevice && Interface.SetTransferMode && Interface.SetDeviceData);
    HOST_CHECK(Interface.GetInitTaskFile && Interface.DowngradeInterfaceSpeed && Interface.AllocateSlot);
    HOST_CHECK(Interface.PreparePrdTable && Interface.PrepareIo && Interface.StartIo);
    HOST_CHECK(Interface.DumpPrepare && Interface.DumpWrite && Interface.DumpFlush);
    HOST_CHECK(Interface.PortContext && Interface.PortNotification && Interface.Slots);
    HOST_CHECK(Interrupt->Vector == 15 && Interrupt->Mode == Latched && !Interrupt->Share);
    HOST_CHECK(!Interface.DowngradeInterfaceSpeed(Interface.ChannelContext));
    HOST_CHECK(!Interface.GetInitTaskFile(Interface.ChannelContext, Channels[1]));
    HOST_CHECK(CommonBufferLength == AdapterPages * sizeof(PCIIDE_PRD_TABLE_ENTRY));

    /* Fewer pages than the longest transfer has */
    HOST_CHECK(SendMinor(Channels[1], IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    AdapterPages = 17;
    HOST_CHECK(Start(Channels[1], ChannelResources(1)) == STATUS_SUCCESS);
    Interface = GetInterface(Channels[1]);
    HOST_CHECK(Interface.MaximumTransferLength == 17 << PAGE_SHIFT && Interface.MaximumPhysicalPages == 17);
    HOST_CHECK(SendMinor(Channels[1], IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    AdapterPages = 33;
    HOST_CHECK(Start(Channels[1], ChannelResources(1)) == STATUS_SUCCESS);
    HOST_CHECK(GetInterface(Channels[1]).MaximumTransferLength == ATA_MAX_TRANSFER_LENGTH);
    HOST_CHECK(SendMinor(Channels[1], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);

    /* Both channels of a native controller share its interrupt, and a simplex controller moves data for one at a time */
    Resources = NativeController(FALSE);
    Drives[0].DmaStatus |= PCIIDE_DMA_STATUS_SIMPLEX;
    HasTimingMethods = TRUE;
    Controller = AddController();
    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    HOST_CHECK(Start(Channels[0], NULL) == STATUS_SUCCESS);
    HOST_CHECK(Start(Channels[1], NULL) == STATUS_SUCCESS);
    Interface = GetInterface(Channels[0]);
    Interrupt = (TEST_INTERRUPT *)Interface.InterruptObject;
    HOST_CHECK(Interrupt->Vector == 11 && Interrupt->Mode == LevelSensitive && Interrupt->Share);
    HOST_CHECK(Interface.HwSyncObject && Interface.HwSyncObject == GetInterface(Channels[1]).HwSyncObject);
    HOST_CHECK(Interface.TransferModeSupported == (PIO_ALL | SWDMA_ALL | MWDMA_ALL | UDMA_ALL));
    Request.Parameters.DeviceCapabilities.Capabilities = &Capabilities;
    HOST_CHECK(SendPnp(Channels[1], &Request, NULL) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Capabilities.Address == 1, "channel 1 of a simplex controller has the address 0x%x",
                   (unsigned)Capabilities.Address);
    HOST_CHECK_MSG(GetTimingCalls == 2, "ACPI was asked %u times for the timings of 2 channels", (unsigned)GetTimingCalls);
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Channels[1], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && !Held.SyncObjects);
}

/* No bus master, or one that is not there: the channels move their data without DMA */
static VOID NoBusMaster(VOID)
{
    PCM_RESOURCE_LIST Resources;
    PDEVICE_OBJECT Controller, Channels[TEST_CHANNELS];
    ULONG Case, i;

    for (Case = 0; Case < 5; Case++)
    {
        Resources = LegacyController(0x1234, 0x1111);
        switch (Case)
        {
            case 0: Config.Header.Command &= ~PCI_ENABLE_BUS_MASTER; break;
            case 1: Config.Header.ProgIf &= ~PCIIDE_PROGIF_DMA_CAPABLE; break;
            case 2: Resources->List[0].PartialResourceList.PartialDescriptors[0].u.Port.Length = 8; break;
            case 3: Resources->List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeNull; break;
            case 4: Drives[1].DmaStatus = 0xFF; break;
        }
        Controller = AddController();
        HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
        HOST_CHECK(GetChannels(Controller, Channels) == 2);
        for (i = 0; i < 2; i++)
        {
            PCIIDEX_CHANNEL_INTERFACE Interface;

            HOST_CHECK(Start(Channels[i], ChannelResources(i)) == STATUS_SUCCESS);
            Interface = GetInterface(Channels[i]);
            HOST_CHECK(!Interface.DmaAdapter == !(Interface.TransferModeSupported & ~PIO_ALL));
            HOST_CHECK_MSG(!Interface.DmaAdapter == (Case < 4 || i), "case %u, channel %u: DMA %u", (unsigned)Case,
                           (unsigned)i, Interface.DmaAdapter != NULL);
            HOST_CHECK(SendMinor(Channels[i], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
        }
        HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }
}

/* The translator that turns a legacy interrupt into one of the bus is only for the interrupts of legacy channels */
static VOID InterruptTranslator(VOID)
{
    PCM_RESOURCE_LIST Resources;
    PDEVICE_OBJECT Controller;
    TRANSLATOR_INTERFACE Interface;
    IO_STACK_LOCATION Request = { .MinorFunction = IRP_MN_QUERY_INTERFACE };
    ULONG Native;

    for (Native = 0; Native < 2; Native++)
    {
        Resources = Native ? NativeController(FALSE) : LegacyController(0x1234, 0x1111);
        Controller = AddController();
        HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
        Request.Parameters.QueryInterface.InterfaceType = &GUID_TRANSLATOR_INTERFACE_STANDARD;
        Request.Parameters.QueryInterface.Interface = (PINTERFACE)&Interface;
        Request.Parameters.QueryInterface.Version = 7;
        Request.Parameters.QueryInterface.Size = sizeof(Interface);
        Request.Parameters.QueryInterface.InterfaceSpecificData = (PVOID)CmResourceTypeInterrupt;
        Translators = 0;
        HOST_CHECK(SendPnp(Controller, &Request, NULL) == (Native ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS));
        HOST_CHECK(Translators == !Native);
        Request.Parameters.QueryInterface.InterfaceSpecificData = (PVOID)CmResourceTypePort;
        HOST_CHECK(SendPnp(Controller, &Request, NULL) == STATUS_NOT_SUPPORTED && Translators == !Native);
        Request.Parameters.QueryInterface.InterfaceSpecificData = (PVOID)CmResourceTypeInterrupt;
        Request.Parameters.QueryInterface.Size = sizeof(Interface) - 1;
        HOST_CHECK(SendPnp(Controller, &Request, NULL) == STATUS_NOT_SUPPORTED && Translators == !Native);
        HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }
}

/* A controller on a bus that names no IDs has the generic one */
static VOID ControllerNames(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(0x1234, 0x1111);
    PDEVICE_OBJECT Controller = AddController();

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    CHECK_TEXT(Controller, IRP_MN_QUERY_ID, BusQueryHardwareIDs, L"*PNP0600\0");
    CHECK_TEXT(Controller, IRP_MN_QUERY_ID, BusQueryCompatibleIDs, L"*PNP0600\0");
    HOST_CHECK(BusRequests[IRP_MN_QUERY_ID] == 2);
    HOST_CHECK(SendMinor(Controller, IRP_MN_QUERY_ID) == STATUS_NOT_SUPPORTED && BusRequests[IRP_MN_QUERY_ID] == 3);
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
}

int main(void)
{
    RUN_CASE(Names);
    RUN_CASE(NoAnswer);
    RUN_CASE(LegacyResources);
    RUN_CASE(SingleChannelResources);
    RUN_CASE(NativeResources);
    RUN_CASE(Relations);
    RUN_CASE(PagingFile);
    RUN_CASE(UsageNotification);
    RUN_CASE(PortInterface);
    RUN_CASE(NoBusMaster);
    RUN_CASE(InterruptTranslator);
    RUN_CASE(ControllerNames);
    return HOST_CHECK_DONE();
}
