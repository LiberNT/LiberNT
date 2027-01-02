/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls of the port driver into its channel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

#define SAFE_BOOT_MINIMAL   1

/* INTERRUPTS *****************************************************************/

/* An AHCI controller has one interrupt for all its ports, an IDE channel one of its own */
DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaChanEnableInterruptsSync(
    _In_ PVOID Context,
    _In_ BOOLEAN On)
{
    PCHANNEL_DATA_COMMON ChanData = Context;
    PKINTERRUPT Interrupt = ChanData->InterruptObject;
    KIRQL OldIrql;

    if (ChanData->Controller->Flags & CTRL_FLAG_IS_AHCI)
        Interrupt = ChanData->Controller->InterruptObject;
    ASSERT(Interrupt != NULL);

    OldIrql = KeAcquireInterruptSpinLock(Interrupt);
    ChanData->EnableInterrupts(ChanData, On);
    KeReleaseInterruptSpinLock(Interrupt, OldIrql);
}

/* The port driver gives up all commands of the channel. It holds the interrupt lock, so none of them completes now */
VOID
AtaChannelAbort(
    _In_ PVOID Context,
    _In_ BOOLEAN TurnInterruptsOff)
{
    PCHANNEL_DATA_COMMON ChanData = Context;

    ASSERT(KeGetCurrentIrql() > DISPATCH_LEVEL);

    if (TurnInterruptsOff)
        ChanData->EnableInterrupts(ChanData, FALSE);

    ChanData->ActiveSlotsBitmap = ChanData->ActiveQueuedSlotsBitmap = 0;
}

/* MODES **********************************************************************/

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

    Device->SupportedModes &= ChanData->StartedModes;
    if (!IsDmaAllowed)
        Device->SupportedModes &= PIO_ALL;

    if (!_BitScanReverse(&Device->PioMode, Device->SupportedModes & PIO_ALL))
        Device->PioMode = PIO_MODE(0);
    if (!_BitScanReverse(&Device->DmaMode, Device->SupportedModes & ~PIO_ALL))
        Device->DmaMode = PIO_MODE(0);
}

/*
 * The firmware needs the identify data of a new drive for the commands that _GTF returns, and gets them with _STM.
 * So _STM is evaluated for a new drive even where the driver sets the timings itself.
 */
static
VOID
AtaIntroduceDrives(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_reads_(MAX_IDE_DEVICE) PCHANNEL_DEVICE_CONFIG *Drives)
{
    PIDENTIFY_DEVICE_DATA IdentifyData[MAX_IDE_DEVICE] = { NULL };
    ULONG i;

    for (i = 0; i < MAX_IDE_DEVICE; ++i)
    {
        if (Drives[i])
            IdentifyData[i] = Drives[i]->IdentifyDeviceData;
    }

    AtaAcpiSetTimingMode(ChanData->DeviceObject, &ChanData->FirmwareTimings, IdentifyData[0], IdentifyData[1]);
}

VOID
AtaChannelSetModes(
    _In_ PVOID Context,
    _In_reads_(ATA_MAX_DEVICE) PCHANNEL_DEVICE_CONFIG *Drives)
{
    PCHANNEL_DATA_COMMON ChanData = Context;
    const BOOLEAN NeedsLock = ChanData->SetTransferMode != PciIdeSetFirmwareMode;
    BOOLEAN HasNewDrive = FALSE;
    KIRQL OldIrql = PASSIVE_LEVEL;
    ULONG i;

    for (i = 0; i < ATA_MAX_DEVICE; ++i)
    {
        if (!Drives[i])
            continue;

        AtaLimitModes(ChanData, Drives[i]);
        if (Drives[i]->IsNewDevice)
            HasNewDrive = TRUE;
    }

    if (HasNewDrive && (ChanData->ChanInfo & CHANNEL_FLAG_HAS_ACPI_GTM))
        AtaIntroduceDrives(Context, Drives);

    /* ACPI methods need PASSIVE_LEVEL. The lock is for the timing registers, which both channels share */
    if (NeedsLock)
        KeAcquireSpinLock(&ChanData->Controller->Lock, &OldIrql);

    ChanData->SetTransferMode(ChanData->Controller, ChanData->Channel, Drives);

    if (NeedsLock)
        KeReleaseSpinLock(&ChanData->Controller->Lock, OldIrql);
}

BOOLEAN
AtaChannelReduceSpeed(
    _In_ PVOID Context)
{
    const CHANNEL_DATA_COMMON *ChanData = Context;

    /* TODO: SATA ports behind an IDE interface keep their speed */
    return (ChanData->Controller->Flags & CTRL_FLAG_IS_AHCI) && AtaAhciDowngradeInterfaceSpeed(Context);
}

/* FIRMWARE *******************************************************************/

/* An IDE drive is known to the firmware since _STM, a SATA drive has a method of its own */
CODE_SEG("PAGE")
VOID
AtaChannelSetDriveData(
    _In_ PVOID Context,
    _In_ PDEVICE_OBJECT Drive,
    _In_ PIDENTIFY_DEVICE_DATA IdentifyData)
{
    const CHANNEL_DATA_COMMON *ChanData = Context;

    PAGED_CODE();

    if (ChanData->Controller->Flags & CTRL_FLAG_IS_AHCI)
        AtaAcpiSetDeviceData(Drive, IdentifyData);
}

/* The commands of _GTF. For an IDE drive they depend on the timings, so there are none without _GTM */
CODE_SEG("PAGE")
PVOID
AtaChannelGetDriveCommands(
    _In_ PVOID Context,
    _In_ PDEVICE_OBJECT Drive)
{
    const CHANNEL_DATA_COMMON *ChanData = Context;
    BOOLEAN HasMethod;

    PAGED_CODE();

    HasMethod = (ChanData->Controller->Flags & CTRL_FLAG_IS_AHCI) || (ChanData->ChanInfo & CHANNEL_FLAG_HAS_ACPI_GTM);
    return HasMethod ? AtaAcpiGetTaskFile(Drive) : NULL;
}
