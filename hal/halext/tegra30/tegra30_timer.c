/*
 * PROJECT:     LiberNT HAL extensions
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tegra 3 system counter (TIMERUS) and per-processor clocks (TMR1-TMR4)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <ioaccess.h>
#include <halfuncs.h>
#include <acpitabl.h>
#include "../lib/halextlib.h"
#include "tegra30.h"

#define NDEBUG
#include <debug.h>

/* TRM 7.3: the TMR register pairs of the clocks, one per processor, and their interrupts (TRM 2.2, GIC order). */
static const USHORT Tegra30ClockOffset[TEGRA30_CLOCK_COUNT] = { 0x000, 0x008, 0x050, 0x058 };
static const UCHAR Tegra30ClockSpi[TEGRA30_CLOCK_COUNT] = { 0, 1, 41, 42 };

static ULONG_PTR volatile Tegra30TmrBase = TEGRA30_TMR_BASE;
static ULONG_PTR volatile Tegra30IctlrBase = TEGRA30_ICTLR_BASE;

FORCEINLINE
ULONG
Tegra30ReadTimerUs(VOID)
{
    return READ_REGISTER_ULONG(HalpMmio(Tegra30TmrBase, TEGRA30_TIMERUS_CNTR_1US));
}

static volatile LONG64 Tegra30CounterBase;

/* Exact while the count is less than 2^32 us (71 minutes) past Base. */
FORCEINLINE
ULONG64
Tegra30ExtendCounter(
    _In_ ULONG64 Base,
    _In_ ULONG Now)
{
    return Base + (ULONG)(Now - (ULONG)Base);
}

static
ULONG64
Tegra30TimerReadCounter(VOID)
{
    ULONG64 Base = (ULONG64)InterlockedCompareExchange64(&Tegra30CounterBase, 0, 0);

    MemoryBarrier();
    return Tegra30ExtendCounter(Base, Tegra30ReadTimerUs());
}

static
VOID
Tegra30AdvanceCounter(VOID)
{
    LONG64 Base, Counter, Previous;

    Base = InterlockedCompareExchange64(&Tegra30CounterBase, 0, 0);
    MemoryBarrier();
    Counter = (LONG64)Tegra30ExtendCounter((ULONG64)Base, Tegra30ReadTimerUs());

    while (Counter > Base)
    {
        Previous = InterlockedCompareExchange64(&Tegra30CounterBase, Counter, Base);
        if (Previous == Base)
            return;

        ASSERT(Previous > Base);
        Base = Previous;
    }
}

/* The trigger counts n + 1 ticks of the same 1 us clock (TRM 7.3.1), so the clock never fires before Deadline. */
FORCEINLINE
ULONG
Tegra30ClockTriggerValue(
    _In_ ULONG64 Deadline,
    _In_ ULONG64 Now)
{
    if (Deadline <= Now)
        return 0;

    return (ULONG)min(Deadline - Now, (ULONG64)TEGRA30_TMR_PTV_VALUE_MASK);
}

/* End of the counter. */

static
ULONG64
Tegra30TimerQueryFrequency(VOID)
{
    return TEGRA30_TIMERUS_FREQUENCY;
}

static
ULONG
Tegra30CurrentClock(VOID)
{
    ULONG Number = KeGetCurrentProcessorNumber();

    ASSERT(Number < TEGRA30_CLOCK_COUNT);
    return Number;
}

static
BOOLEAN
Tegra30TimerStartClock(
    _In_ ULONG ProcessorNumber,
    _Out_ PULONG ClockVector)
{
    ULONG Offset, Spi;

    *ClockVector = 0;
    if (ProcessorNumber >= TEGRA30_CLOCK_COUNT)
        return FALSE;

    ASSERT(ProcessorNumber == KeGetCurrentProcessorNumber());
    Offset = Tegra30ClockOffset[ProcessorNumber];
    Spi = Tegra30ClockSpi[ProcessorNumber];

    WRITE_REGISTER_ULONG(HalpMmio(Tegra30TmrBase, Offset + TEGRA30_TMR_PTV), 0);
    WRITE_REGISTER_ULONG(HalpMmio(Tegra30TmrBase, Offset + TEGRA30_TMR_PCR), TEGRA30_TMR_PCR_INTR_CLR);

    /* As Linux does: the legacy controller's CPU enable is set for each source the GIC takes. */
    WRITE_REGISTER_ULONG(HalpMmio(Tegra30IctlrBase,
                                  (Spi / 32) * TEGRA30_ICTLR_CONTROLLER_SIZE + TEGRA30_ICTLR_CPU_IER_SET),
                         1UL << (Spi % 32));

    *ClockVector = TEGRA30_GIC_SPI_BASE + Spi;
    return TRUE;
}

static
VOID
Tegra30TimerSetClockDeadline(
    _In_ ULONG64 Deadline)
{
    ULONG Offset = Tegra30ClockOffset[Tegra30CurrentClock()];
    ULONG Value = Tegra30ClockTriggerValue(Deadline, Tegra30TimerReadCounter());

    ASSERT((Value & ~TEGRA30_TMR_PTV_VALUE_MASK) == 0);
    WRITE_REGISTER_ULONG(HalpMmio(Tegra30TmrBase, Offset + TEGRA30_TMR_PTV), 0);
    WRITE_REGISTER_ULONG(HalpMmio(Tegra30TmrBase, Offset + TEGRA30_TMR_PTV), TEGRA30_TMR_PTV_EN | Value);
}

/* Each processor's tick also carries the counter's base forward, well inside the 71 minutes the extension allows. */
static
BOOLEAN
Tegra30TimerAcknowledgeClock(VOID)
{
    ULONG Offset = Tegra30ClockOffset[Tegra30CurrentClock()];

    WRITE_REGISTER_ULONG(HalpMmio(Tegra30TmrBase, Offset + TEGRA30_TMR_PCR), TEGRA30_TMR_PCR_INTR_CLR);
    Tegra30AdvanceCounter();
    return TRUE;
}

static
BOOLEAN
Tegra30MapPage(
    _Inout_ ULONG_PTR volatile *Base)
{
    PHYSICAL_ADDRESS Physical;
    PVOID Mapping;

    Physical.QuadPart = *Base;
    Mapping = MmMapIoSpace(Physical, PAGE_SIZE, MmNonCached);
    if (!Mapping)
        return FALSE;

    *Base = (ULONG_PTR)Mapping;
    return TRUE;
}

static
BOOLEAN
Tegra30TimerPhase1MapRuntimeMmio(VOID)
{
    return Tegra30MapPage(&Tegra30TmrBase) && Tegra30MapPage(&Tegra30IctlrBase);
}

static const HAL_ARM64_TIMER Tegra30Timer =
{
    "Tegra 3 TIMERUS and TMR1-TMR4",
    Tegra30TimerQueryFrequency,
    Tegra30TimerReadCounter,
    Tegra30TimerStartClock,
    Tegra30TimerSetClockDeadline,
    Tegra30TimerAcknowledgeClock,
    Tegra30TimerPhase1MapRuntimeMmio
};

static
BOOLEAN
Tegra30HasTimerGroup(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    const UCHAR *Csrt = HalAcpiGetTable(LoaderBlock, CSRT_SIGNATURE);
    const CSRT_RESOURCE_GROUP_HEADER *Group;
    ULONG Length, Offset;

    if (!Csrt)
        return FALSE;

    Length = ((const DESCRIPTION_HEADER *)Csrt)->Length;
    if (Length < sizeof(DESCRIPTION_HEADER))
        return FALSE;

    for (Offset = sizeof(DESCRIPTION_HEADER); Length - Offset >= sizeof(*Group); Offset += Group->Length)
    {
        Group = (const CSRT_RESOURCE_GROUP_HEADER *)(Csrt + Offset);
        if ((Group->Length < sizeof(*Group)) || (Group->Length > Length - Offset))
            return FALSE;

        if ((Group->VendorId == TEGRA30_CSRT_VENDOR_NVDA) && (Group->DeviceId == TEGRA30_CSRT_DEVICE_TIMER))
            return TRUE;
    }

    return FALSE;
}

BOOLEAN
Tegra30TimerProbe(
    _In_opt_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    NTSTATUS Status;

    if (!Tegra30HasTimerGroup(LoaderBlock))
        return FALSE;

    Tegra30CounterBase = Tegra30ReadTimerUs();
    DPRINT1("[TEGRA30] TIMERUS 0x%lx, USEC_CFG 0x%lx\n",
            (ULONG)Tegra30CounterBase,
            READ_REGISTER_ULONG(HalpMmio(Tegra30TmrBase, TEGRA30_TIMERUS_USEC_CFG)));

    Status = HalpArm64RegisterTimer(&Tegra30Timer);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("[TEGRA30] Timer not registered: 0x%lx\n", Status);
        return FALSE;
    }

    return TRUE;
}
