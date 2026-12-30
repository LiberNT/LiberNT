/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start of a PCI IDE controller: chip, channels, mode and bus master
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

CODE_SEG("PAGE")
NTSTATUS
PciIdeCreateChannelData(
    _In_ PATA_CONTROLLER Controller,
    _In_ ULONG HwExtensionSize)
{
    PCHANNEL_DATA_PATA ChanData;
    PUCHAR Block;
    SIZE_T Size;
    ULONG i;

    PAGED_CODE();
    ASSERT(Controller->MaxChannels != 0);

    Size = ALIGN_UP_BY(FIELD_OFFSET(CHANNEL_DATA_PATA, HwExt) + HwExtensionSize, MEMORY_ALLOCATION_ALIGNMENT);
    Block = ExAllocatePoolZero(NonPagedPool, Size * Controller->MaxChannels, TAG_PCIIDEX);
    if (!Block)
        return STATUS_INSUFFICIENT_RESOURCES;

    Controller->ChanDataBlock = Block;
    Controller->ChannelBitmap = NUM_TO_BITMAP(Controller->MaxChannels);

    for (i = 0; i < Controller->MaxChannels; ++i)
    {
        ChanData = (PCHANNEL_DATA_PATA)(Block + i * Size);
        Controller->Channels[i] = ChanData;

        ChanData->Channel = i;
        ChanData->Controller = Controller;
        ChanData->ChanInfo = CHANNEL_FLAG_IO32;
        ChanData->TransferModeSupported = PIO_ALL | SWDMA_ALL | MWDMA_ALL | UDMA_ALL;
        ChanData->AllocateMemory = PciIdeAllocateMemory;
        ChanData->FreeMemory = PciIdeFreeMemory;
        ChanData->EnableInterrupts = PataEnableInterrupts;
        ChanData->SetTransferMode = PciIdeSetFirmwareMode;
        ChanData->PreparePrdTable = PciIdePreparePrdTable;
        ChanData->PrepareIo = PataPrepareIo;
        ChanData->StartIo = PataStartIo;
        ChanData->LoadTaskFile = PataLoadTaskFile;
        ChanData->SaveTaskFile = PataSaveTaskFile;
        ChanData->ReadStatus = PataReadStatus;
        KeInitializeDpc(&ChanData->PollingTimerDpc, PataPollingTimerDpc, ChanData);
    }

    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
IDE_CHANNEL_STATE
PciIdeGetChannelState(
    _In_ PATA_CONTROLLER Controller,
    _In_ ULONG Channel)
{
    const ATA_PCI_ENABLE_BITS* EnableBits;
    const ULONG Range = Channel * 2;

    PAGED_CODE();

    /* The bus gives no address ranges to a native channel that is turned off */
    if ((Controller->Flags & CTRL_FLAG_NATIVE_PCI) && !(Controller->Flags & CTRL_FLAG_MANUAL_RES))
    {
        if (!(Controller->AccessRange[Range].Flags & RANGE_IS_VALID) ||
            !(Controller->AccessRange[Range + 1].Flags & RANGE_IS_VALID))
        {
            return ChannelDisabled;
        }
    }

    if (!Controller->ChannelEnableBits)
        return ChannelStateUnknown;

    if (Controller->Flags & CTRL_FLAG_USE_TEST_FUNCTION)
        return Controller->ChannelEnabledTest(Controller, Channel);

    EnableBits = &Controller->ChannelEnableBits[Channel];
    if ((PciRead8(Controller, EnableBits->Register) & EnableBits->Mask) == EnableBits->ValueEnabled)
        return ChannelEnabled;

    return ChannelDisabled;
}

/*
 * The registers of the bus master belong to the controller, so the channels keep them until it stops. A channel without
 * DMA has them too: some controllers raise the bus master interrupt at the end of a PIO command.
 */
static
CODE_SEG("PAGE")
BOOLEAN
PciIdeAssignBusMaster(
    _In_ PATA_CONTROLLER Controller)
{
    PCHANNEL_DATA_PATA ChanData;
    PUCHAR IoBase;
    ULONG i;

    PAGED_CODE();

    IoBase = AtaCtrlPciMapBar(Controller, PCIIDE_DMA_IO_BAR, PCIIDE_DMA_IO_RANGE_LENGTH);
    if (!IoBase)
        return FALSE;

    for (i = 0; i < Controller->MaxChannels; ++i)
    {
        ChanData = Controller->Channels[i];

        ChanData->Regs.Dma = IoBase + (SIZE_T)i * PCIIDE_DMA_SECONDARY_CHANNEL_OFFSET;
        if (Controller->AccessRange[PCIIDE_DMA_IO_BAR].Flags & RANGE_IS_MAPPED)
            ChanData->ChanInfo |= CHANNEL_FLAG_MRES_DMA;
        if (Controller->Flags & CTRL_FLAG_DMA_INTERRUPT)
            ChanData->CheckInterrupt = PciIdeCheckInterrupt;
    }

    return TRUE;
}

static
CODE_SEG("PAGE")
VOID
PciIdeReadBusMasterStatus(
    _In_ PATA_CONTROLLER Controller,
    _In_ PCHANNEL_DATA_PATA ChanData)
{
    UCHAR Status;

    PAGED_CODE();

    Status = ATA_READ(ChanData->Regs.Dma + PCIIDE_DMA_STATUS, ChanData, MRES_DMA);

    /* These bits are always 0. A bus master that is not there reads 0xFF */
    if (Status & (PCIIDE_DMA_STATUS_RESERVED1 | PCIIDE_DMA_STATUS_RESERVED2))
    {
        ChanData->TransferModeSupported &= PIO_ALL;
        return;
    }

    if (ChanData->Channel == 0 && Controller->MaxChannels > 1 && (Status & PCIIDE_DMA_STATUS_SIMPLEX))
        Controller->Flags |= CTRL_FLAG_IS_SIMPLEX;

    /* The firmware sets these bits at boot, a later start of the channel may not find them any more */
    if (Status & PCIIDE_DMA_STATUS_DRIVE0_DMA_CAPABLE)
        ChanData->ChanInfo |= CHANNEL_FLAG_DRIVE0_DMA_CAPABLE;
    if (Status & PCIIDE_DMA_STATUS_DRIVE1_DMA_CAPABLE)
        ChanData->ChanInfo |= CHANNEL_FLAG_DRIVE1_DMA_CAPABLE;
}

static
CODE_SEG("PAGE")
VOID
PciIdeStartBusMaster(
    _In_ PATA_CONTROLLER Controller)
{
    PCHANNEL_DATA_PATA ChanData;
    BOOLEAN HasBusMaster;
    ULONG i;

    PAGED_CODE();

    HasBusMaster = !!(Controller->Pci.Command & PCI_ENABLE_BUS_MASTER);
    if (Controller->Pci.BaseClass == PCI_CLASS_MASS_STORAGE_CTLR &&
        !(Controller->Pci.ProgIf & PCIIDE_PROGIF_DMA_CAPABLE))
    {
        HasBusMaster = FALSE;
    }

    if (HasBusMaster && !(Controller->Flags & CTRL_FLAG_MANUAL_RES))
        HasBusMaster = PciIdeAssignBusMaster(Controller);

    for (i = 0; i < Controller->MaxChannels; ++i)
    {
        ChanData = Controller->Channels[i];

        if (!HasBusMaster)
            ChanData->TransferModeSupported &= PIO_ALL;
        else if (ChanData->TransferModeSupported & ~PIO_ALL)
            PciIdeReadBusMasterStatus(Controller, ChanData);
    }
}

static
CODE_SEG("PAGE")
NTSTATUS
PciIdeMatchChip(
    _Inout_ PATA_CONTROLLER Controller)
{
    NTSTATUS Status;

    PAGED_CODE();

    switch (Controller->Pci.VendorID)
    {
        case PCI_VEN_ATI:
            return AtiGetControllerProperties(Controller);

        case PCI_VEN_AMD:
        case PCI_VEN_NVIDIA:
            return AmdGetControllerProperties(Controller);

        case PCI_VEN_CMD:
            Status = CmdGetControllerProperties(Controller);
            if (Status == STATUS_NO_MATCH)
                Status = Sil680GetControllerProperties(Controller);
            return Status;

        case PCI_VEN_INTEL:
            return IntelGetControllerProperties(Controller);

        case PCI_VEN_PC_TECH:
            return PcTechGetControllerProperties(Controller);

        case PCI_VEN_SERVERWORKS:
            Status = SvwPataGetControllerProperties(Controller);
            if (Status == STATUS_NO_MATCH)
                Status = SvwSataGetControllerProperties(Controller);
            return Status;

        case PCI_VEN_TOSHIBA:
            return ToshibaGetControllerProperties(Controller);

        case PCI_VEN_VIA:
            return ViaGetControllerProperties(Controller);

        default:
            return STATUS_NO_MATCH;
    }
}

/* Any other IDE controller works with the registers all of them have, and with 16-bit data transfers */
static
CODE_SEG("PAGE")
NTSTATUS
PciIdeMatchClass(
    _Inout_ PATA_CONTROLLER Controller)
{
    PCHANNEL_DATA_PATA ChanData;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();

    if (Controller->Pci.BaseClass != PCI_CLASS_MASS_STORAGE_CTLR ||
        (Controller->Pci.SubClass != PCI_SUBCLASS_MSC_IDE_CTLR &&
         Controller->Pci.SubClass != PCI_SUBCLASS_MSC_RAID_CTLR))
    {
        return STATUS_NO_MATCH;
    }

    Status = PciIdeCreateChannelData(Controller, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    for (i = 0; i < Controller->MaxChannels; ++i)
    {
        ChanData = Controller->Channels[i];
        ChanData->ChanInfo &= ~CHANNEL_FLAG_IO32;
    }

    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeGetControllerProperties(
    _Inout_ PATA_CONTROLLER Controller)
{
    const UCHAR NativeMode = PCIIDE_PROGIF_PRIMARY_CHANNEL_NATIVE_MODE | PCIIDE_PROGIF_SECONDARY_CHANNEL_NATIVE_MODE;
    NTSTATUS Status;

    PAGED_CODE();

    Controller->MaxChannels = MAX_IDE_CHANNEL;

    Status = PciIdeMatchChip(Controller);
    if (Status == STATUS_NO_MATCH)
        Status = PciIdeMatchClass(Controller);
    if (!NT_SUCCESS(Status))
        return Status;

    /* Both channels are in native mode or none: NT has no controller with one channel of each kind */
    if (Controller->Pci.BaseClass == PCI_CLASS_MASS_STORAGE_CTLR &&
        Controller->Pci.SubClass == PCI_SUBCLASS_MSC_IDE_CTLR &&
        (Controller->Pci.ProgIf & NativeMode) != NativeMode)
    {
        Controller->Flags &= ~CTRL_FLAG_NATIVE_PCI;
    }

    if ((Controller->Flags & CTRL_FLAG_NATIVE_PCI) && Controller->InterruptDesc.Type != CmResourceTypeInterrupt)
        return STATUS_INSUFFICIENT_RESOURCES;

    PciIdeStartBusMaster(Controller);

    /* The bus master of a simplex controller works for one channel at a time */
    if (Controller->Flags & CTRL_FLAG_IS_SIMPLEX)
    {
        Controller->HwSyncObject = IoCreateController(0);
        if (!Controller->HwSyncObject)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    return STATUS_SUCCESS;
}
