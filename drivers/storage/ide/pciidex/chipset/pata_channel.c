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
    _In_ ULONG_PTR TaskFile,
    _In_ ULONG_PTR Control,
    _In_ ULONG Stride)
{
    PUCHAR Register = (PUCHAR)TaskFile;

    PAGED_CODE();

    /* The order of the ATA task file */
    ChanData->Regs.Data = Register;
    ChanData->Regs.Error = Register += Stride;
    ChanData->Regs.SectorCount = Register += Stride;
    ChanData->Regs.LbaLow = Register += Stride;
    ChanData->Regs.LbaMid = Register += Stride;
    ChanData->Regs.LbaHigh = Register += Stride;
    ChanData->Regs.Device = Register += Stride;
    ChanData->Regs.Status = Register + Stride;

    ChanData->Regs.Control = (PUCHAR)Control;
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
    _In_opt_ PCM_RESOURCE_LIST Resources)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor, Command = NULL, Control = NULL, Interrupt = NULL;
    PCM_PARTIAL_RESOURCE_LIST List;

    PAGED_CODE();

    if (!Resources)
        return STATUS_INSUFFICIENT_RESOURCES;

    List = &Resources->List[0].PartialResourceList;
    for (Descriptor = List->PartialDescriptors; Descriptor < &List->PartialDescriptors[List->Count]; ++Descriptor)
    {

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

    ChanData->Interrupt = *Interrupt;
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
    _In_opt_ PCM_RESOURCE_LIST Resources)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (ChanData->Controller->Flags & CTRL_FLAG_NATIVE_PCI)
        Status = PataAssignNativeRegisters(ChanData);
    else
        Status = PataAssignLegacyRegisters(ChanData, Resources);

    if (NT_SUCCESS(Status))
        PataClaimAddresses(ChanData);

    return Status;
}

/* INTERRUPT ******************************************************************/

/* An interrupt from before does not count: the chip, the drive and the bus master forget it */
static
VOID
PataDropInterrupt(
    _In_ PCHANNEL_DATA_PATA ChanData)
{
    PUCHAR BusMasterStatus;

    if (ChanData->CheckInterrupt != NULL)
        (VOID)ChanData->CheckInterrupt(ChanData);
    (VOID)ChanData->ReadStatus(ChanData);

    /* A bit that is set is cleared by writing it back */
    if (ChanData->Regs.Dma != NULL)
    {
        BusMasterStatus = ChanData->Regs.Dma + PCIIDE_DMA_STATUS;
        ATA_WRITE(BusMasterStatus, ATA_READ(BusMasterStatus, ChanData, MRES_DMA), ChanData, MRES_DMA);
    }
}

VOID
PataSwitchInterrupts(
    _In_ PVOID Context,
    _In_ BOOLEAN On)
{
    PCHANNEL_DATA_PATA ChanData = Context;

    if (On)
    {
        /* Interrupts are on again, so the next polled command has to turn them off */
        ChanData->IsPollingActive = FALSE;
        ATA_WRITE(ChanData->Regs.Control, IDE_DC_ALWAYS | IDE_DC_REENABLE_CONTROLLER, ChanData, MRES_CTRL);
    }
    else
    {
        ATA_WRITE(ChanData->Regs.Control, IDE_DC_ALWAYS | IDE_DC_DISABLE_INTERRUPTS, ChanData, MRES_CTRL);
    }

    PataDropInterrupt(ChanData);
}

CODE_SEG("PAGE")
NTSTATUS
PataConnectInterrupt(
    _In_ PCHANNEL_DATA_PATA ChanData)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt = &ChanData->Interrupt;
    PKINTERRUPT InterruptObject;
    NTSTATUS Status;

    PAGED_CODE();

    if (ChanData->Controller->Flags & CTRL_FLAG_NATIVE_PCI)
        Interrupt = &ChanData->Controller->InterruptDesc;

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
PataReleaseChannel(
    _In_ PCHANNEL_DATA_PATA ChanData)
{
    PKINTERRUPT Interrupt = ChanData->InterruptObject;

    PAGED_CODE();

    if (Interrupt)
    {
        AtaChanEnableInterruptsSync(ChanData, FALSE);
        ChanData->InterruptObject = NULL;
        IoDisconnectInterrupt(Interrupt);
    }

    PataReleaseAddresses(ChanData);
}

CODE_SEG("PAGE")
NTSTATUS
PataAttachChannel(
    _In_ PVOID Context,
    _In_ BOOLEAN IsAttached)
{
    PAGED_CODE();

    /* Without a port driver nobody handles an interrupt */
    AtaChanEnableInterruptsSync(Context, IsAttached);

    return STATUS_SUCCESS;
}

/* DESCRIPTOR TABLE ***********************************************************/

CODE_SEG("PAGE")
NTSTATUS
PataAllocateTable(
    _In_ PVOID Context)
{
    PCHANNEL_DATA_PATA ChanData = Context;
    ULONG Length = ChanData->MaximumPhysicalPages * sizeof(*ChanData->PrdTable);
    PHYSICAL_ADDRESS LogicalAddress;

    PAGED_CODE();

    ChanData->PrdTable = ChanData->DmaAdapter->DmaOperations->AllocateCommonBuffer(ChanData->DmaAdapter,
                                                                                   Length,
                                                                                   &LogicalAddress,
                                                                                   TRUE);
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
PataFreeTable(
    _In_ PVOID Context)
{
    PCHANNEL_DATA_PATA ChanData = Context;
    PHYSICAL_ADDRESS LogicalAddress;

    PAGED_CODE();

    if (!ChanData->PrdTable)
        return;

    LogicalAddress.QuadPart = ChanData->PrdTablePhysicalAddress;
    ChanData->DmaAdapter->DmaOperations->FreeCommonBuffer(ChanData->DmaAdapter,
                                                          ChanData->MaximumPhysicalPages * sizeof(*ChanData->PrdTable),
                                                          LogicalAddress,
                                                          ChanData->PrdTable,
                                                          TRUE);
    ChanData->PrdTable = NULL;
}
