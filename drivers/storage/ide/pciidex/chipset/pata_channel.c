/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and stop of an IDE channel: registers, interrupt and descriptor table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

/* REGISTERS ******************************************************************/

CODE_SEG("PAGE")
VOID
PciIdeInitTaskFileIoResources(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_ ULONG_PTR CommandPortBase,
    _In_ ULONG_PTR ControlPortBase,
    _In_ ULONG CommandBlockSpare)
{
    const ULONG_PTR Spare = CommandBlockSpare;
    PIDE_REGISTERS Registers = &ChanData->Regs;

    PAGED_CODE();

    Registers->Data = (PVOID)CommandPortBase;
    Registers->Error = (PVOID)(CommandPortBase + Spare);
    Registers->SectorCount = (PVOID)(CommandPortBase + 2 * Spare);
    Registers->LbaLow = (PVOID)(CommandPortBase + 3 * Spare);
    Registers->LbaMid = (PVOID)(CommandPortBase + 4 * Spare);
    Registers->LbaHigh = (PVOID)(CommandPortBase + 5 * Spare);
    Registers->Device = (PVOID)(CommandPortBase + 6 * Spare);
    Registers->Status = (PVOID)(CommandPortBase + 7 * Spare);
    Registers->Control = (PVOID)ControlPortBase;
}

static
CODE_SEG("PAGE")
VOID
PataSetRegisters(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_ PVOID CommandBase,
    _In_ BOOLEAN CommandInMemory,
    _In_ PVOID ControlBase,
    _In_ BOOLEAN ControlInMemory)
{
    PAGED_CODE();

    ChanData->ChanInfo &= ~(CHANNEL_FLAG_MRES_TF | CHANNEL_FLAG_MRES_CTRL);
    if (CommandInMemory)
        ChanData->ChanInfo |= CHANNEL_FLAG_MRES_TF;
    if (ControlInMemory)
        ChanData->ChanInfo |= CHANNEL_FLAG_MRES_CTRL;

    PciIdeInitTaskFileIoResources(ChanData, (ULONG_PTR)CommandBase, (ULONG_PTR)ControlBase, 1);
}

/* In native mode the registers are in the address ranges of the controller, two for each channel */
static
CODE_SEG("PAGE")
NTSTATUS
PataAssignNativeRegisters(
    _In_ PCHANNEL_DATA_PATA ChanData)
{
    PATA_CONTROLLER Controller = ChanData->Controller;
    const ULONG Command = ChanData->Channel * 2, Control = Command + 1;
    PUCHAR CommandBase, ControlBase;

    PAGED_CODE();

    CommandBase = AtaCtrlPciMapBar(Controller, Command, PCIIDE_COMMAND_IO_RANGE_LENGTH);
    if (!CommandBase)
        return STATUS_INSUFFICIENT_RESOURCES;

    ControlBase = AtaCtrlPciMapBar(Controller, Control, PCIIDE_CONTROL_IO_RANGE_LENGTH);
    if (!ControlBase)
        return STATUS_INSUFFICIENT_RESOURCES;

    PataSetRegisters(ChanData,
                     CommandBase,
                     !!(Controller->AccessRange[Command].Flags & RANGE_IS_MAPPED),
                     ControlBase + PCIIDE_CONTROL_IO_BAR_OFFSET,
                     !!(Controller->AccessRange[Control].Flags & RANGE_IS_MAPPED));

    return STATUS_SUCCESS;
}

/* In compatibility mode the channel device has resources of its own, the ones of an ISA disk controller */
static
CODE_SEG("PAGE")
NTSTATUS
PataAssignLegacyRegisters(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_opt_ PCM_RESOURCE_LIST ResourcesTranslated)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor, Command = NULL, Control = NULL, Interrupt = NULL;
    ULONG i;

    PAGED_CODE();

    if (!ResourcesTranslated)
        return STATUS_INSUFFICIENT_RESOURCES;

    for (i = 0; i < ResourcesTranslated->List[0].PartialResourceList.Count; ++i)
    {
        Descriptor = &ResourcesTranslated->List[0].PartialResourceList.PartialDescriptors[i];

        if (Descriptor->Type == CmResourceTypeInterrupt)
        {
            if (!Interrupt)
                Interrupt = Descriptor;
        }
        else if (Descriptor->Type == CmResourceTypePort || Descriptor->Type == CmResourceTypeMemory)
        {
            if (Descriptor->u.Port.Length == PCIIDE_LEGACY_COMMAND_IO_RANGE_LENGTH && !Command)
                Command = Descriptor;
            else if (Descriptor->u.Port.Length == PCIIDE_LEGACY_CONTROL_IO_RANGE_LENGTH && !Control)
                Control = Descriptor;
        }
    }

    if (!Command || !Control || !Interrupt)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    ChanData->InterruptDesc = *Interrupt;
    PataSetRegisters(ChanData,
                     (PVOID)(ULONG_PTR)Command->u.Port.Start.QuadPart,
                     Command->Type == CmResourceTypeMemory,
                     (PVOID)(ULONG_PTR)Control->u.Port.Start.QuadPart,
                     Control->Type == CmResourceTypeMemory);

    return STATUS_SUCCESS;
}

/* Other drivers look at the claims before they touch the addresses of an ISA disk controller */
static
CODE_SEG("PAGE")
VOID
PataClaimAddresses(
    _In_ PCHANNEL_DATA_PATA ChanData)
{
    PCONFIGURATION_INFORMATION Configuration = IoGetConfigurationInformation();

    PAGED_CODE();

    if (ChanData->Regs.Data == UlongToPtr(PCIIDE_LEGACY_PRIMARY_COMMAND_BASE))
    {
        Configuration->AtDiskPrimaryAddressClaimed = TRUE;
        ChanData->ChanInfo |= CHANNEL_FLAG_PRIMARY_ADDRESS_CLAIMED;
    }
    else if (ChanData->Regs.Data == UlongToPtr(PCIIDE_LEGACY_SECONDARY_COMMAND_BASE))
    {
        Configuration->AtDiskSecondaryAddressClaimed = TRUE;
        ChanData->ChanInfo |= CHANNEL_FLAG_SECONDARY_ADDRESS_CLAIMED;
    }
}

static
CODE_SEG("PAGE")
VOID
PataReleaseAddresses(
    _In_ PCHANNEL_DATA_PATA ChanData)
{
    PCONFIGURATION_INFORMATION Configuration = IoGetConfigurationInformation();

    PAGED_CODE();

    if (ChanData->ChanInfo & CHANNEL_FLAG_PRIMARY_ADDRESS_CLAIMED)
        Configuration->AtDiskPrimaryAddressClaimed = FALSE;
    if (ChanData->ChanInfo & CHANNEL_FLAG_SECONDARY_ADDRESS_CLAIMED)
        Configuration->AtDiskSecondaryAddressClaimed = FALSE;

    ChanData->ChanInfo &= ~(CHANNEL_FLAG_PRIMARY_ADDRESS_CLAIMED | CHANNEL_FLAG_SECONDARY_ADDRESS_CLAIMED);
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeParseResources(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_ PCM_RESOURCE_LIST ResourcesTranslated)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (ChanData->Controller->Flags & CTRL_FLAG_NATIVE_PCI)
        Status = PataAssignNativeRegisters(ChanData);
    else
        Status = PataAssignLegacyRegisters(ChanData, ResourcesTranslated);

    if (NT_SUCCESS(Status))
        PataClaimAddresses(ChanData);

    return Status;
}

/* INTERRUPT ******************************************************************/

/* Called with the interrupt lock held */
VOID
PataEnableInterrupts(
    _In_ PVOID ChannelContext,
    _In_ BOOLEAN Enable)
{
    PCHANNEL_DATA_PATA ChanData = ChannelContext;
    UCHAR Status;

    if (Enable)
    {
        /* Interrupts are on again, so the next polled command has to turn them off */
        ChanData->IsPollingActive = FALSE;
        ATA_WRITE(ChanData->Regs.Control, IDE_DC_ALWAYS | IDE_DC_REENABLE_CONTROLLER, ChanData, MRES_CTRL);
    }
    else
    {
        ATA_WRITE(ChanData->Regs.Control, IDE_DC_ALWAYS | IDE_DC_DISABLE_INTERRUPTS, ChanData, MRES_CTRL);
    }

    /* An interrupt from before does not count: the chip, the drive and the bus master forget it */
    if (ChanData->CheckInterrupt)
        ChanData->CheckInterrupt(ChanData);
    ChanData->ReadStatus(ChanData);

    if (ChanData->Regs.Dma)
    {
        Status = ATA_READ(ChanData->Regs.Dma + PCIIDE_DMA_STATUS, ChanData, MRES_DMA);
        ATA_WRITE(ChanData->Regs.Dma + PCIIDE_DMA_STATUS, Status, ChanData, MRES_DMA);
    }
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeConnectInterrupt(
    _In_ PVOID ChannelContext)
{
    PCHANNEL_DATA_PATA ChanData = ChannelContext;
    PATA_CONTROLLER Controller = ChanData->Controller;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt;
    PKINTERRUPT InterruptObject;
    NTSTATUS Status;

    PAGED_CODE();

    Interrupt = (Controller->Flags & CTRL_FLAG_NATIVE_PCI) ? &Controller->InterruptDesc : &ChanData->InterruptDesc;

    Status = IoConnectInterrupt(&InterruptObject,
                                ChanData->Regs.Dma ? PciIdeChannelIsr : PataChannelIsr,
                                ChanData,
                                NULL,
                                Interrupt->u.Interrupt.Vector,
                                (KIRQL)Interrupt->u.Interrupt.Level,
                                (KIRQL)Interrupt->u.Interrupt.Level,
                                (Interrupt->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive,
                                Interrupt->ShareDisposition == CmResourceShareShared,
                                Interrupt->u.Interrupt.Affinity,
                                FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    ChanData->InterruptObject = InterruptObject;

    /* A channel that has its registers from the start of the controller has not claimed them since its last stop */
    PataClaimAddresses(ChanData);

    return STATUS_SUCCESS;
}

/* The next start needs what only the start of the controller sets: the bus master and the DMA capable drives */
CODE_SEG("PAGE")
VOID
PciIdeFreeResources(
    _In_ PVOID ChannelContext)
{
    PCHANNEL_DATA_PATA ChanData = ChannelContext;

    PAGED_CODE();

    if (ChanData->InterruptObject)
    {
        AtaChanEnableInterruptsSync(ChanData, FALSE);

        IoDisconnectInterrupt(ChanData->InterruptObject);
        ChanData->InterruptObject = NULL;
    }

    PataReleaseAddresses(ChanData);
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeAttachChannel(
    _In_ PVOID ChannelContext,
    _In_ BOOLEAN Attach)
{
    PAGED_CODE();

    AtaChanEnableInterruptsSync(ChannelContext, Attach);

    return STATUS_SUCCESS;
}

/* DESCRIPTOR TABLE ***********************************************************/

CODE_SEG("PAGE")
NTSTATUS
PciIdeAllocateMemory(
    _In_ PVOID ChannelContext)
{
    PCHANNEL_DATA_PATA ChanData = ChannelContext;
    PDMA_ADAPTER DmaAdapter = ChanData->DmaAdapter;
    ULONG Length = ChanData->MaximumPhysicalPages * sizeof(*ChanData->PrdTable);
    PHYSICAL_ADDRESS LogicalAddress;

    PAGED_CODE();

    ChanData->PrdTable = DmaAdapter->DmaOperations->AllocateCommonBuffer(DmaAdapter, Length, &LogicalAddress, TRUE);
    if (!ChanData->PrdTable)
        return STATUS_INSUFFICIENT_RESOURCES;

    /* The bus master takes a 32-bit address that is aligned to 4 bytes */
    ASSERT(LogicalAddress.HighPart == 0 && LogicalAddress.LowPart % sizeof(ULONG) == 0);

    RtlZeroMemory(ChanData->PrdTable, Length);
    ChanData->PrdTablePhysicalAddress = LogicalAddress.LowPart;

    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
VOID
PciIdeFreeMemory(
    _In_ PVOID ChannelContext)
{
    PCHANNEL_DATA_PATA ChanData = ChannelContext;
    PDMA_ADAPTER DmaAdapter = ChanData->DmaAdapter;
    PHYSICAL_ADDRESS LogicalAddress;

    PAGED_CODE();

    if (!ChanData->PrdTable)
        return;

    LogicalAddress.QuadPart = ChanData->PrdTablePhysicalAddress;
    DmaAdapter->DmaOperations->FreeCommonBuffer(DmaAdapter,
                                                ChanData->MaximumPhysicalPages * sizeof(*ChanData->PrdTable),
                                                LogicalAddress,
                                                ChanData->PrdTable,
                                                TRUE);
    ChanData->PrdTable = NULL;
}
