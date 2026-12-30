/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Timings of the ATA transfer modes, in ns and in clocks of a controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

#define ATA_PIO2_COMMAND_CYCLE  330

/* The shortest cycle time (t0) of each mode in ns */
static const USHORT AtaCycleTimes[] =
{
    [PIO_MODE(0)] = 600, [PIO_MODE(1)] = 383, [PIO_MODE(2)] = 240, [PIO_MODE(3)] = 180, [PIO_MODE(4)] = 120,
    [SWDMA_MODE(0)] = 960, [SWDMA_MODE(1)] = 480, [SWDMA_MODE(2)] = 240,
    [MWDMA_MODE(0)] = 480, [MWDMA_MODE(1)] = 150, [MWDMA_MODE(2)] = 120,
    [UDMA_MODE(0)] = 120, [UDMA_MODE(1)] = 80, [UDMA_MODE(2)] = 60, [UDMA_MODE(3)] = 45, [UDMA_MODE(4)] = 30,
    [UDMA_MODE(5)] = 20, [UDMA_MODE(6)] = 15,
};

/* The other times of the modes in ns: address setup (t1), active (t2) and recovery (t2i) of commands and of data */
static const ATA_TIMING AtaModeTimes[] =
{
    [PIO_MODE(0)] = { 70, 290, 240, 165, 150 },
    [PIO_MODE(1)] = { 50, 290, 93, 125, 100 },
    [PIO_MODE(2)] = { 30, 290, 40, 100, 90 },
    [PIO_MODE(3)] = { 30, 80, 70, 80, 70 },
    [PIO_MODE(4)] = { 25, 70, 25, 70, 25 },
    [SWDMA_MODE(0)] = { 120, 0, 0, 480, 480 },
    [SWDMA_MODE(1)] = { 90, 0, 0, 240, 240 },
    [SWDMA_MODE(2)] = { 60, 0, 0, 120, 120 },
    [MWDMA_MODE(0)] = { 60, 0, 0, 215, 215 },
    [MWDMA_MODE(1)] = { 45, 0, 0, 80, 50 },
    [MWDMA_MODE(2)] = { 25, 0, 0, 70, 25 },
};

ULONG
AtaGetModeCycleTime(
    _In_ ULONG Mode)
{
    ASSERT(Mode < RTL_NUMBER_OF(AtaCycleTimes));

    return AtaCycleTimes[Mode];
}

static
ATATIM
AtaToClocks(
    _In_ ULONG Time,
    _In_ ULONG ClockPeriodPs)
{
    return (ATATIM)((Time * 1000 + ClockPeriodPs - 1) / ClockPeriodPs);
}

/* Active and recovery time fill the cycle: what is missing is shared between them */
static
VOID
AtaFillCycle(
    _Inout_ ATATIM *Active,
    _Inout_ ATATIM *Recovery,
    _In_ ATATIM Cycle)
{
    if (*Active + *Recovery >= Cycle)
        return;

    *Active += (Cycle - (*Active + *Recovery)) / 2;
    *Recovery = Cycle - *Active;
}

static
VOID
AtaGetModeTiming(
    _In_ PCHANNEL_DEVICE_CONFIG Device,
    _In_ ULONG Mode,
    _In_ ULONG ClockPeriodPs,
    _Out_ PATA_TIMING Timing)
{
    const ATA_TIMING *Times = &AtaModeTimes[Mode];
    ULONG DeviceCycle, CommandCycle;

    ASSERT(Mode < RTL_NUMBER_OF(AtaModeTimes));

    Timing->AddressSetup = AtaToClocks(Times->AddressSetup, ClockPeriodPs);
    Timing->CmdActive = AtaToClocks(Times->CmdActive, ClockPeriodPs);
    Timing->CmdRecovery = AtaToClocks(Times->CmdRecovery, ClockPeriodPs);
    Timing->DataActive = AtaToClocks(Times->DataActive, ClockPeriodPs);
    Timing->DataRecovery = AtaToClocks(Times->DataRecovery, ClockPeriodPs);

    if (Mode >= MWDMA_MODE(0))
        DeviceCycle = Device->MinMwDmaCycleTime;
    else if (Mode >= SWDMA_MODE(0))
        DeviceCycle = Device->MinSwDmaCycleTime;
    else
        DeviceCycle = Device->MinPioCycleTime;

    AtaFillCycle(&Timing->DataActive,
                 &Timing->DataRecovery,
                 AtaToClocks(max(DeviceCycle, AtaCycleTimes[Mode]), ClockPeriodPs));

    /* Only the PIO modes have command timings. The commands of mode 2 are slower than its data */
    if (Mode <= PIO_MODE(4))
    {
        CommandCycle = (Mode == PIO_MODE(2)) ? ATA_PIO2_COMMAND_CYCLE : AtaCycleTimes[Mode];
        AtaFillCycle(&Timing->CmdActive,
                     &Timing->CmdRecovery,
                     AtaToClocks(max(DeviceCycle, CommandCycle), ClockPeriodPs));
    }
}

/* Takes the slower one of two timings for the registers of the mask */
static
VOID
AtaMergeTimings(
    _Inout_ PATA_TIMING Timing,
    _In_ const ATA_TIMING *Other,
    _In_ ULONG Mask)
{
    if (Mask & SHARED_ADDR_TIMINGS)
        Timing->AddressSetup = max(Timing->AddressSetup, Other->AddressSetup);

    if (Mask & SHARED_CMD_TIMINGS)
    {
        Timing->CmdActive = max(Timing->CmdActive, Other->CmdActive);
        Timing->CmdRecovery = max(Timing->CmdRecovery, Other->CmdRecovery);
    }

    if (Mask & SHARED_DATA_TIMINGS)
    {
        Timing->DataActive = max(Timing->DataActive, Other->DataActive);
        Timing->DataRecovery = max(Timing->DataRecovery, Other->DataRecovery);
    }
}

/* The controller is set up once for a drive, so its timings fit both the PIO mode and the DMA mode of the drive */
VOID
AtaSelectTimings(
    _In_reads_(MAX_IDE_DEVICE) PCHANNEL_DEVICE_CONFIG* DeviceList,
    _Out_writes_all_(MAX_IDE_DEVICE) PATA_TIMING Timings,
    _In_range_(>, 0) ULONG ClockPeriodPs,
    _In_ ULONG Flags)
{
    PCHANNEL_DEVICE_CONFIG Device;
    ATA_TIMING DmaTiming;
    ULONG i;

    RtlZeroMemory(Timings, MAX_IDE_DEVICE * sizeof(*Timings));

    for (i = 0; i < MAX_IDE_DEVICE; ++i)
    {
        Device = DeviceList[i];
        if (!Device)
            continue;

        AtaGetModeTiming(Device, Device->PioMode, ClockPeriodPs, &Timings[i]);

        /* Ultra DMA has a clock of its own */
        if (Device->DmaMode >= SWDMA_MODE(0) && Device->DmaMode < UDMA_MODE(0))
        {
            AtaGetModeTiming(Device, Device->DmaMode, ClockPeriodPs, &DmaTiming);
            AtaMergeTimings(&Timings[i], &DmaTiming, SHARED_ADDR_TIMINGS | SHARED_CMD_TIMINGS | SHARED_DATA_TIMINGS);
        }
    }

    AtaMergeTimings(&Timings[0], &Timings[1], Flags);
    AtaMergeTimings(&Timings[1], &Timings[0], Flags);
}
