/*
 * PROJECT:     LiberNT PCI host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI PDO power sequencing across a restart
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * Host-native test: PCI PDO power sequencing across a device restart.
 *
 * Compiles the real pdopower.c power-sequencing unit and drives it against an
 * emulated PCI configuration space whose D-state transitions complete
 * asynchronously, the behavior the PCI Power Management specification allows
 * and AMD xHCI silicon exhibits: the configuration write that programs a low
 * power state returns before the device has finished entering it, so a start
 * that closely follows the remove-time power-down can read the pre-transition
 * state.  The bus driver knows which state it last programmed; the wake at
 * start must therefore not depend on the transient PMCSR readout.
 *
 * The emulation is deterministic: virtual time advances only through the
 * delays the driver itself performs, and the harness scripts exactly when the
 * pending transition applies relative to the driver sequence under test.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "ntifs.h"
#include "../../../drivers/bus/pci/pci.h"

/* ---------- virtual clock (microseconds), advanced only by driver delays ---------- */

static uint64_t g_VtimeUs;

static ULONGLONG KeQueryInterruptTime(void)
{
    return g_VtimeUs * 10;
}

/* ---------- emulated PCI configuration space ---------- */

#define PM_CAP_OFFSET 0x50
#define EMU_D0 0
#define EMU_D3 3

static uint8_t g_Config[256];

/* Power state machine of the emulated device.
 *
 * A write of a low-power state to the PMCSR power field does not take effect
 * in the readout until the transition completes at PendingApplyTimeUs.  This
 * models the asynchronous entry into D3 the specification permits: the
 * configuration transaction completes first, the device finishes the
 * transition inside afterwards.
 *
 * EatD0DuringEntry models a device where a D0 write that arrives while the
 * entry into D3 is still in flight is lost instead of winning over it; the
 * bus driver must notice and repeat the write.
 */
static int g_CurrentDState;       /* what PMCSR bits 1:0 read as */
static int g_PendingDState = -1;  /* latched write not yet effective */
static uint64_t g_PendingApplyTimeUs;
static int g_EatD0DuringEntry;
static uint64_t g_EntryTimeUs = 4000;
static uint64_t g_ExitTimeUs = 1000;
static int g_D0WriteCount;
static int g_D3WriteCount;
static int g_EatenD0Writes;
static int g_IgnoreD0Writes;
static int g_ShortRead;
static int g_PowerCut;
static uint64_t g_CutAtUs;

static void PmcsrWrite(uint16_t Value)
{
    int State = Value & 3;
    if (State == EMU_D3)
    {
        g_D3WriteCount++;
        /* Entering D3 completes inside the device after the configuration
         * write; slow silicon can take tens of milliseconds. */
        if (g_PendingDState < 0)
        {
            g_PendingDState = EMU_D3;
            g_PendingApplyTimeUs = g_VtimeUs + g_EntryTimeUs;
        }
        return;
    }
    if (State == EMU_D0)
    {
        g_D0WriteCount++;
        if (g_IgnoreD0Writes)
            return;
        if (g_EatD0DuringEntry && g_PendingDState == EMU_D3)
        {
            /* The write loses against the in-flight entry into D3. */
            g_EatenD0Writes++;
            return;
        }
        if (g_PendingDState == EMU_D0)
            return; /* already leaving, keep the first completion time */
        g_PendingDState = EMU_D0;
        /* Leaving D3 becomes visible after the transition completes inside;
         * slow silicon can take tens of milliseconds. */
        g_PendingApplyTimeUs = g_VtimeUs + (g_CurrentDState == EMU_D3 ? g_ExitTimeUs : 0);
    }
}

static void EmuAdvance(void)
{
    if (g_PendingDState >= 0 && g_VtimeUs >= g_PendingApplyTimeUs)
    {
        g_CurrentDState = g_PendingDState;
        g_PendingDState = -1;
    }
}

/* ---------- driver-visible configuration access seam ---------- */

static PCI_DEVICE *g_Device;

ULONG
PciReadDeviceConfig(
    _In_ PCI_DEVICE *Device,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    (void)Device;
    EmuAdvance();
    if (Offset + Length > sizeof(g_Config))
        return 0;
    if (g_PowerCut && g_VtimeUs >= g_CutAtUs)
        return 0;
    if (g_ShortRead && Offset == PM_CAP_OFFSET + 4 && Length == sizeof(USHORT))
    {
        *(UCHAR *)Buffer = EMU_D0;
        return 1;
    }
    memcpy(Buffer, g_Config + Offset, Length);
    if (Offset <= (ULONG)(PM_CAP_OFFSET + 4) && Offset + Length > (ULONG)(PM_CAP_OFFSET + 4))
    {
        /* The power state field reads as the state the device is actually in:
         * while a transition is in flight the readout still shows the state
         * the device is leaving.  The rest of the register is storage. */
        uint8_t *PmcsrLo = (uint8_t *)Buffer + (PM_CAP_OFFSET + 4 - Offset);
        *PmcsrLo = (uint8_t)((*PmcsrLo & ~3u) | (unsigned)g_CurrentDState);
    }
    return Length;
}

ULONG
PciWriteDeviceConfig(
    _In_ PCI_DEVICE *Device,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    (void)Device;
    EmuAdvance();
    if (Offset + Length > sizeof(g_Config))
        return 0;
    memcpy(g_Config + Offset, Buffer, Length);
    if (Offset <= (ULONG)(PM_CAP_OFFSET + 4) && Offset + Length > (ULONG)(PM_CAP_OFFSET + 4))
    {
        uint16_t Pmcsr;
        memcpy(&Pmcsr, g_Config + PM_CAP_OFFSET + 4, sizeof(Pmcsr));
        PmcsrWrite(Pmcsr);
    }
    return Length;
}

/* ---------- kernel stubs used by the power sequencing unit ---------- */

KIRQL
KeGetCurrentIrql(void)
{
    return PASSIVE_LEVEL;
}

NTSTATUS
KeDelayExecutionThread(
    KPROCESSOR_MODE WaitMode,
    BOOLEAN Alertable,
    PLARGE_INTEGER Interval)
{
    (void)WaitMode;
    (void)Alertable;
    /* Negative relative 100 ns units. */
    g_VtimeUs += (uint64_t)(-Interval->QuadPart) / 10;
    EmuAdvance();
    return STATUS_SUCCESS;
}

void
KeStallExecutionProcessor(ULONG MicroSeconds)
{
    g_VtimeUs += MicroSeconds;
    EmuAdvance();
}

static int g_PlatformWakes;
static int g_AcpiCalls;
static int g_StateAtAcpi;
static ULONG g_AcpiFlags;

NTSTATUS
PciAcpiSetPower(ULONG Segment, ULONG Bus, ULONG Device, ULONG Function,
                ULONG State, ULONG Flags, PULONG ReachedState)
{
    (void)ReachedState;
    if (Segment != 0 || Bus != 3 || Device != 0 || Function != 3 || State != 0)
        abort();

    g_AcpiCalls++;
    g_StateAtAcpi = g_CurrentDState;
    g_AcpiFlags = Flags;
    if (!g_PlatformWakes)
        return STATUS_NOT_SUPPORTED;

    g_PowerCut = 0;
    g_CurrentDState = EMU_D0;
    g_PendingDState = -1;
    return STATUS_SUCCESS;
}

/* ---------- pull in the unit under test ---------- */

#include "../../../drivers/bus/pci/pdopower.c"

/* ---------- emulation setup ---------- */

static void EmuReset(void)
{
    memset(g_Config, 0, sizeof(g_Config));
    /* Type-0 header with a PM capability at 0x50. */
    g_Config[0x00] = 0x22; g_Config[0x01] = 0x10;   /* vendor 1022 */
    g_Config[0x02] = 0xE5; g_Config[0x03] = 0x15;   /* device 15e5 */
    g_Config[0x0E] = 0x00;                          /* header type 0 */
    g_Config[PM_CAP_OFFSET + 0] = 0x01;             /* PM capability id */
    g_Config[PM_CAP_OFFSET + 1] = 0x00;             /* next pointer */
    g_Config[PM_CAP_OFFSET + 4] = 0x00;             /* PMCSR: D0 */
    g_Config[PM_CAP_OFFSET + 5] = 0x00;
    g_PowerCut = 0;
    g_CurrentDState = EMU_D0;
    g_PendingDState = -1;
    g_EatD0DuringEntry = 0;
    g_EntryTimeUs = 4000;
    g_ExitTimeUs = 1000;
    g_D0WriteCount = 0;
    g_D3WriteCount = 0;
    g_EatenD0Writes = 0;
    g_IgnoreD0Writes = 0;
    g_ShortRead = 0;
    g_PlatformWakes = 0;
    g_AcpiCalls = 0;
    g_StateAtAcpi = -1;
    g_AcpiFlags = 0;
    g_VtimeUs = 0;
}

static PCI_DEVICE g_Dev;
static int g_PmCap = PM_CAP_OFFSET;

static void EmuSetupDevice(void)
{
    memset(&g_Dev, 0, sizeof(g_Dev));
    g_Dev.BusNumber = 3;
    g_Dev.Segment = 0;
    g_Dev.SlotNumber.u.bits.DeviceNumber = 0;
    g_Dev.SlotNumber.u.bits.FunctionNumber = 3;
    g_Dev.PmCapability = (UCHAR)g_PmCap;
    g_Device = &g_Dev;
}

/* Read the PMCSR power state the way hardware would report it now. */
static int EmuHwDState(void)
{
    EmuAdvance();
    return g_CurrentDState;
}

/* ---------- checks ---------- */

static int g_Checks;
static int g_Failures;

#define CHECK(cond, msg) do { \
    g_Checks++; \
    if (!(cond)) { g_Failures++; printf("not ok %d - %s\n", g_Checks, msg); } \
    else printf("ok %d - %s\n", g_Checks, msg); \
} while (0)

static BOOLEAN CheckedWake(DEVICE_POWER_STATE TrackedState)
{
    BOOLEAN Woke;

    CHECK(PciPdoEnsureD0ForStart(&g_Dev, TrackedState, &Woke) == STATUS_SUCCESS,
          "start may proceed");
    CHECK(EmuHwDState() == EMU_D0, "resource programming can start in D0");
    return Woke;
}

/*
 * Scenario A: the remove-time power-down is still in flight when the start
 * arrives.  The PMCSR readout at start time still shows D0 because the entry
 * into D3 has not completed inside the device, but the bus driver itself put
 * the device into D3.  The start must transition the device back to D0;
 * otherwise the entry completes afterwards and the device decodes nothing.
 */
static void TestInFlightPowerDown(void)
{
    printf("# scenario A: start during in-flight D3 entry\n");
    EmuReset();
    EmuSetupDevice();

    /* Remove path: the bus driver powers the device down.  The write latches
     * but the device finishes entering D3 only 4 ms later. */
    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    CHECK(g_D3WriteCount == 1, "remove wrote D3 once");

    /* The start arrives 1 ms later: the entry is still in flight, the
     * hardware readout is still D0. */
    g_VtimeUs = 1000;
    EmuAdvance();
    CHECK(EmuHwDState() == EMU_D0, "PMCSR still reads D0 while the D3 entry is in flight");

    {
        BOOLEAN Woke = CheckedWake(PowerDeviceD3);

        CHECK(Woke == TRUE, "start wakes the device it powered down despite the D0 readout");
        CHECK(EmuHwDState() == EMU_D0, "device is in D0 when the start programs its BARs");
    }

    /* Let every transition settle; the device must end in D0, never in the
     * low-power state the remove tried to reach. */
    g_VtimeUs += 40000;
    EmuAdvance();
    CHECK(EmuHwDState() == EMU_D0, "device settles in D0 after the restart");
}

/*
 * Scenario B: same interleaving on a device whose in-flight entry into D3
 * would eat a D0 write that raced it.  The start must order its write after
 * the completed entry instead: exactly one write, issued only once the
 * readout reports the low-power state, and nothing is ever eaten.
 */
static void TestInFlightEntryBeatsFirstD0Write(void)
{
    printf("# scenario B: the D0 write is ordered after the in-flight entry\n");
    EmuReset();
    EmuSetupDevice();
    g_EatD0DuringEntry = 1;

    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_VtimeUs = 1000;
    EmuAdvance();

    {
        BOOLEAN Woke = CheckedWake(PowerDeviceD3);

        CHECK(Woke == TRUE, "start wakes the device it powered down");
        CHECK(EmuHwDState() == EMU_D0, "device reaches D0 after the write");
        CHECK(g_D0WriteCount == 1, "exactly one D0 write, ordered after the completed entry");
        CHECK(g_EatenD0Writes == 0, "no write ever races the in-flight entry");
    }

    g_VtimeUs += 40000;
    EmuAdvance();
    CHECK(EmuHwDState() == EMU_D0, "device settles in D0 after the restart");
}

/*
 * Scenario C: the entry into D3 completed before the start, the readout is
 * honest.  Exactly one D0 write must bring the device back.
 */
static void TestSettledPowerDown(void)
{
    printf("# scenario C: start after the D3 entry completed\n");
    EmuReset();
    EmuSetupDevice();

    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_VtimeUs = 10000;
    EmuAdvance();
    CHECK(EmuHwDState() == EMU_D3, "device reached D3 before the start");

    {
        int WritesBefore = g_D0WriteCount;
        BOOLEAN Woke = CheckedWake(PowerDeviceD3);

        CHECK(Woke == TRUE, "start wakes the settled D3 device");
        CHECK(EmuHwDState() == EMU_D0, "device is in D0 when the start programs its BARs");
        CHECK(g_D0WriteCount == WritesBefore + 1, "exactly one D0 write for a settled device");
    }
}

/*
 * Scenario D: a device that was never powered down must be left alone at
 * start: no spurious writes, no delay added to the boot path.
 */
static void TestUndisturbedD0Device(void)
{
    printf("# scenario D: plain start of a D0 device\n");
    EmuReset();
    EmuSetupDevice();

    {
        BOOLEAN Woke = CheckedWake(PowerDeviceD0);

        CHECK(g_AcpiCalls == 1 && !g_AcpiFlags, "undisturbed D0 still requests platform power without force");
        CHECK(Woke == FALSE, "no wake for a device that stayed in D0");
        CHECK(g_D0WriteCount == 0, "no configuration writes for an undisturbed device");
    }
}

/* Scenario E: no PM capability means no power management at all. */
static void TestNoPmCapability(void)
{
    printf("# scenario E: device without a PM capability\n");
    EmuReset();
    EmuSetupDevice();
    g_Dev.PmCapability = 0;

    {
        BOOLEAN Woke = CheckedWake(PowerDeviceD3);

        CHECK(g_AcpiCalls == 1 && g_AcpiFlags == ACPI_PCI_SET_POWER_FLAG_FORCE,
              "tracked D3 requires platform power even without PMCSR");
        CHECK(Woke == FALSE, "no wake without a PM capability");
        CHECK(g_D0WriteCount == 0, "no writes without a PM capability");
    }
}


/*
 * Scenario F: slow silicon, the entry into D3 completes inside the device
 * only 15 ms after the write, later than the post-write recovery delay of
 * the D0 write that the in-flight entry eats.  The confirmation readback at
 * that point still reports the pre-transition D0, so readback alone cannot
 * prove the device stayed up: the start must order its D0 write after the
 * completed entry instead of trusting any readout taken while the entry is
 * still in flight.  The Linux quirk for Ryzen xHCI documents transitions
 * that need an extended delay of 20 ms on exactly this silicon.
 */
static void TestSlowEntryOutlivesVerification(void)
{
    printf("# scenario F: slow entry completes after the verification read\n");
    EmuReset();
    EmuSetupDevice();
    g_EatD0DuringEntry = 1;
    g_EntryTimeUs = 15000;

    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_VtimeUs = 1000;
    EmuAdvance();
    CHECK(EmuHwDState() == EMU_D0, "PMCSR still reads D0 while the slow D3 entry is in flight");

    {
        BOOLEAN Woke = CheckedWake(PowerDeviceD3);

        CHECK(Woke == TRUE, "start wakes the device it powered down");
        CHECK(EmuHwDState() == EMU_D0, "device is in D0 when the start programs its BARs");
    }

    g_VtimeUs += 40000;
    EmuAdvance();
    CHECK(EmuHwDState() == EMU_D0, "device settles in D0, the eaten write did not doom it");
}

/*
 * Scenario G: slow silicon leaving D3: the D0 transition needs longer than
 * the recovery delay before the readout reports it, the extended delay the
 * Linux Ryzen xHCI quirk documents.  The confirmation readback must not
 * mistake the in-progress transition for a lost write fatally: repeating
 * the write is harmless and the device reaches D0.
 */
static void TestSlowExitOutlivesRecoveryDelay(void)
{
    printf("# scenario G: slow D0 transition outlives the recovery delay\n");
    EmuReset();
    EmuSetupDevice();
    g_ExitTimeUs = 25000;

    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_VtimeUs = 10000;
    EmuAdvance();
    CHECK(EmuHwDState() == EMU_D3, "device reached D3 before the start");

    {
        BOOLEAN Woke = CheckedWake(PowerDeviceD3);

        CHECK(Woke == TRUE, "start wakes the settled D3 device");
    }

    g_VtimeUs += 40000;
    EmuAdvance();
    CHECK(EmuHwDState() == EMU_D0, "device reaches D0 once the slow transition completes");
}

static void TestUnresponsiveD3Device(void)
{
    BOOLEAN Woke = TRUE;

    EmuReset();
    EmuSetupDevice();
    g_IgnoreD0Writes = 1;
    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_VtimeUs = 10000;

    CHECK(PciPdoEnsureD0ForStart(&g_Dev, PowerDeviceD3, &Woke) == STATUS_DEVICE_POWER_FAILURE,
          "start fails before resource programming if D0 never becomes visible");
    CHECK(!Woke, "failed D0 writes do not report a confirmed wake");
    CHECK(g_D0WriteCount == 3, "D0 retry count is bounded");
    CHECK(EmuHwDState() == EMU_D3, "the unresponsive device is still in D3");
}

static void TestEntryExceedsWaitBound(void)
{
    BOOLEAN Woke = TRUE;

    EmuReset();
    EmuSetupDevice();
    g_EntryTimeUs = 40000;
    g_EatD0DuringEntry = 1;
    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_VtimeUs = 1000;

    CHECK(PciPdoEnsureD0ForStart(&g_Dev, PowerDeviceD3, &Woke) == STATUS_DEVICE_POWER_FAILURE,
          "start fails if entry into D3 is still pending at the limit");
    CHECK(!g_AcpiCalls, "no platform wake races an unfinished D3 entry");
    CHECK(!Woke, "a transient D0 readout does not confirm a wake");
    CHECK(g_D0WriteCount == 0, "no D0 write races the pending D3 entry");
    CHECK(g_VtimeUs == 26000, "the entry wait is bounded to 25 ms");
}

static void TestPlatformWake(uint64_t StartUs)
{
    BOOLEAN Woke;

    EmuReset();
    EmuSetupDevice();
    g_PlatformWakes = 1;
    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_VtimeUs = StartUs;
    EmuAdvance();

    Woke = CheckedWake(PowerDeviceD3);
    CHECK(g_AcpiCalls == 1 && g_StateAtAcpi == EMU_D3, "D3 entry completes before platform wake");
    CHECK(g_AcpiFlags == ACPI_PCI_SET_POWER_FLAG_FORCE, "force platform power for tracked D3");
    CHECK(Woke, "refresh cached configuration after platform wake");
    CHECK(!g_D0WriteCount, "platform already restored D0");
    CHECK(g_VtimeUs == (StartUs < g_EntryTimeUs ? g_EntryTimeUs : StartUs),
          "wait only for pending D3 entry, never for D3 after platform wake");
}

/* A disabled device can lose power during sleep and return in D0
 * without the PDO receiving a device power IRP to update tracked D3. */
static void TestResumeInD0(uint64_t AgeUs)
{
    BOOLEAN Woke;
    uint64_t StartUs;

    EmuReset();
    EmuSetupDevice();
    g_VtimeUs = 500000000;
    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_VtimeUs += AgeUs;
    EmuAdvance();
    CHECK(EmuHwDState() == EMU_D3 && g_PendingDState == -1, "D3 completed before resume");
    g_CurrentDState = EMU_D0;
    StartUs = g_VtimeUs;

    Woke = CheckedWake(PowerDeviceD3);
    CHECK(Woke, "refresh configuration after a reset during sleep");
    CHECK(g_VtimeUs == StartUs, "do not wait for stale D3 after resume");
    CHECK(g_AcpiCalls == 1 && g_AcpiFlags == ACPI_PCI_SET_POWER_FLAG_FORCE,
          "restore platform power despite the D0 readout");
    CHECK(!g_D0WriteCount, "no redundant D0 write after resume");
}

static void TestRecentPowerDownAfterResume(void)
{
    BOOLEAN Woke;

    EmuReset();
    EmuSetupDevice();
    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_VtimeUs += 60000000;
    EmuAdvance();
    CHECK(CheckedWake(PowerDeviceD3), "old D3 still needs a wake when hardware remains low");
    CHECK(g_D0WriteCount == 1, "wake settled D3 through PMCSR");

    g_EntryTimeUs = 150000;
    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_VtimeUs += 99000;
    EmuAdvance();
    CHECK(PciPdoEnsureD0ForStart(&g_Dev, PowerDeviceD3, &Woke) == STATUS_DEVICE_POWER_FAILURE,
          "a new power-down renews the entry guard even at high uptime");
    CHECK(!Woke && g_AcpiCalls == 1 && g_D0WriteCount == 1,
          "do not wake over the second pending entry");
}

static void TestShortPmcsrRead(void)
{
    BOOLEAN Woke;

    EmuReset();
    EmuSetupDevice();
    g_ShortRead = 1;
    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    CHECK(!g_D3WriteCount, "do not modify PMCSR from a partial read");
    CHECK(PciGetPowerLevel(&g_Dev) == PowerDeviceUnspecified,
          "a partial PMCSR read cannot identify the power state");
    CHECK(PciPdoEnsureD0ForStart(&g_Dev, PowerDeviceD0, &Woke) == STATUS_DEVICE_POWER_FAILURE,
          "a partial D0 read cannot authorize resource programming");
    CHECK(!Woke && !g_D0WriteCount, "no wake or write without a complete PMCSR");

    EmuReset();
    EmuSetupDevice();
    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_ShortRead = 1;
    CHECK(PciPdoEnsureD0ForStart(&g_Dev, PowerDeviceD3, &Woke) == STATUS_DEVICE_POWER_FAILURE,
          "a partial read cannot confirm a recent D3 entry");
    CHECK(!Woke && g_AcpiCalls == 1 && !g_D0WriteCount && g_VtimeUs == 0,
          "fail after platform wake if PMCSR stays unreadable");
}

static void TestPlatformPowerCut(uint64_t StartUs)
{
    BOOLEAN Woke;

    EmuReset();
    EmuSetupDevice();
    g_PlatformWakes = 1;
    PciSetPowerLevel(&g_Dev, PowerDeviceD3);
    g_PowerCut = 1;
    g_CutAtUs = g_EntryTimeUs;
    g_VtimeUs = StartUs;
    EmuAdvance();

    Woke = CheckedWake(PowerDeviceD3);
    CHECK(Woke, "refresh the header when platform power restores access");
    CHECK(g_AcpiCalls == 1 && g_AcpiFlags == ACPI_PCI_SET_POWER_FLAG_FORCE,
          "force platform wake once when configuration space goes away");
    CHECK(!g_D0WriteCount && g_VtimeUs == g_CutAtUs,
          "wait only while the device still reports transient D0");
}

int main(void)
{
    TestPlatformPowerCut(4000);
    TestPlatformPowerCut(1000);
    TestShortPmcsrRead();
    TestResumeInD0(60000000);
    TestResumeInD0(100000);
    TestRecentPowerDownAfterResume();
    TestPlatformWake(10000);
    TestPlatformWake(1000);
    TestInFlightPowerDown();
    TestInFlightEntryBeatsFirstD0Write();
    TestSettledPowerDown();
    TestUndisturbedD0Device();
    TestNoPmCapability();
    TestSlowEntryOutlivesVerification();
    TestSlowExitOutlivesRecoveryDelay();
    TestUnresponsiveD3Device();
    TestEntryExceedsWaitBound();

    printf("# %d checks, %d failures\n", g_Checks, g_Failures);
    return g_Failures ? 1 : 0;
}
