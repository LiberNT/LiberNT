/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transfer modes of controllers that only their firmware can set up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

static
ULONG
AtaGetFastestMode(
    _In_ ULONG Modes)
{
    ULONG Mode;

    return _BitScanReverse(&Mode, Modes) ? Mode : PIO_MODE(0);
}

/*
 * Finds the fastest mode of the range that is no faster than the cycle time of the firmware. Some firmware reports a
 * cycle time that no mode has, 900 ns for example: the mode the drive is set to counts then.
 */
static
VOID
PciIdeFindAcpiMode(
    _In_ ULONG CycleTime,
    _In_ ULONG Modes,
    _In_ ULONG CurrentModes,
    _Out_ PULONG BestCycleTime,
    _Out_ PULONG BestMode)
{
    *BestCycleTime = IDE_ACPI_TIMING_MODE_NOT_SUPPORTED;
    *BestMode = PIO_MODE(0);

    if (CycleTime == IDE_ACPI_TIMING_MODE_NOT_SUPPORTED)
        return;

    while (Modes)
    {
        *BestMode = AtaGetFastestMode(Modes);
        *BestCycleTime = AtaGetModeCycleTime(*BestMode);
        if (*BestCycleTime >= CycleTime)
            return;

        Modes &= ~(1UL << *BestMode);
    }

    *BestMode = AtaGetFastestMode(CurrentModes);
    *BestCycleTime = CurrentModes ? AtaGetModeCycleTime(*BestMode) : IDE_ACPI_TIMING_MODE_NOT_SUPPORTED;
}

/* A controller with one timing for both drives runs them at the pace of the slower one */
static
VOID
PciIdeShareAcpiMode(
    _Inout_ PIDE_ACPI_TIMING_MODE_BLOCK Block,
    _Inout_ PCHANNEL_DEVICE_CONFIG First,
    _Inout_ PCHANNEL_DEVICE_CONFIG Second)
{
    if (Block->Drive[0].DmaSpeed != IDE_ACPI_TIMING_MODE_NOT_SUPPORTED &&
        Block->Drive[1].DmaSpeed != IDE_ACPI_TIMING_MODE_NOT_SUPPORTED)
    {
        Block->Drive[0].DmaSpeed = max(Block->Drive[0].DmaSpeed, Block->Drive[1].DmaSpeed);
        Block->Drive[1].DmaSpeed = Block->Drive[0].DmaSpeed;
        First->DmaMode = min(First->DmaMode, Second->DmaMode);
        Second->DmaMode = First->DmaMode;
    }

    Block->Drive[0].PioSpeed = max(Block->Drive[0].PioSpeed, Block->Drive[1].PioSpeed);
    Block->Drive[1].PioSpeed = Block->Drive[0].PioSpeed;
    First->PioMode = min(First->PioMode, Second->PioMode);
    Second->PioMode = First->PioMode;
}

/* _STM takes the modes chosen from the answer of _GTM, and the next _GTM tells what the firmware made of them */
static
VOID
PciIdeSetAcpiMode(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_reads_(MAX_IDE_DEVICE) PCHANNEL_DEVICE_CONFIG* DeviceList)
{
    PDEVICE_OBJECT DeviceObject = ChanData->PdoExt->Common.Self;
    const IDE_ACPI_TIMING_MODE_BLOCK *Current = &ChanData->CurrentTimingMode;
    IDE_ACPI_TIMING_MODE_BLOCK New;
    PCHANNEL_DEVICE_CONFIG Device;
    ULONG i, DmaModes;
    NTSTATUS Status;

    New.ModeFlags = Current->ModeFlags;

    for (i = 0; i < MAX_IDE_DEVICE; ++i)
    {
        New.Drive[i].PioSpeed = IDE_ACPI_TIMING_MODE_NOT_SUPPORTED;
        New.Drive[i].DmaSpeed = IDE_ACPI_TIMING_MODE_NOT_SUPPORTED;

        Device = DeviceList[i];
        if (!Device)
            continue;

        PciIdeFindAcpiMode(Current->Drive[i].PioSpeed,
                           Device->SupportedModes & PIO_ALL,
                           Device->CurrentModes & PIO_ALL,
                           &New.Drive[i].PioSpeed,
                           &Device->PioMode);

        DmaModes = MWDMA_ALL;
        if (Current->ModeFlags & IDE_ACPI_TIMING_MODE_FLAG_UDMA(i))
            DmaModes |= UDMA_ALL;

        PciIdeFindAcpiMode(Current->Drive[i].DmaSpeed,
                           Device->SupportedModes & DmaModes,
                           Device->CurrentModes & (MWDMA_ALL | UDMA_ALL),
                           &New.Drive[i].DmaSpeed,
                           &Device->DmaMode);
    }

    if (DeviceList[0] && DeviceList[1] && !(Current->ModeFlags & IDE_ACPI_TIMING_MODE_FLAG_INDEPENDENT_TIMINGS))
        PciIdeShareAcpiMode(&New, DeviceList[0], DeviceList[1]);

    for (i = 0; i < MAX_IDE_DEVICE; ++i)
    {
        Device = DeviceList[i];
        if (!Device)
            continue;

        if (Device->DmaMode >= UDMA_MODE(0))
            New.ModeFlags |= IDE_ACPI_TIMING_MODE_FLAG_UDMA(i);
        else
            New.ModeFlags &= ~IDE_ACPI_TIMING_MODE_FLAG_UDMA(i);
    }

    Status = AtaAcpiSetTimingMode(DeviceObject,
                                  &New,
                                  DeviceList[0] ? DeviceList[0]->IdentifyDeviceData : NULL,
                                  DeviceList[1] ? DeviceList[1]->IdentifyDeviceData : NULL);
    if (NT_SUCCESS(Status))
    {
        AtaAcpiGetTimingMode(DeviceObject, &ChanData->CurrentTimingMode);
        return;
    }

    for (i = 0; i < MAX_IDE_DEVICE; ++i)
    {
        Device = DeviceList[i];
        if (!Device)
            continue;

        Device->PioMode = AtaGetFastestMode(Device->CurrentModes & PIO_ALL);
        Device->DmaMode = PIO_MODE(0);
    }
}

/* Without ACPI the drives keep the modes of the firmware, and DMA only where it has set up the bus master for it */
static
VOID
PciIdeKeepDriveMode(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_reads_(MAX_IDE_DEVICE) PCHANNEL_DEVICE_CONFIG* DeviceList)
{
    static const ULONG DmaCapable[MAX_IDE_DEVICE] =
    {
        CHANNEL_FLAG_DRIVE0_DMA_CAPABLE,
        CHANNEL_FLAG_DRIVE1_DMA_CAPABLE
    };
    PCHANNEL_DEVICE_CONFIG Device;
    ULONG i;

    for (i = 0; i < MAX_IDE_DEVICE; ++i)
    {
        Device = DeviceList[i];
        if (!Device)
            continue;

        Device->PioMode = AtaGetFastestMode(Device->CurrentModes & PIO_ALL);
        Device->DmaMode = PIO_MODE(0);
        if (ChanData->ChanInfo & DmaCapable[i])
            Device->DmaMode = AtaGetFastestMode(Device->CurrentModes & ~PIO_ALL);
    }
}

VOID
PciIdeSetFirmwareMode(
    _In_ PATA_CONTROLLER Controller,
    _In_ ULONG Channel,
    _In_reads_(MAX_IDE_DEVICE) PCHANNEL_DEVICE_CONFIG* DeviceList)
{
    PCHANNEL_DATA_PATA ChanData = Controller->Channels[Channel];

    if (ChanData->ChanInfo & CHANNEL_FLAG_HAS_ACPI_GTM)
        PciIdeSetAcpiMode(ChanData, DeviceList);
    else
        PciIdeKeepDriveMode(ChanData, DeviceList);
}

/* A SATA drive and its port agree on the mode through the SET FEATURES command, there is no timing to set */
VOID
SataSetTransferMode(
    _In_ PATA_CONTROLLER Controller,
    _In_ ULONG Channel,
    _In_reads_(MAX_IDE_DEVICE) PCHANNEL_DEVICE_CONFIG* DeviceList)
{
    UNREFERENCED_PARAMETER(Controller);
    UNREFERENCED_PARAMETER(Channel);
    UNREFERENCED_PARAMETER(DeviceList);
}
