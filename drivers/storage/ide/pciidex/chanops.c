/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls of the port driver into its channel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

#define SAFE_BOOT_MINIMAL   1

CODE_SEG("PAGE")
NTSTATUS
AtaCtrlAttachChannel(
    _In_ PVOID ChannelContext,
    _In_ BOOLEAN Attach)
{
    PCHANNEL_DATA_COMMON ChanData = ChannelContext;

    PAGED_CODE();

    return ChanData->Controller->AttachChannel(ChanData, Attach);
}

/* An AHCI controller has one interrupt for all its ports, an IDE channel one of its own */
DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaChanEnableInterruptsSync(
    _In_ PVOID ChannelContext,
    _In_ BOOLEAN Enable)
{
    PCHANNEL_DATA_COMMON ChanData = ChannelContext;
    PATA_CONTROLLER Controller = ChanData->Controller;
    PKINTERRUPT Interrupt;
    KIRQL OldIrql;

    Interrupt = (Controller->Flags & CTRL_FLAG_IS_AHCI) ? Controller->InterruptObject : ChanData->InterruptObject;
    ASSERT(Interrupt != NULL);

    OldIrql = KeAcquireInterruptSpinLock(Interrupt);
    ChanData->EnableInterrupts(ChanData, Enable);
    KeReleaseInterruptSpinLock(Interrupt, OldIrql);
}

/* Narrows the modes of a drive to the ones of its channel, and starts with the fastest of them */
static
VOID
AtaLimitModes(
    _In_ PCHANNEL_DATA_COMMON ChanData,
    _Inout_ PCHANNEL_DEVICE_CONFIG Device)
{
    BOOLEAN IsDmaAllowed = TRUE;

    if (!Device->IsFixedDisk)
    {
        if (ChanData->ChanInfo & CHANNEL_FLAG_NO_ATAPI_DMA)
            IsDmaAllowed = FALSE;

        /* The minimal safe mode does without the DMA of optical drives, where the controller has another way */
        if (InitSafeBootMode == SAFE_BOOT_MINIMAL && !(ChanData->ChanInfo & CHANNEL_FLAG_PIO_VIA_DMA))
            IsDmaAllowed = FALSE;
    }

    Device->SupportedModes &= ChanData->Current.TransferModeSupported;
    if (!IsDmaAllowed)
        Device->SupportedModes &= PIO_ALL;

    if (!_BitScanReverse(&Device->PioMode, Device->SupportedModes & PIO_ALL))
        Device->PioMode = PIO_MODE(0);
    if (!_BitScanReverse(&Device->DmaMode, Device->SupportedModes & ~PIO_ALL))
        Device->DmaMode = PIO_MODE(0);
}

VOID
AtaCtrlSetTransferMode(
    _In_ PVOID ChannelContext,
    _In_reads_(ATA_MAX_DEVICE) PCHANNEL_DEVICE_CONFIG* DeviceList)
{
    PCHANNEL_DATA_COMMON ChanData = ChannelContext;
    PCHANNEL_DATA_PATA PataData = ChannelContext;
    PATA_CONTROLLER Controller = ChanData->Controller;
    BOOLEAN HasNewDevice = FALSE;
    KIRQL OldIrql;
    ULONG i;

    for (i = 0; i < ATA_MAX_DEVICE; ++i)
    {
        if (!DeviceList[i])
            continue;

        AtaLimitModes(ChanData, DeviceList[i]);
        if (DeviceList[i]->IsNewDevice)
            HasNewDevice = TRUE;
    }

    /*
     * The firmware needs the identify data of a new drive for the commands that _GTF returns, and gets them with _STM.
     * So _STM is evaluated for a new drive even where the driver sets the timings itself.
     */
    if (HasNewDevice && (ChanData->ChanInfo & CHANNEL_FLAG_HAS_ACPI_GTM))
    {
        AtaAcpiSetTimingMode(ChanData->PdoExt->Common.Self,
                             &PataData->CurrentTimingMode,
                             DeviceList[0] ? DeviceList[0]->IdentifyDeviceData : NULL,
                             DeviceList[1] ? DeviceList[1]->IdentifyDeviceData : NULL);
    }

    /* ACPI methods need PASSIVE_LEVEL. The lock is for the timing registers, which both channels share */
    if (ChanData->SetTransferMode == PciIdeSetFirmwareMode)
    {
        ChanData->SetTransferMode(Controller, ChanData->Channel, DeviceList);
        return;
    }

    KeAcquireSpinLock(&Controller->Lock, &OldIrql);
    ChanData->SetTransferMode(Controller, ChanData->Channel, DeviceList);
    KeReleaseSpinLock(&Controller->Lock, OldIrql);
}

/* The ACPI methods of a SATA drive are below the controller, the ones of an IDE drive below its channel */
CODE_SEG("PAGE")
VOID
AtaCtrlSetDeviceData(
    _In_ PVOID ChannelContext,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIDENTIFY_DEVICE_DATA IdentifyDeviceData)
{
    PCHANNEL_DATA_COMMON ChanData = ChannelContext;

    PAGED_CODE();

    if (ChanData->Controller->Flags & CTRL_FLAG_IS_AHCI)
        AtaAcpiSetDeviceData(DeviceObject, IdentifyDeviceData);
}

CODE_SEG("PAGE")
PVOID
AtaCtrlGetInitTaskFile(
    _In_ PVOID ChannelContext,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PCHANNEL_DATA_COMMON ChanData = ChannelContext;

    PAGED_CODE();

    if ((ChanData->Controller->Flags & CTRL_FLAG_IS_AHCI) || (ChanData->ChanInfo & CHANNEL_FLAG_HAS_ACPI_GTM))
        return AtaAcpiGetTaskFile(DeviceObject);

    return NULL;
}

BOOLEAN
AtaCtrlDowngradeInterfaceSpeed(
    _In_ PVOID ChannelContext)
{
    PCHANNEL_DATA_COMMON ChanData = ChannelContext;

    /* TODO: SATA ports behind an IDE interface keep their speed */
    if (!(ChanData->Controller->Flags & CTRL_FLAG_IS_AHCI))
        return FALSE;

    return AtaAhciDowngradeInterfaceSpeed(ChannelContext);
}

/* Called with the interrupt lock held */
VOID
AtaCtrlAbortChannel(
    _In_ PVOID ChannelContext,
    _In_ BOOLEAN DisableInterrupts)
{
    PCHANNEL_DATA_COMMON ChanData = ChannelContext;

    ASSERT(KeGetCurrentIrql() > DISPATCH_LEVEL);

    ChanData->ActiveSlotsBitmap = 0;
    ChanData->ActiveQueuedSlotsBitmap = 0;

    if (DisableInterrupts)
        ChanData->EnableInterrupts(ChanData, FALSE);
}
