/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The address ranges of an IDE controller, controllers with their registers elsewhere, and failing starts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "idestack.h"
#include "channels.h"

static PFDO_DEVICE_EXTENSION StartedController(PCM_RESOURCE_LIST Resources, NTSTATUS Expected)
{
    PDEVICE_OBJECT Controller = AddController();
    NTSTATUS Status = Start(Controller, Resources);

    HOST_CHECK_MSG(Status == Expected, "the controller starts with 0x%x", (unsigned)Status);
    return Controller->DeviceExtension;
}

static VOID RemoveController(PFDO_DEVICE_EXTENSION Fdo)
{
    HOST_CHECK(SendMinor(Fdo->Common.Self, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Driver.DeviceObject && !Pdo.AttachedDevice, "a device is left");
    HOST_CHECK(!Held.Mappings && !Held.SyncObjects && !Held.BusReferences && !Held.Interrupts && !Held.Adapters);
}

static VOID CheckRange(PFDO_DEVICE_EXTENSION Fdo, ULONG Bar, ULONGLONG Base, ULONG Length, ULONG Flags)
{
    HOST_CHECK_MSG(Fdo->Controller.AccessRange[Bar].Flags == Flags, "address range %u: flags 0x%x", (unsigned)Bar,
                   (unsigned)Fdo->Controller.AccessRange[Bar].Flags);
    if (!Flags)
        return;
    HOST_CHECK((ULONGLONG)(ULONG_PTR)Fdo->Controller.AccessRange[Bar].IoBase == Base);
    HOST_CHECK(Fdo->Controller.AccessRange[Bar].Length == Length);
}

/* Each address range of the controller belongs to the base address register that holds its address */
static VOID AddressRanges(VOID)
{
    PCM_RESOURCE_LIST Resources = NativeController(FALSE);
    PCM_PARTIAL_RESOURCE_DESCRIPTOR List = Resources->List[0].PartialResourceList.PartialDescriptors;
    PULONG Bars = Config.Header.u.type0.BaseAddresses;
    PFDO_DEVICE_EXTENSION Fdo;
    ULONG i;

    Fdo = StartedController(Resources, STATUS_SUCCESS);
    for (i = 0; i < 4; i++)
        CheckRange(Fdo, i, TEST_NATIVE + i * 0x10, i % 2 ? 4 : 8, RANGE_IS_VALID);
    CheckRange(Fdo, 4, TEST_BUS_MASTER, 16, RANGE_IS_VALID);
    CheckRange(Fdo, 5, 0, 0, 0);
    HOST_CHECK(Fdo->Controller.InterruptDesc.u.Interrupt.Vector == 11);
    HOST_CHECK(Fdo->Controller.Pci.VendorID == 0x1234 && Fdo->Controller.Pci.DeviceID == 0x1111);
    RemoveController(Fdo);

    /* A register without an address has no range, and a range of no register is not used */
    Resources = NativeController(FALSE);
    Bars[2] = Bars[3] = PCI_ADDRESS_IO_SPACE;
    List[2].u.Port.Start.QuadPart = 0x5000;
    List[3].Type = CmResourceTypeDevicePrivate;
    Fdo = StartedController(Resources, STATUS_SUCCESS);
    CheckRange(Fdo, 1, TEST_NATIVE + 0x10, 4, RANGE_IS_VALID);
    CheckRange(Fdo, 2, 0, 0, 0);
    CheckRange(Fdo, 3, 0, 0, 0);
    CheckRange(Fdo, 4, TEST_BUS_MASTER, 16, RANGE_IS_VALID);
    RemoveController(Fdo);

    /* Memory above 4 GB takes two registers */
    Resources = NativeController(FALSE);
    Bars[0] = 0xFE000000 | PCI_TYPE_64BIT | PCI_ADDRESS_MEMORY_PREFETCHABLE;
    Bars[1] = 0x00000230;
    List[0].Type = CmResourceTypeMemory;
    List[0].u.Memory.Start.QuadPart = 0x230FE000000ULL;
    List[0].u.Memory.Length = 0x100;
    List[1].Type = CmResourceTypeDevicePrivate;
    Fdo = StartedController(Resources, STATUS_SUCCESS);
    CheckRange(Fdo, 0, 0x230FE000000ULL, 0x100, RANGE_IS_VALID | RANGE_IS_MEMORY);
    CheckRange(Fdo, 1, 0, 0, 0);
    CheckRange(Fdo, 2, TEST_NATIVE + 0x20, 8, RANGE_IS_VALID);
    CheckRange(Fdo, 3, TEST_NATIVE + 0x30, 4, RANGE_IS_VALID);
    CheckRange(Fdo, 4, TEST_BUS_MASTER, 16, RANGE_IS_VALID);
    RemoveController(Fdo);
}

/* A range that is too short is no register block */
static VOID ShortRange(VOID)
{
    PCM_RESOURCE_LIST Resources = NativeController(FALSE);
    PFDO_DEVICE_EXTENSION Fdo;
    PDEVICE_OBJECT Channels[TEST_CHANNELS];

    Resources->List[0].PartialResourceList.PartialDescriptors[2].u.Port.Length = 4;
    Fdo = StartedController(Resources, STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Fdo->Common.Self, Channels) == 2);
    HOST_CHECK(Start(Channels[0], NULL) == STATUS_SUCCESS);
    HOST_CHECK(!NT_SUCCESS(Start(Channels[1], NULL)));
    HOST_CHECK(Held.Interrupts == 1 && Held.Adapters == 1);
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Channels[1], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    RemoveController(Fdo);
}

/* Three channels, each with the registers of a controller of its own: the start of the controller assigns them once */
static VOID OwnRegisters(VOID)
{
    static const ULONG Lengths[] = { 16, 16, 16, 16, 32, 128 };
    PCM_RESOURCE_LIST Resources = NativeController(FALSE);
    PCM_PARTIAL_RESOURCE_DESCRIPTOR List = Resources->List[0].PartialResourceList.PartialDescriptors;
    PFDO_DEVICE_EXTENSION Fdo;
    PDEVICE_OBJECT Channels[TEST_CHANNELS];
    PCHANNEL_DATA_PATA Channel;
    IDE_REGISTERS Registers[TEST_CHANNELS];
    ULONG Round, i;

    Config.Header.VendorID = PCI_VEN_VIA;
    Config.Header.DeviceID = 0x3249;
    Config.Header.SubClass = PCI_SUBCLASS_MSC_RAID_CTLR;
    List[6] = List[5];
    Resources->List[0].PartialResourceList.Count = 7;
    for (i = 0; i < 6; i++)
    {
        List[i].Type = CmResourceTypePort;
        List[i].u.Port.Start.QuadPart = i == 4 ? TEST_BUS_MASTER : TEST_NATIVE + i * 0x10;
        List[i].u.Port.Length = Lengths[i];
        Config.Header.u.type0.BaseAddresses[i] = List[i].u.Port.Start.LowPart | PCI_ADDRESS_IO_SPACE;
    }
    Drives[0].Control = TEST_NATIVE + 0x0A;
    Drives[1].Command = TEST_NATIVE + 0x10;
    Drives[1].Control = TEST_NATIVE + 0x1A;
    Fdo = StartedController(Resources, STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Fdo->Common.Self, Channels) == 3);
    for (Round = 0; Round < 3; Round++)
    {
        for (i = 0; i < 2; i++)
        {
            HOST_CHECK(Start(Channels[i], NULL) == STATUS_SUCCESS);
            Channel = (PCHANNEL_DATA_PATA)((PPDO_DEVICE_EXTENSION)Channels[i]->DeviceExtension)->ChanData;
            if (!Round)
                Registers[i] = Channel->Regs;
            HOST_CHECK((ULONG_PTR)Registers[i].Dma == TEST_BUS_MASTER + i * 8);
            HOST_CHECK_MSG(RtlEqualMemory(&Channel->Regs, &Registers[i], sizeof(IDE_REGISTERS)),
                           "start %u, channel %u has other registers, the bus master at %p", (unsigned)Round + 1, (unsigned)i,
                           Channel->Regs.Dma);
            HOST_CHECK(((TEST_INTERRUPT *)Channel->InterruptObject)->Routine == PciIdeChannelIsr);
        }
        for (i = 0; i < 2; i++)
            HOST_CHECK(SendMinor(Channels[i], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }
    RemoveController(Fdo);
}

static ULONG NTAPI ReadNothing(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return 0;
}

/* A controller whose start fails has no channels, and can be started again */
static VOID FailedStarts(VOID)
{
    PCM_RESOURCE_LIST Resources;
    PFDO_DEVICE_EXTENSION Fdo;
    PDEVICE_OBJECT Channels[TEST_CHANNELS];
    PGET_SET_DEVICE_DATA Read;
    ULONG Case;

    for (Case = 0; Case < 4; Case++)
    {
        Resources = NativeController(FALSE);
        Fdo = AddController()->DeviceExtension;
        Read = Fdo->Controller.GetBusData;
        switch (Case)
        {
            case 0: Fdo->Controller.GetBusData = ReadNothing; break;
            case 1: Config.Header.SubClass = PCI_SUBCLASS_MSC_FLOPPY_CTLR; break;
            case 2: Drives[0].DmaStatus |= PCIIDE_DMA_STATUS_SIMPLEX; Refuse.SyncObject = TRUE; break;
            case 3: Resources->List[0].PartialResourceList.PartialDescriptors[5].Type = CmResourceTypeNull; break;
        }
        HOST_CHECK(!NT_SUCCESS(Start(Fdo->Common.Self, Resources)));
        HOST_CHECK(!Held.SyncObjects);
        HOST_CHECK_MSG(GetChannels(Fdo->Common.Self, Channels) == 0, "case %u: a controller that failed to start has channels",
                       (unsigned)Case);

        Fdo->Controller.GetBusData = Read;
        Config.Header.SubClass = PCI_SUBCLASS_MSC_IDE_CTLR;
        Refuse.SyncObject = FALSE;
        Resources->List[0].PartialResourceList.PartialDescriptors[5].Type = CmResourceTypeInterrupt;
        HOST_CHECK(Start(Fdo->Common.Self, Resources) == STATUS_SUCCESS);
        HOST_CHECK(GetChannels(Fdo->Common.Self, Channels) == 2);
        HOST_CHECK(Start(Channels[1], NULL) == STATUS_SUCCESS);
        HOST_CHECK(SendMinor(Channels[1], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
        RemoveController(Fdo);
    }
}

/* The controller is not started when its bus could not start it */
static VOID BusRefuses(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010);
    PFDO_DEVICE_EXTENSION Fdo = AddController()->DeviceExtension;

    BusStartStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(Start(Fdo->Common.Self, Resources) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Fdo->Controller.ChanDataBlock);
    BusStartStatus = STATUS_SUCCESS;
    HOST_CHECK(Start(Fdo->Common.Self, Resources) == STATUS_SUCCESS && Fdo->Controller.ChanDataBlock);
    RemoveController(Fdo);
}

/* The vendor and the device lead to the file that knows the chip, and an unknown chip to the common registers */
static VOID ChipFiles(VOID)
{
    static const struct
    {
        USHORT VendorID, DeviceID;
        BOOLEAN HasTimings;
        ULONG Modes;
        NTSTATUS Status;
    } Chips[] =
    {
        { PCI_VEN_INTEL, 0x7111, TRUE, 0x3E9F },
        { PCI_VEN_AMD, 0x7441, TRUE, 0x3F1F },
        { PCI_VEN_NVIDIA, 0x01BC, TRUE, 0x3F1F },
        { PCI_VEN_ATI, 0x4376, TRUE, 0x3F1F },
        { PCI_VEN_VIA, 0x3164, TRUE, 0x3F1F },
        { PCI_VEN_CMD, 0x0649, TRUE, 0x3F1F },
        { PCI_VEN_CMD, 0xFFFF, FALSE, 0x3FFFF },
        { PCI_VEN_SERVERWORKS, 0x0212, TRUE, 0x3F1F },
        { PCI_VEN_SERVERWORKS, 0xFFFF, FALSE, 0x3FFFF },
        { PCI_VEN_PC_TECH, 0x1000, FALSE, 0x3FFFF },
        { PCI_VEN_TOSHIBA, 0x0105, TRUE, 0x3F1F },
        { 0x1234, 0x1111, FALSE, 0x3FFFF },

        /* The second file of the vendor: it does not find its registers, which this chip has in memory */
        { PCI_VEN_SERVERWORKS, 0x0240, FALSE, 0, STATUS_DEVICE_CONFIGURATION_ERROR },
    };
    PCM_RESOURCE_LIST Resources;
    PFDO_DEVICE_EXTENSION Fdo;
    PCHANNEL_DATA_COMMON Channel;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Chips); i++)
    {
        Resources = NativeController(FALSE);
        Config.Header.VendorID = Chips[i].VendorID;
        Config.Header.DeviceID = Chips[i].DeviceID;
        Fdo = AddController()->DeviceExtension;
        Status = Start(Fdo->Common.Self, Resources);
        HOST_CHECK_MSG(Status == Chips[i].Status, "chip %04x:%04x starts with 0x%x", Chips[i].VendorID,
                       Chips[i].DeviceID, (unsigned)Status);
        Channel = Fdo->Controller.Channels[0];
        if (NT_SUCCESS(Status))
        {
            HOST_CHECK_MSG(Channel->TransferModeSupported == Chips[i].Modes, "chip %04x:%04x has the modes 0x%x",
                           Chips[i].VendorID, Chips[i].DeviceID, (unsigned)Channel->TransferModeSupported);
            HOST_CHECK_MSG((Channel->SetTransferMode != PciIdeSetFirmwareMode) == Chips[i].HasTimings,
                           "chip %04x:%04x: %s", Chips[i].VendorID, Chips[i].DeviceID,
                           Chips[i].HasTimings ? "the timings are left to the firmware" : "the driver sets the timings");
        }
        RemoveController(Fdo);
    }
}

int main(void)
{
    RUN_CASE(AddressRanges);
    RUN_CASE(ShortRange);
    RUN_CASE(OwnRegisters);
    RUN_CASE(FailedStarts);
    RUN_CASE(BusRefuses);
    RUN_CASE(ChipFiles);
    return HOST_CHECK_DONE();
}
