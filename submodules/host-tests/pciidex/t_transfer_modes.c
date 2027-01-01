/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The transfer modes an IDE channel gets from its firmware, and the register timings of a mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "idestack.h"

/* The ATA standard gives the shortest times in ns: address setup, active and recovery of commands and of data, cycle */
static const struct
{
    ULONG Setup, CmdActive, CmdRecovery, CmdCycle, DataActive, DataRecovery, DataCycle;
} Shortest[] =
{
    [PIO_MODE(0)] = { 70, 290, 240, 600, 165, 150, 600 },
    [PIO_MODE(1)] = { 50, 290, 93, 383, 125, 100, 383 },
    [PIO_MODE(2)] = { 30, 290, 40, 330, 100, 90, 240 },
    [PIO_MODE(3)] = { 30, 80, 70, 180, 80, 70, 180 },
    [PIO_MODE(4)] = { 25, 70, 25, 120, 70, 25, 120 },
    [SWDMA_MODE(0)] = { 120, 0, 0, 0, 480, 480, 960 },
    [SWDMA_MODE(1)] = { 90, 0, 0, 0, 240, 240, 480 },
    [SWDMA_MODE(2)] = { 60, 0, 0, 0, 120, 120, 240 },
    [MWDMA_MODE(0)] = { 60, 0, 0, 0, 215, 215, 480 },
    [MWDMA_MODE(1)] = { 45, 0, 0, 0, 80, 50, 150 },
    [MWDMA_MODE(2)] = { 25, 0, 0, 0, 70, 25, 120 },
};

static ULONG Clocks(ULONG Time, ULONG Period)
{
    return (Time * 1000 + Period - 1) / Period;
}

static VOID CheckTiming(const ATA_TIMING *Timing, ULONG Mode, ULONG Cycle, ULONG Period)
{
    HOST_CHECK(Timing->AddressSetup >= Clocks(Shortest[Mode].Setup, Period));
    HOST_CHECK(Timing->CmdActive >= Clocks(Shortest[Mode].CmdActive, Period));
    HOST_CHECK(Timing->CmdRecovery >= Clocks(Shortest[Mode].CmdRecovery, Period));
    HOST_CHECK(Timing->DataActive >= Clocks(Shortest[Mode].DataActive, Period));
    HOST_CHECK(Timing->DataRecovery >= Clocks(Shortest[Mode].DataRecovery, Period));
    HOST_CHECK(Timing->DataActive + Timing->DataRecovery >= Clocks(max(Cycle, Shortest[Mode].DataCycle), Period));
    if (Mode <= PIO_MODE(4))
        HOST_CHECK(Timing->CmdActive + Timing->CmdRecovery >= Clocks(max(Cycle, Shortest[Mode].CmdCycle), Period));
}

static VOID ModeTimings(VOID)
{
    static const ULONG Periods[] = { 30000, 15000, 20000, 25000, 7500, 40000 }, Cycles[] = { 0, 150, 240, 700 };
    CHANNEL_DEVICE_CONFIG Device = { 0 };
    PCHANNEL_DEVICE_CONFIG List[MAX_IDE_DEVICE] = { &Device };
    ATA_TIMING Timings[MAX_IDE_DEVICE];
    ULONG Pio, Dma, i, k;

    for (i = 0; i < RTL_NUMBER_OF(Periods); i++)
    for (k = 0; k < RTL_NUMBER_OF(Cycles); k++)
    for (Pio = PIO_MODE(0); Pio <= PIO_MODE(4); Pio++)
    for (Dma = PIO_MODE(0); Dma <= UDMA_MODE(6); Dma++)
    {
        if (Dma > PIO_MODE(0) && Dma < SWDMA_MODE(0))
            continue;
        Device.PioMode = Pio;
        Device.DmaMode = Dma;
        Device.MinPioCycleTime = Cycles[k];
        Device.MinSwDmaCycleTime = Cycles[(k + 1) % 4];
        Device.MinMwDmaCycleTime = Cycles[(k + 2) % 4];
        RtlFillMemory(Timings, sizeof(Timings), 0xCC);
        AtaSelectTimings(List, Timings, Periods[i], 0);
        CheckTiming(&Timings[0], Pio, Cycles[k], Periods[i]);
        if (Dma >= SWDMA_MODE(0) && Dma <= MWDMA_MODE(2))
            CheckTiming(&Timings[0], Dma, Dma >= MWDMA_MODE(0) ? Device.MinMwDmaCycleTime : Device.MinSwDmaCycleTime,
                        Periods[i]);
        HOST_CHECK(!Timings[1].AddressSetup && !Timings[1].CmdActive && !Timings[1].CmdRecovery);
        HOST_CHECK(!Timings[1].DataActive && !Timings[1].DataRecovery);
    }
}

/* The values at the 33 MHz of the PCI bus and at 66 MHz: nothing is slower than it has to be */
static VOID ExactTimings(VOID)
{
    static const struct
    {
        ULONG Period, Pio, Dma, Cycle;
        ATA_TIMING Timing;
    } Expected[] =
    {
        { 30000, PIO_MODE(0), PIO_MODE(0), 0, { 3, 11, 9, 10, 10 } },
        { 30000, PIO_MODE(1), PIO_MODE(0), 0, { 2, 10, 4, 7, 6 } },
        { 30000, PIO_MODE(2), PIO_MODE(0), 0, { 1, 10, 2, 4, 4 } },
        { 30000, PIO_MODE(3), PIO_MODE(0), 0, { 1, 3, 3, 3, 3 } },
        { 30000, PIO_MODE(4), PIO_MODE(0), 0, { 1, 3, 1, 3, 1 } },
        { 30000, PIO_MODE(4), UDMA_MODE(5), 0, { 1, 3, 1, 3, 1 } },
        { 30000, PIO_MODE(4), MWDMA_MODE(2), 0, { 1, 3, 1, 3, 1 } },
        { 30000, PIO_MODE(4), MWDMA_MODE(0), 0, { 2, 3, 1, 8, 8 } },
        { 30000, PIO_MODE(0), MWDMA_MODE(2), 0, { 3, 11, 9, 10, 10 } },
        { 30000, PIO_MODE(4), SWDMA_MODE(0), 0, { 4, 3, 1, 16, 16 } },
        { 30000, PIO_MODE(4), PIO_MODE(0), 240, { 1, 5, 3, 5, 3 } },
        { 15000, PIO_MODE(4), PIO_MODE(0), 0, { 2, 5, 3, 5, 3 } },
        { 15000, PIO_MODE(3), MWDMA_MODE(1), 0, { 3, 6, 6, 6, 6 } },
    };
    CHANNEL_DEVICE_CONFIG Device = { 0 };
    PCHANNEL_DEVICE_CONFIG List[MAX_IDE_DEVICE] = { NULL, &Device };
    ATA_TIMING Timings[MAX_IDE_DEVICE];
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Expected); i++)
    {
        Device.PioMode = Expected[i].Pio;
        Device.DmaMode = Expected[i].Dma;
        Device.MinPioCycleTime = Device.MinMwDmaCycleTime = Device.MinSwDmaCycleTime = Expected[i].Cycle;
        AtaSelectTimings(List, Timings, Expected[i].Period, 0);
        HOST_CHECK_MSG(RtlEqualMemory(&Timings[1], &Expected[i].Timing, sizeof(ATA_TIMING)), "row %u: %u, %u+%u, %u+%u",
                       (unsigned)i, (unsigned)Timings[1].AddressSetup, (unsigned)Timings[1].CmdActive,
                       (unsigned)Timings[1].CmdRecovery, (unsigned)Timings[1].DataActive, (unsigned)Timings[1].DataRecovery);
    }
}

/* Registers that both drives share get the slower value */
static VOID SharedTimings(VOID)
{
    CHANNEL_DEVICE_CONFIG Devices[2] = { { .PioMode = PIO_MODE(4) }, { .PioMode = PIO_MODE(0) } };
    PCHANNEL_DEVICE_CONFIG List[MAX_IDE_DEVICE] = { &Devices[0], &Devices[1] };
    ATA_TIMING Own[2], Shared[2];
    ULONG Flags, i;

    AtaSelectTimings(List, Own, 30000, 0);
    for (Flags = 0; Flags < 8; Flags++)
    {
        ULONG Mask = (Flags & 1 ? SHARED_ADDR_TIMINGS : 0) | (Flags & 2 ? SHARED_CMD_TIMINGS : 0) |
                     (Flags & 4 ? SHARED_DATA_TIMINGS : 0);

        AtaSelectTimings(List, Shared, 30000, Mask);
        for (i = 0; i < 2; i++)
        {
            HOST_CHECK(Shared[i].AddressSetup == Own[Flags & 1 ? 1 : i].AddressSetup);
            HOST_CHECK(Shared[i].CmdActive == Own[Flags & 2 ? 1 : i].CmdActive);
            HOST_CHECK(Shared[i].CmdRecovery == Own[Flags & 2 ? 1 : i].CmdRecovery);
            HOST_CHECK(Shared[i].DataActive == Own[Flags & 4 ? 1 : i].DataActive);
            HOST_CHECK(Shared[i].DataRecovery == Own[Flags & 4 ? 1 : i].DataRecovery);
        }
    }
}

/* The firmware reports cycle times, and is told the ones of the modes that were chosen */
#define NONE    IDE_ACPI_TIMING_MODE_NOT_SUPPORTED
#define SPLIT   IDE_ACPI_TIMING_MODE_FLAG_INDEPENDENT_TIMINGS
#define ULTRA0  IDE_ACPI_TIMING_MODE_FLAG_UDMA(0)
#define ULTRA1  IDE_ACPI_TIMING_MODE_FLAG_UDMA(1)

typedef struct
{
    ULONG Flags, Speeds[4], Modes[4], NewFlags, NewSpeeds[4];
    BOOLEAN Refused, Alone;
} ACPI_CASE;

static const ACPI_CASE AcpiCases[] =
{
    /* The fastest mode that is no faster than the firmware says */
    { SPLIT | ULTRA0 | ULTRA1, { 120, 20, 120, 60 }, { PIO_MODE(4), UDMA_MODE(5), PIO_MODE(4), UDMA_MODE(2) },
      SPLIT | ULTRA0 | ULTRA1, { 120, 20, 120, 60 } },
    { SPLIT | ULTRA0, { 200, 50, 400, 130 }, { PIO_MODE(2), UDMA_MODE(2), PIO_MODE(0), MWDMA_MODE(1) },
      SPLIT | ULTRA0, { 240, 60, 600, 150 } },
    /* Without the flag the cycle time is one of multiword DMA */
    { SPLIT, { 120, 120, 180, 480 }, { PIO_MODE(4), MWDMA_MODE(2), PIO_MODE(3), MWDMA_MODE(0) },
      SPLIT, { 120, 120, 180, 480 } },
    /* A drive the firmware runs without DMA stays so */
    { SPLIT | ULTRA1, { 120, NONE, NONE, 20 }, { PIO_MODE(4), PIO_MODE(0), PIO_MODE(0), UDMA_MODE(5) },
      SPLIT | ULTRA1, { 120, NONE, NONE, 20 } },
    /* A cycle time of no mode says nothing: what the drive is set to counts */
    { SPLIT, { 900, 900, 900, 900 }, { PIO_MODE(4), UDMA_MODE(2), PIO_MODE(4), UDMA_MODE(2) },
      SPLIT | ULTRA0 | ULTRA1, { 120, 60, 120, 60 } },
    /* One timing for both drives is the slower one */
    { ULTRA0 | ULTRA1, { 120, 20, 240, 60 }, { PIO_MODE(2), UDMA_MODE(2), PIO_MODE(2), UDMA_MODE(2) },
      ULTRA0 | ULTRA1, { 240, 60, 240, 60 } },
    { ULTRA0, { 120, 20, 180, 120 }, { PIO_MODE(3), MWDMA_MODE(2), PIO_MODE(3), MWDMA_MODE(2) }, 0, { 180, 120, 180, 120 } },
    { ULTRA0, { 180, 20, 120, NONE }, { PIO_MODE(3), UDMA_MODE(5), PIO_MODE(3), PIO_MODE(0) },
      ULTRA0, { 180, 20, 180, NONE } },
    { ULTRA0 | ULTRA1, { 120, 20, 240, 60 }, { PIO_MODE(4), UDMA_MODE(5) }, ULTRA0 | ULTRA1, { 120, 20, NONE, NONE },
      FALSE, TRUE },
    /* Firmware that does not take the timings has not set them either */
    { SPLIT | ULTRA0 | ULTRA1, { 120, 20, 120, 60 }, { PIO_MODE(4), PIO_MODE(0), PIO_MODE(4), PIO_MODE(0) },
      SPLIT | ULTRA0 | ULTRA1, { 120, 20, 120, 60 }, TRUE },
};

static VOID SetModes(PDEVICE_OBJECT Channel, CHANNEL_DEVICE_CONFIG Devices[2], BOOLEAN Alone, BOOLEAN IsNew)
{
    PCIIDEX_CHANNEL_INTERFACE Interface = GetInterface(Channel);
    PCHANNEL_DEVICE_CONFIG List[ATA_MAX_DEVICE] = { &Devices[0], Alone ? NULL : &Devices[1] };
    ULONG i;

    RtlZeroMemory(Devices, 2 * sizeof(Devices[0]));
    for (i = 0; i < 2; i++)
    {
        Devices[i].IsFixedDisk = TRUE;
        Devices[i].IsNewDevice = IsNew;
        Devices[i].SupportedModes = PIO_ALL | MWDMA_ALL | UDMA_MODES(0, 5);
        Devices[i].CurrentModes = PIO_ALL | UDMA_MODES(2, 2);
    }
    Interface.SetTransferMode(Interface.ChannelContext, List);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
}

static VOID AcpiTimings(VOID)
{
    PCM_RESOURCE_LIST Resources;
    PDEVICE_OBJECT Controller, Channels[TEST_CHANNELS];
    CHANNEL_DEVICE_CONFIG Devices[2];
    ULONG i, k;

    HasTimingMethods = TRUE;
    for (i = 0; i < RTL_NUMBER_OF(AcpiCases); i++)
    {
        const ACPI_CASE *Case = &AcpiCases[i];

        Resources = LegacyController(0x1234, 0x1111);
        Controller = AddController();
        HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
        HOST_CHECK(GetChannels(Controller, Channels) == 2);
        Timing.ModeFlags = Case->Flags;
        RtlCopyMemory(Timing.Drive, Case->Speeds, sizeof(Case->Speeds));
        HOST_CHECK(Start(Channels[0], ChannelResources(0)) == STATUS_SUCCESS);

        SetTimingCalls = 0;
        RefuseTiming = Case->Refused;
        SetModes(Channels[0], Devices, Case->Alone, i % 2);
        RefuseTiming = FALSE;
        HOST_CHECK(SetTimingCalls == 1 + i % 2);
        for (k = 0; k < (Case->Alone ? 1 : 2); k++)
        {
            HOST_CHECK_MSG(Devices[k].PioMode == Case->Modes[k * 2] && Devices[k].DmaMode == Case->Modes[k * 2 + 1],
                           "case %u, drive %u: modes %u and %u", (unsigned)i, (unsigned)k, (unsigned)Devices[k].PioMode,
                           (unsigned)Devices[k].DmaMode);
        }
        HOST_CHECK_MSG(Timing.ModeFlags == Case->NewFlags, "case %u: flags 0x%x", (unsigned)i, (unsigned)Timing.ModeFlags);
        HOST_CHECK_MSG(RtlEqualMemory(Timing.Drive, Case->NewSpeeds, sizeof(Case->NewSpeeds)), "case %u: %d %d %d %d",
                       (unsigned)i, (int)Timing.Drive[0].PioSpeed, (int)Timing.Drive[0].DmaSpeed,
                       (int)Timing.Drive[1].PioSpeed, (int)Timing.Drive[1].DmaSpeed);
        HOST_CHECK(SendMinor(Channels[0], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
        HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }
}

/* Without ACPI the modes are the ones the firmware has left in the drives */
static VOID DriveModes(VOID)
{
    static const struct
    {
        ULONG Current, DmaStatus, Pio, Dma;
    } Rows[] =
    {
        { PIO_ALL | UDMA_MODES(2, 2), 0x20, PIO_MODE(4), UDMA_MODE(2) },
        { PIO_ALL | UDMA_MODES(2, 2), 0x40, PIO_MODE(4), PIO_MODE(0) },
        { PIO_MODE0 | MWDMA_MODE2, 0x60, PIO_MODE(0), MWDMA_MODE(2) },
        { PIO_MODE0 | PIO_MODE3, 0x60, PIO_MODE(3), PIO_MODE(0) },
    };
    PCM_RESOURCE_LIST Resources;
    PDEVICE_OBJECT Controller, Channels[TEST_CHANNELS];
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Rows); i++)
    {
        CHANNEL_DEVICE_CONFIG Device = { .IsFixedDisk = TRUE, .SupportedModes = PIO_ALL | MWDMA_ALL | UDMA_ALL,
                                         .CurrentModes = Rows[i].Current };
        PCHANNEL_DEVICE_CONFIG List[ATA_MAX_DEVICE] = { &Device };
        PCIIDEX_CHANNEL_INTERFACE Interface;

        Resources = LegacyController(0x1234, 0x1111);
        Drives[0].DmaStatus = (UCHAR)Rows[i].DmaStatus;
        Controller = AddController();
        HOST_CHECK(Start(Controller, Resources) == STATUS_SUCCESS);
        HOST_CHECK(GetChannels(Controller, Channels) == 2);
        HOST_CHECK(Start(Channels[0], ChannelResources(0)) == STATUS_SUCCESS);
        Interface = GetInterface(Channels[0]);
        Interface.SetTransferMode(Interface.ChannelContext, List);
        HOST_CHECK_MSG(Device.PioMode == Rows[i].Pio && Device.DmaMode == Rows[i].Dma, "row %u: modes %u and %u", (unsigned)i,
                       (unsigned)Device.PioMode, (unsigned)Device.DmaMode);
        HOST_CHECK(SendMinor(Channels[0], IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
        HOST_CHECK(SendMinor(Controller, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    }
}

int main(void)
{
    RUN_CASE(ModeTimings);
    RUN_CASE(ExactTimings);
    RUN_CASE(SharedTimings);
    RUN_CASE(AcpiTimings);
    RUN_CASE(DriveModes);
    return HOST_CHECK_DONE();
}
