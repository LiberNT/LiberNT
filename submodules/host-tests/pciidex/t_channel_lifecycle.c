/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An IDE channel that was turned off works again when it is turned on, and nothing is left behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "idestack.h"

static ULONG Completed, Failed;
static PVOID PortContext = &Completed;

static VOID __cdecl Notify(PORT_NOTIFICATION_TYPE NotificationType, PVOID Context, ...)
{
    HOST_CHECK(Context == PortContext && KeGetCurrentIrql() == HIGH_LEVEL);
    if (NotificationType == AtaRequestComplete)
        Completed++;
    else
        Failed++;
}

/* What the port driver does with a channel it has started, and one command that moves no data */
static VOID RunCommand(PDEVICE_OBJECT Channel, TEST_DRIVE *Drive, BOOLEAN Poll)
{
    PCIIDEX_CHANNEL_INTERFACE Interface = GetInterface(Channel);
    TEST_INTERRUPT *Interrupt = (TEST_INTERRUPT *)Interface.InterruptObject;
    ATA_IO_CONTEXT_COMMON Device = { .SectorSize = 512, .DeviceSelect = IDE_DRIVE_SELECT };
    ATA_DEVICE_REQUEST Request = { .Device = &Device, .Flags = Poll ? REQUEST_FLAG_POLL : 0 };
    PATA_DEVICE_REQUEST Slots[32] = { &Request };
    ULONG Commands = Drive->Commands;
    KIRQL OldIrql;

    HOST_CHECK(Interrupt != NULL);
    if (!Interrupt)
        return;
    *Interface.PortContext = PortContext;
    *Interface.PortNotification = Notify;
    *Interface.Slots = Slots;
    HOST_CHECK(Interface.AttachChannel(Interface.ChannelContext, TRUE) == STATUS_SUCCESS);

    Completed = Failed = 0;
    Request.TaskFile.Command = IDE_COMMAND_FLUSH_CACHE;
    Interface.PrepareIo(Interface.ChannelContext, &Request);
    OldIrql = KfRaiseIrql(HIGH_LEVEL);
    Interface.StartIo(Interface.ChannelContext, &Request);
    KeLowerIrql(OldIrql);
    HOST_CHECK_MSG(Drive->Commands == Commands + 1, "the drive got %u commands", (unsigned)(Drive->Commands - Commands));
    HOST_CHECK_MSG(Drive->Pending == !Poll, "a command that is %s interrupts: %u", Poll ? "polled" : "not polled",
                   Drive->Pending);

    if (Drive->Pending)
    {
        BOOLEAN Taken;

        OldIrql = KfRaiseIrql(HIGH_LEVEL);
        Taken = Interrupt->Routine((PKINTERRUPT)Interrupt, Interrupt->Context);
        KeLowerIrql(OldIrql);
        Drive->Pending = FALSE;
        HOST_CHECK_MSG(Taken || Poll, "the interrupt of the command was not taken");
        HOST_CHECK_MSG(!(Drive->DmaStatus & PCIIDE_DMA_STATUS_INTERRUPT), "the bus master still reports the interrupt");
        HOST_CHECK_MSG((Completed == 1 && !Failed) || Poll, "the command ended %u times, and failed %u times",
                       (unsigned)Completed, (unsigned)Failed);
    }

    OldIrql = KfRaiseIrql(HIGH_LEVEL);
    Interface.AbortChannel(Interface.ChannelContext, FALSE);
    KeLowerIrql(OldIrql);
    HOST_CHECK(Interface.AttachChannel(Interface.ChannelContext, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Drive->DeviceControl & IDE_DC_DISABLE_INTERRUPTS);
    *Interface.Slots = NULL;
}

static VOID CheckNothingHeld(VOID)
{
    HOST_CHECK_MSG(!Held.Adapters && !Held.CommonBuffers, "%d DMA adapters and %d tables are left", (int)Held.Adapters,
                   (int)Held.CommonBuffers);
    HOST_CHECK_MSG(!Held.Interrupts, "%d interrupts are connected", (int)Held.Interrupts);
    HOST_CHECK(!Configuration.AtDiskPrimaryAddressClaimed && !Configuration.AtDiskSecondaryAddressClaimed);
}

static VOID RemoveController(PDEVICE_OBJECT Controller, PDEVICE_OBJECT Channels[TEST_CHANNELS])
{
    ULONG i;

    for (i = 0; i < TEST_CHANNELS; i++)
    {
        if (Channels[i])
            HOST_CHECK(SendMinor(Channels[i], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }
    CheckNothingHeld();
    HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Driver.DeviceObject && !Pdo.AttachedDevice, "a device is left");
    HOST_CHECK_MSG(!Held.Mappings && !Held.SyncObjects && !Held.BusReferences, "%d mappings, %d locks, %d references are left",
                   (int)Held.Mappings, (int)Held.SyncObjects, (int)Held.BusReferences);
}

/* A channel that is turned off gets the remove request, and one whose resources change the stop request */
static VOID Restart(PCM_RESOURCE_LIST Resources, BOOLEAN Legacy, UCHAR Off)
{
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];
    ULONG Round, i;

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    for (Round = 0; Round < 3; Round++)
    {
        for (i = 0; i < 2; i++)
        {
            HOST_CHECK(Start(Channels[i], Legacy ? ChannelResources(i) : NULL) == STATUS_SUCCESS);
            HOST_CHECK(Held.Interrupts == (LONG)i + 1 && Held.Adapters == (LONG)i + 1 && Held.CommonBuffers == (LONG)i + 1);
        }
        HOST_CHECK(Configuration.AtDiskPrimaryAddressClaimed == Legacy);
        HOST_CHECK(Configuration.AtDiskSecondaryAddressClaimed == Legacy);

        /* A channel that is started already stays as it is */
        if (Round == 2)
        {
            HOST_CHECK(Start(Channels[0], Legacy ? ChannelResources(0) : NULL) == STATUS_SUCCESS);
            HOST_CHECK(Held.Interrupts == 2 && Held.Adapters == 2 && Held.CommonBuffers == 2);
        }
        for (i = 0; i < 2; i++)
        {
            RunCommand(Channels[i], &Drives[i], FALSE);
            RunCommand(Channels[i], &Drives[i], TRUE);
        }

        /* One channel goes, and the other one works on */
        HOST_CHECK(SendMinor(Channels[1], Off) == STATUS_SUCCESS);
        HOST_CHECK(Held.Interrupts == 1 && Held.Adapters == 1 && Held.CommonBuffers == 1);
        HOST_CHECK(!Configuration.AtDiskSecondaryAddressClaimed && Configuration.AtDiskPrimaryAddressClaimed == Legacy);
        RunCommand(Channels[0], &Drives[0], FALSE);
        HOST_CHECK(Start(Channels[1], Legacy ? ChannelResources(1) : NULL) == STATUS_SUCCESS);
        RunCommand(Channels[1], &Drives[1], Round == 1);
        RunCommand(Channels[1], &Drives[1], FALSE);
        for (i = 0; i < 2; i++)
            HOST_CHECK(SendMinor(Channels[i], Off) == STATUS_SUCCESS);
        CheckNothingHeld();
    }
    RemoveController(Controller, Channels);
}

static VOID LegacyRemoved(VOID)
{
    Restart(LegacyController(PCI_VEN_INTEL, 0x7010), TRUE, IRP_MN_REMOVE_DEVICE);
}

static VOID LegacyStopped(VOID)
{
    Restart(LegacyController(PCI_VEN_INTEL, 0x7010), TRUE, IRP_MN_STOP_DEVICE);
}

static VOID UnknownRemoved(VOID)
{
    Restart(LegacyController(0x1234, 0x1111), TRUE, IRP_MN_REMOVE_DEVICE);
}

static VOID NativeRemoved(VOID)
{
    Restart(NativeController(FALSE), FALSE, IRP_MN_REMOVE_DEVICE);
}

static VOID NativeStopped(VOID)
{
    Restart(NativeController(FALSE), FALSE, IRP_MN_STOP_DEVICE);
}

/* The firmware says once, before the controller starts, which drives it has set up for DMA */
static VOID SelectModes(PDEVICE_OBJECT Channel, ULONG Modes[2])
{
    PCIIDEX_CHANNEL_INTERFACE Interface = GetInterface(Channel);
    CHANNEL_DEVICE_CONFIG Devices[2];
    PCHANNEL_DEVICE_CONFIG List[ATA_MAX_DEVICE] = { &Devices[0], &Devices[1] };
    ULONG i;

    RtlZeroMemory(Devices, sizeof(Devices));
    for (i = 0; i < 2; i++)
    {
        Devices[i].IsFixedDisk = TRUE;
        Devices[i].SupportedModes = PIO_ALL | MWDMA_ALL | UDMA_MODES(0, 5);
        Devices[i].CurrentModes = PIO_ALL | UDMA_MODES(2, 2);
    }
    Interface.SetTransferMode(Interface.ChannelContext, List);
    for (i = 0; i < 2; i++)
    {
        HOST_CHECK(Devices[i].PioMode == PIO_MODE(4));
        Modes[i] = Devices[i].DmaMode;
    }
}

static VOID FirmwareModes(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(0x1234, 0x1111);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];
    ULONG Modes[2], Round, i;

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    for (Round = 0; Round < 3; Round++)
    {
        for (i = 0; i < 2; i++)
        {
            HOST_CHECK(Start(Channels[i], ChannelResources(i)) == STATUS_SUCCESS);
            SelectModes(Channels[i], Modes);
            HOST_CHECK_MSG(Modes[0] == (i ? PIO_MODE(0) : UDMA_MODE(2)), "start %u, channel %u, first drive: mode %u",
                           (unsigned)Round + 1, (unsigned)i, (unsigned)Modes[0]);
            HOST_CHECK_MSG(Modes[1] == UDMA_MODE(2), "start %u, channel %u, second drive: mode %u", (unsigned)Round + 1,
                           (unsigned)i, (unsigned)Modes[1]);
        }
        for (i = 0; i < 2; i++)
            HOST_CHECK(SendMinor(Channels[i], Round ? IRP_MN_STOP_DEVICE : IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }
    RemoveController(Controller, Channels);
}

/* The timings of the first start are the ones of the firmware, and stay the reference */
static VOID AcpiModes(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(0x1234, 0x1111);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];
    ULONG Modes[2], Round;

    HasTimingMethods = TRUE;
    Timing.ModeFlags = IDE_ACPI_TIMING_MODE_FLAG_INDEPENDENT_TIMINGS | IDE_ACPI_TIMING_MODE_FLAG_UDMA(0) |
                       IDE_ACPI_TIMING_MODE_FLAG_UDMA(1);
    Timing.Drive[0].PioSpeed = Timing.Drive[1].PioSpeed = 120;
    Timing.Drive[0].DmaSpeed = 20;
    Timing.Drive[1].DmaSpeed = 60;
    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    for (Round = 0; Round < 3; Round++)
    {
        HOST_CHECK(Start(Channels[0], ChannelResources(0)) == STATUS_SUCCESS);
        SelectModes(Channels[0], Modes);
        HOST_CHECK_MSG(Modes[0] == UDMA_MODE(5) && Modes[1] == UDMA_MODE(2), "start %u: modes %u and %u",
                       (unsigned)Round + 1, (unsigned)Modes[0], (unsigned)Modes[1]);
        HOST_CHECK(GetTimingCalls == Round + 2 && SetTimingCalls == Round + 1);
        HOST_CHECK(SendMinor(Channels[0], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }
    RemoveController(Controller, Channels);
}

/* A stop is there so that the resources can change */
static VOID OtherResources(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010), Moved = ChannelResources(1);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    Moved->List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeMemory;
    Moved->List[0].PartialResourceList.PartialDescriptors[0].u.Memory.Start.QuadPart = (ULONG_PTR)MappedMemory[0];
    Moved->List[0].PartialResourceList.PartialDescriptors[1].Type = CmResourceTypeMemory;
    Moved->List[0].PartialResourceList.PartialDescriptors[1].u.Memory.Start.QuadPart = (ULONG_PTR)MappedMemory[1];
    MappedMemory[0][7] = IDE_STATUS_DRDY;
    HOST_CHECK(Start(Channels[1], Moved) == STATUS_SUCCESS);
    HOST_CHECK(!Configuration.AtDiskSecondaryAddressClaimed);
    HOST_CHECK(GetInterface(Channels[1]).AttachChannel(GetInterface(Channels[1]).ChannelContext, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(MappedMemory[1][0] == (IDE_DC_ALWAYS | IDE_DC_REENABLE_CONTROLLER) && !Drives[1].DeviceControl);
    HOST_CHECK(SendMinor(Channels[1], IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);

    HOST_CHECK(Start(Channels[1], ChannelResources(1)) == STATUS_SUCCESS);
    HOST_CHECK(Configuration.AtDiskSecondaryAddressClaimed);
    RunCommand(Channels[1], &Drives[1], FALSE);
    RemoveController(Controller, Channels);
}

/* Without DMA the channel still works. Without its interrupt or its registers it does not start */
static VOID RefusedStart(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010), Short;
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];
    PCIIDEX_CHANNEL_INTERFACE Interface;
    ULONG Case;

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    for (Case = 0; Case < 2; Case++)
    {
        Refuse.Adapter = !Case;
        Refuse.CommonBuffer = Case;
        HOST_CHECK(Start(Channels[1], ChannelResources(1)) == STATUS_SUCCESS);
        HOST_CHECK(!Held.Adapters && !Held.CommonBuffers && Held.Interrupts == 1);
        Interface = GetInterface(Channels[1]);
        HOST_CHECK(!Interface.DmaAdapter && !(Interface.TransferModeSupported & ~PIO_ALL));
        HOST_CHECK(Interface.MaximumPhysicalPages == BYTES_TO_PAGES(ATA_MAX_TRANSFER_LENGTH));
        RunCommand(Channels[1], &Drives[1], FALSE);
        HOST_CHECK(SendMinor(Channels[1], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
        CheckNothingHeld();
        RtlZeroMemory(&Refuse, sizeof(Refuse));

        HOST_CHECK(Start(Channels[1], ChannelResources(1)) == STATUS_SUCCESS);
        Interface = GetInterface(Channels[1]);
        HOST_CHECK(Interface.DmaAdapter && (Interface.TransferModeSupported & MWDMA_ALL));
        HOST_CHECK(Interface.MaximumPhysicalPages == AdapterPages);
        RunCommand(Channels[1], &Drives[1], FALSE);
        HOST_CHECK(SendMinor(Channels[1], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }

    for (Case = 0; Case < 4; Case++)
    {
        Short = ChannelResources(1);
        if (Case == 3)
            Refuse.Interrupt = TRUE;
        else
            Short->List[0].PartialResourceList.PartialDescriptors[Case].Type = CmResourceTypeNull;
        HOST_CHECK(!NT_SUCCESS(Start(Channels[1], Short)));
        CheckNothingHeld();
        Refuse.Interrupt = FALSE;
        HOST_CHECK(SendMinor(Channels[1], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
        CheckNothingHeld();
        HOST_CHECK(Start(Channels[1], ChannelResources(1)) == STATUS_SUCCESS);
        RunCommand(Channels[1], &Drives[1], FALSE);
        HOST_CHECK(SendMinor(Channels[1], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }
    HOST_CHECK(!NT_SUCCESS(Start(Channels[1], NULL)));
    RemoveController(Controller, Channels);
}

/* Registers in memory that cannot be mapped are not used */
static VOID RefusedMapping(VOID)
{
    PCM_RESOURCE_LIST Resources = NativeController(TRUE);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];
    ULONG Round, Calls;

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    Refuse.Mapping = TRUE;
    HOST_CHECK(!NT_SUCCESS(Start(Channels[0], NULL)));
    HOST_CHECK(!NT_SUCCESS(Start(Channels[0], NULL)));
    CheckNothingHeld();
    HOST_CHECK(SendMinor(Channels[0], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    Refuse.Mapping = FALSE;
    for (Round = 0; Round < 2; Round++)
    {
        HOST_CHECK(Start(Channels[0], NULL) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Held.Mappings == 2, "%d ranges are mapped", (int)Held.Mappings);
        HOST_CHECK(GetInterface(Channels[0]).AttachChannel(GetInterface(Channels[0]).ChannelContext, TRUE) == STATUS_SUCCESS);
        HOST_CHECK(MappedMemory[1][2] == (IDE_DC_ALWAYS | IDE_DC_REENABLE_CONTROLLER));
        HOST_CHECK(SendMinor(Channels[0], IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
        HOST_CHECK(MappedMemory[1][2] == (IDE_DC_ALWAYS | IDE_DC_DISABLE_INTERRUPTS));
    }
    Calls = MapCalls;
    HOST_CHECK(Calls == 4);
    RemoveController(Controller, Channels);
}

static VOID RefusedMappingRemoved(VOID)
{
    PCM_RESOURCE_LIST Resources = NativeController(TRUE);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    Refuse.Mapping = TRUE;
    HOST_CHECK(!NT_SUCCESS(Start(Channels[0], NULL)));
    RemoveController(Controller, Channels);
}

/* The channel devices outlive a stop of their controller */
static VOID ControllerStopped(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS], Same[TEST_CHANNELS];
    ULONG Round, i;

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    for (Round = 0; Round < 3; Round++)
    {
        for (i = 0; i < 2; i++)
        {
            HOST_CHECK(Start(Channels[i], ChannelResources(i)) == STATUS_SUCCESS);
            RunCommand(Channels[i], &Drives[i], FALSE);
        }
        for (i = 0; i < 2; i++)
            HOST_CHECK(SendMinor(Channels[i], IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
        CheckNothingHeld();
        HOST_CHECK(SendMinor(Controller, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
        HOST_CHECK(!Held.Mappings && !Held.SyncObjects);
        HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
        HOST_CHECK(GetChannels(Controller, Same) == 2 && Same[0] == Channels[0] && Same[1] == Channels[1]);
    }
    RemoveController(Controller, Channels);
}

static VOID StoppedAndRemoved(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS];

    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    HOST_CHECK(SendMinor(Controller, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(!NT_SUCCESS(Start(Channels[0], ChannelResources(0))));
    CheckNothingHeld();
    RemoveController(Controller, Channels);
}

/* The controller takes its channel devices along */
static VOID Removed(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010);
    PDEVICE_OBJECT Controller, Channels[TEST_CHANNELS];
    ULONG Round, i;

    for (Round = 0; Round < 3; Round++)
    {
        Controller = AddController();
        HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
        HOST_CHECK(GetChannels(Controller, Channels) == 2);
        for (i = 0; i < 2; i++)
        {
            HOST_CHECK(Start(Channels[i], ChannelResources(i)) == STATUS_SUCCESS);
            RunCommand(Channels[i], &Drives[i], FALSE);
        }
        if (Round == 1)
        {
            HOST_CHECK(SendMinor(Channels[1], IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS);
            HOST_CHECK(Held.Interrupts == 1);
            HOST_CHECK(SendMinor(Channels[0], IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS);
            CheckNothingHeld();
            HOST_CHECK(SendMinor(Controller, IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS);
        }
        RemoveController(Controller, Channels);
    }
}

/* A channel the firmware has turned off is no device, and one it turns off later is reported missing and goes */
static VOID DisabledChannel(VOID)
{
    PCM_RESOURCE_LIST Resources = LegacyController(PCI_VEN_INTEL, 0x7010);
    PDEVICE_OBJECT Controller = AddController(), Channels[TEST_CHANNELS], Missing;

    Config.Bytes[0x43] = 0;
    HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
    HOST_CHECK(GetChannels(Controller, Channels) == 1);
    Config.Bytes[0x43] = 0x80;
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    HOST_CHECK(Start(Channels[1], ChannelResources(1)) == STATUS_SUCCESS);
    RunCommand(Channels[1], &Drives[1], FALSE);

    Missing = Channels[1];
    Config.Bytes[0x43] = 0;
    HOST_CHECK(GetChannels(Controller, Channels) == 1 && Channels[0] != Missing);
    HOST_CHECK(SendMinor(Missing, IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS);
    HOST_CHECK(SendMinor(Missing, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(Driver.DeviceObject && Driver.DeviceObject->NextDevice && !Driver.DeviceObject->NextDevice->NextDevice);
    CheckNothingHeld();
    Config.Bytes[0x43] = 0x80;
    HOST_CHECK(GetChannels(Controller, Channels) == 2);
    HOST_CHECK(Start(Channels[1], ChannelResources(1)) == STATUS_SUCCESS);
    RunCommand(Channels[1], &Drives[1], FALSE);
    RemoveController(Controller, Channels);
}

int main(void)
{
    RUN_CASE(LegacyRemoved);
    RUN_CASE(LegacyStopped);
    RUN_CASE(UnknownRemoved);
    RUN_CASE(NativeRemoved);
    RUN_CASE(NativeStopped);
    RUN_CASE(FirmwareModes);
    RUN_CASE(AcpiModes);
    RUN_CASE(OtherResources);
    RUN_CASE(RefusedStart);
    RUN_CASE(RefusedMapping);
    RUN_CASE(RefusedMappingRemoved);
    RUN_CASE(ControllerStopped);
    RUN_CASE(StoppedAndRemoved);
    RUN_CASE(Removed);
    RUN_CASE(DisabledChannel);
    return HOST_CHECK_DONE();
}
