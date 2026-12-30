/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The interface the port driver of a channel works with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

/* The port driver has zeroed the interface: what a kind of controller does not have stays NULL */
static
CODE_SEG("PAGE")
VOID
PciIdeXSetAhciRoutines(
    _In_ PCHANNEL_DATA_COMMON ChanData,
    _Inout_ PPCIIDEX_CHANNEL_INTERFACE Interface)
{
    PAGED_CODE();

    Interface->InterruptObject = ChanData->Controller->InterruptObject;
    Interface->MaxTargetId = AtaAhciChannelGetMaximumDeviceCount(ChanData);
    Interface->AllocateSlot = AtaAhciAllocateSlot;
    Interface->ResetChannel = AtaAhciResetChannel;
    Interface->EnumerateChannel = AtaAhciEnumerateChannel;
    Interface->IdentifyDevice = AtaAhciIdentifyDevice;
    Interface->Flags |= ATA_CHANNEL_FLAG_IS_AHCI;
}

static
CODE_SEG("PAGE")
VOID
PciIdeXSetIdeRoutines(
    _In_ PCHANNEL_DATA_COMMON ChanData,
    _Inout_ PPCIIDEX_CHANNEL_INTERFACE Interface)
{
    PAGED_CODE();

    Interface->InterruptObject = ChanData->InterruptObject;
    Interface->MaxTargetId = PataChannelGetMaximumDeviceCount(ChanData);
    Interface->AllocateSlot = PataAllocateSlot;
    Interface->ResetChannel = PataResetChannel;
    Interface->EnumerateChannel = PataEnumerateChannel;
    Interface->IdentifyDevice = PataIdentifyDevice;
    Interface->DumpPrepare = PataDumpPrepare;
    Interface->DumpWrite = PataDumpWrite;
    Interface->DumpFlush = PataDumpFlush;

    /* Only a simplex controller has one */
    if (ChanData->Controller->HwSyncObject)
        Interface->HwSyncObject = ChanData->Controller->HwSyncObject;
}

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelInterface(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PCHANNEL_DATA_COMMON ChanData = PdoExt->ChanData;
    PPCIIDEX_CHANNEL_INTERFACE Interface;

    PAGED_CODE();

    if (!IsEqualGUIDAligned(IoStack->Parameters.QueryInterface.InterfaceType, &GUID_PCIIDE_INTERFACE_ROS) ||
        IoStack->Parameters.QueryInterface.Size < sizeof(*Interface) ||
        IoStack->Parameters.QueryInterface.Version != PCIIDEX_INTERFACE_VERSION ||
        !ChanData)
    {
        return Irp->IoStatus.Status;
    }

    Interface = (PPCIIDEX_CHANNEL_INTERFACE)IoStack->Parameters.QueryInterface.Interface;

    Interface->ChannelObject = PdoExt->Common.Self;
    Interface->ChannelContext = ChanData;
    Interface->Channel = ChanData->Channel;
    Interface->DmaAdapter = ChanData->DmaAdapter;
    Interface->QueueDepth = ChanData->Controller->QueueDepth;
    Interface->MaximumTransferLength = ChanData->Current.MaximumTransferLength;
    Interface->MaximumPhysicalPages = ChanData->MaximumPhysicalPages;
    Interface->TransferModeSupported = ChanData->Current.TransferModeSupported;

    Interface->AttachChannel = AtaCtrlAttachChannel;
    Interface->AbortChannel = AtaCtrlAbortChannel;
    Interface->SetTransferMode = AtaCtrlSetTransferMode;
    Interface->SetDeviceData = AtaCtrlSetDeviceData;
    Interface->GetInitTaskFile = AtaCtrlGetInitTaskFile;
    Interface->DowngradeInterfaceSpeed = AtaCtrlDowngradeInterfaceSpeed;
    Interface->PreparePrdTable = ChanData->PreparePrdTable;
    Interface->PrepareIo = ChanData->PrepareIo;
    Interface->StartIo = ChanData->StartIo;

    /* The port driver fills these in the channel itself */
    Interface->PortContext = &ChanData->PortContext;
    Interface->PortNotification = &ChanData->PortNotification;
    Interface->Slots = &ChanData->Slots;

    if (ChanData->ChanInfo & CHANNEL_FLAG_PIO_VIA_DMA)
        Interface->Flags |= ATA_CHANNEL_FLAG_PIO_VIA_DMA;
    if (ChanData->ChanInfo & CHANNEL_FLAG_IS_EXTERNAL)
        Interface->Flags |= ATA_CHANNEL_FLAG_IS_EXTERNAL;
    if (ChanData->ChanInfo & CHANNEL_FLAG_HAS_NCQ)
        Interface->Flags |= ATA_CHANNEL_FLAG_NCQ;
    if (ChanData->ChanInfo & CHANNEL_FLAG_PIO_FOR_LBA48_XFER)
        Interface->Flags |= ATA_CHANNEL_FLAG_PIO_FOR_LBA48_XFER;

    if (ChanData->Controller->Flags & CTRL_FLAG_IS_AHCI)
        PciIdeXSetAhciRoutines(ChanData, Interface);
    else
        PciIdeXSetIdeRoutines(ChanData, Interface);

    return STATUS_SUCCESS;
}
