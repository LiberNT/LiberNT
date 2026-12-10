/*
 * PROJECT:         ReactOS HAL
 * LICENSE:         GPL - See COPYING in the top level directory
 * FILE:            hal/halx86/apic/tsc.c
 * PURPOSE:         HAL Routines for TSC handling
 * PROGRAMMERS:     Timo Kreuzer (timo.kreuzer@reactos.org)
 */

/* INCLUDES ******************************************************************/

#include <hal.h>
#include "tsc.h"
#include "apicp.h"
#include "halstall.h"
#define NDEBUG
#include <debug.h>

LARGE_INTEGER HalpCpuClockFrequency = {{INITIAL_STALL_COUNT * 1000000}};

UCHAR TscCalibrationPhase;
ULONG64 TscCalibrationArray[NUM_SAMPLES];

#define HALP_PERFORMANCE_FREQUENCY 10000000ULL
#define RTC_MODE 6 /* Mode 6 is 1024 Hz */
#define SAMPLE_FREQUENCY ((32768 << 1) >> RTC_MODE)

#define PM_TIMER_FREQUENCY 3579545UL
#define PM_CALIBRATION_MAX_POLLS 1000000UL

/* IA-PC HPET: capabilities with the period in femtoseconds, configuration, main counter */
#define HPET_GENERAL_CAPABILITIES 0x000
#define HPET_GENERAL_CONFIGURATION 0x010
#define HPET_MAIN_COUNTER 0x0F0
#define HPET_ENABLE_CNF 0x1
#define HPET_MIN_PERIOD_FS 1000000UL
#define HPET_MAX_PERIOD_FS 100000000UL

/* The RTC gives NUM_SAMPLES interrupts in a few milliseconds; one that never
 * interrupts is given up on after 2^30 TSC ticks, a fraction of a second. */
#define RTC_CALIBRATION_MAX_TSC_TICKS (1ULL << 30)

typedef ULONG (*PHALP_READ_COUNTER)(PVOID Context);

/* PRIVATE FUNCTIONS *********************************************************/

static
ULONG64
HalpReadOrderedTsc(VOID)
{
    int CpuInfo[4];

    /* CPUID also works on pre-SSE2 processors supported by the x86 HAL. */
#if defined(__GNUC__) || defined(__clang__)
    __asm__ __volatile__("cpuid"
                         : "=a" (CpuInfo[0]), "=b" (CpuInfo[1]),
                           "=c" (CpuInfo[2]), "=d" (CpuInfo[3])
                         : "a" (0)
                         : "memory");
#else
    {
        volatile int SerializingValue;
        __cpuid(CpuInfo, 0);
        SerializingValue = CpuInfo[0];
        _ReadWriteBarrier();
    }
#endif
    return __rdtsc();
}

/* A Hyper-V compatible hypervisor that grants the frequency MSRs reports the
 * TSC and local APIC timer frequencies directly. Measuring them against its
 * emulated timers can be off when its virtual clock is catching up. */
BOOLEAN
HalpReadHypervisorFrequency(
    _In_ ULONG Msr,
    _Out_ PULONG64 Frequency)
{
    INT CpuInfo[4];

    *Frequency = 0;

    __cpuid(CpuInfo, 1);
    if (!(CpuInfo[2] & 0x80000000))
        return FALSE;

    __cpuid(CpuInfo, 0x40000000);
    if ((ULONG)CpuInfo[0] < 0x40000003)
        return FALSE;

    __cpuid(CpuInfo, 0x40000001);
    if ((ULONG)CpuInfo[0] != HV_CPUID_INTERFACE_HV1)
        return FALSE;

    __cpuid(CpuInfo, 0x40000003);
    if (!(CpuInfo[0] & HV_ACCESS_FREQUENCY_MSRS) || !(CpuInfo[3] & HV_FREQUENCY_MSRS_AVAILABLE))
        return FALSE;

    *Frequency = __readmsr(Msr);
    return *Frequency != 0;
}

static
ULONG
HalpReadPmTimerCounter(PVOID Context)
{
    return READ_PORT_ULONG((PULONG)Context);
}

static
ULONG
HalpReadHpetCounter(PVOID Context)
{
    return READ_REGISTER_ULONG((PULONG)((PUCHAR)Context + HPET_MAIN_COUNTER));
}

static
BOOLEAN
HalpCalibrateTscWithCounter(
    _In_ PHALP_READ_COUNTER ReadCounter,
    _In_ PVOID Context,
    _In_ ULONG CounterFrequency,
    _In_ ULONG Mask,
    _Out_ PULONG64 Frequency)
{
    ULONG Start, Elapsed, Poll, Sample, Attempt;
    ULONG64 StartTsc, DeltaTsc, Samples[3], Swap;

    ASSERT(CounterFrequency != 0);
    ASSERT(Mask != 0);

    Sample = 0;
    for (Attempt = 0; Attempt < 9 && Sample < RTL_NUMBER_OF(Samples); ++Attempt)
    {
        Start = ReadCounter(Context) & Mask;
        StartTsc = HalpReadOrderedTsc();

        /* Read the counter itself, not the number of delivered interrupts.
         * A bounded poll also handles absent or stopped firmware timers. */
        for (Poll = 0; Poll < PM_CALIBRATION_MAX_POLLS; ++Poll)
        {
            Elapsed = (ReadCounter(Context) - Start) & Mask;
            if (Elapsed >= CounterFrequency / 20)
                break;
        }
        DeltaTsc = HalpReadOrderedTsc() - StartTsc;

        /* Reject backwards/glitching timers and heavily interrupted samples.
         * The mask above handles either 24-bit or 32-bit counter wraparound. */
        /* Fast port emulation can exhaust the polling budget before 50 ms.
         * A shorter, sufficiently long interval is still valid: the divisor
         * is the measured counter delta, not the requested duration or poll count. */
        if (Elapsed < CounterFrequency / 100)
            return FALSE;

        if (Elapsed > CounterFrequency / 5 ||
            !DeltaTsc || DeltaTsc > MAXULONGLONG / CounterFrequency)
        {
            continue;
        }

        Samples[Sample] = DeltaTsc * CounterFrequency / Elapsed;
        if (Samples[Sample])
            ++Sample;
    }

    if (Sample != RTL_NUMBER_OF(Samples))
        return FALSE;

    /* Use the median so a single SMI or VM descheduling at an endpoint does
     * not determine the frequency used by every subsequent QPC call. */
    for (Sample = 0; Sample < 2; ++Sample)
    {
        for (Poll = Sample + 1; Poll < 3; ++Poll)
        {
            if (Samples[Poll] < Samples[Sample])
            {
                Swap = Samples[Sample];
                Samples[Sample] = Samples[Poll];
                Samples[Poll] = Swap;
            }
        }
    }
    *Frequency = Samples[1];
    return TRUE;
}

static
BOOLEAN
HalpCalibrateTscWithPmTimer(OUT PULONG64 Frequency)
{
    ULONG Port, Mask;

    if (!HalpGetPmTimer(&Port, &Mask))
        return FALSE;

    return HalpCalibrateTscWithCounter(HalpReadPmTimerCounter, (PVOID)(ULONG_PTR)Port,
                                       PM_TIMER_FREQUENCY, Mask, Frequency);
}

static
BOOLEAN
HalpCalibrateTscWithHpet(OUT PULONG64 Frequency)
{
    PHARDWARE_PTE PointerPte;
    PUCHAR Registers;
    ULONG64 Capabilities, Configuration;
    ULONG Period;
    BOOLEAN Calibrated = FALSE;

    if (HalpHpetPhysicalAddress.QuadPart == 0)
        return FALSE;

    Registers = HalpMapPhysicalMemory64(HalpHpetPhysicalAddress, 1);
    if (Registers == NULL)
        return FALSE;

    PointerPte = HalAddressToPte(Registers);
    PointerPte->CacheDisable = 1;
    PointerPte->WriteThrough = 1;
    HalpFlushTLB();

    Capabilities = READ_REGISTER_ULONG((PULONG)(Registers + HPET_GENERAL_CAPABILITIES)) |
                   ((ULONG64)READ_REGISTER_ULONG((PULONG)(Registers + HPET_GENERAL_CAPABILITIES + 4)) << 32);
    Period = (ULONG)(Capabilities >> 32);
    if (Period >= HPET_MIN_PERIOD_FS && Period <= HPET_MAX_PERIOD_FS)
    {
        /* Leave the counter in the state the firmware left it in */
        Configuration = READ_REGISTER_ULONG((PULONG)(Registers + HPET_GENERAL_CONFIGURATION));
        if (!(Configuration & HPET_ENABLE_CNF))
            WRITE_REGISTER_ULONG((PULONG)(Registers + HPET_GENERAL_CONFIGURATION), (ULONG)(Configuration | HPET_ENABLE_CNF));

        Calibrated = HalpCalibrateTscWithCounter(HalpReadHpetCounter, Registers,
                                                 (ULONG)(1000000000000000ULL / Period), MAXULONG, Frequency);

        if (!(Configuration & HPET_ENABLE_CNF))
            WRITE_REGISTER_ULONG((PULONG)(Registers + HPET_GENERAL_CONFIGURATION), (ULONG)Configuration);
    }

    HalpUnmapVirtualAddress(Registers, 1);
    return Calibrated;
}

static
ULONG64
DoLinearRegression(
    ULONG XMax,
    ULONG64 *ArrayY)
{
    ULONG X, SumXX;
    ULONG64 SumXY;

    /* Calculate the sum of the squares of X */
    SumXX = (XMax * (XMax + 1) * (2*XMax + 1)) / 6;

    /* Calculate the sum of the differences to the first value
       weighted by x */
    for (SumXY = 0, X = 1; X <= XMax; X++)
    {
         SumXY += X * (ArrayY[X] - ArrayY[0]);
    }

    /* Account for sample frequency */
    SumXY *= SAMPLE_FREQUENCY;

    /* Return the quotient of the sums */
    return (SumXY + (SumXX/2)) / SumXX;
}

VOID
NTAPI
HalpInitializeTsc(VOID)
{
    ULONG_PTR Flags;
    PVOID PreviousHandler;
    UCHAR RegisterA, RegisterB;
    ULONG64 Frequency, StartTsc;

    /* Check if the CPU supports RDTSC */
    if (!(KeGetCurrentPrcb()->FeatureBits & KF_RDTSC))
    {
        KeBugCheck(HAL_INITIALIZATION_FAILED);
    }

    if (HalpReadHypervisorFrequency(HV_X64_MSR_TSC_FREQUENCY, &Frequency))
    {
        HalpCpuClockFrequency.QuadPart = Frequency;
        DPRINT1("TSC frequency from the hypervisor: %I64u Hz\n", Frequency);
        return;
    }

     /* Save flags and disable interrupts */
    Flags = __readeflags();
    _disable();

    if (HalpCalibrateTscWithPmTimer(&Frequency))
    {
        HalpCpuClockFrequency.QuadPart = Frequency;
        __writeeflags(Flags);
        return;
    }

    if (HalpCalibrateTscWithHpet(&Frequency))
    {
        HalpCpuClockFrequency.QuadPart = Frequency;
        DPRINT1("TSC frequency from the HPET: %I64u Hz\n", Frequency);
        __writeeflags(Flags);
        return;
    }

    if (!HalpIsCmosRtcPresent())
    {
        /* FIXME: no timer is left to measure the TSC against; the stall count default stands */
        DPRINT1("TSC not calibrated: no PM timer, HPET or CMOS RTC, using %I64u Hz\n",
                HalpCpuClockFrequency.QuadPart);
        __writeeflags(Flags);
        return;
    }

    TscCalibrationPhase = 0;

    /* Enable the periodic interrupt in the CMOS */
    RegisterB = HalpReadCmos(RTC_REGISTER_B);
    HalpWriteCmos(RTC_REGISTER_B, RegisterB | RTC_REG_B_PI);

    /* Modify register A to RTC_MODE to get SAMPLE_FREQUENCY */
    RegisterA = HalpReadCmos(RTC_REGISTER_A);
    HalpWriteCmos(RTC_REGISTER_A, (RegisterA & 0xF0) | RTC_MODE);

    /* Save old IDT entry */
    PreviousHandler = KeQueryInterruptHandler(APIC_CLOCK_VECTOR);

    /* Set the calibration ISR */
    KeRegisterInterruptHandler(APIC_CLOCK_VECTOR, TscCalibrationISR);

    /* Enable the timer interrupt */
    HalEnableSystemInterrupt(APIC_CLOCK_VECTOR, CLOCK_LEVEL, Latched);

    /* Read register C, so that the next interrupt can happen */
    HalpReadCmos(RTC_REGISTER_C);

    /* Wait for completion */
    StartTsc = __rdtsc();
    _enable();
    while (TscCalibrationPhase < NUM_SAMPLES && __rdtsc() - StartTsc < RTC_CALIBRATION_MAX_TSC_TICKS)
        _ReadWriteBarrier();
    _disable();

    /* Disable the periodic interrupt in the CMOS */
    HalpWriteCmos(RTC_REGISTER_B, RegisterB & ~RTC_REG_B_PI);
    HalpWriteCmos(RTC_REGISTER_A, RegisterA);

    /* Disable the timer interrupt */
    HalDisableSystemInterrupt(APIC_CLOCK_VECTOR, CLOCK_LEVEL);

    /* Restore the previous handler */
    KeRegisterInterruptHandler(APIC_CLOCK_VECTOR, PreviousHandler);

    if (TscCalibrationPhase < NUM_SAMPLES)
    {
        /* FIXME: the RTC never interrupted; the stall count default stands */
        DPRINT1("TSC not calibrated: the CMOS RTC gave %u of %u interrupts, using %I64u Hz\n",
                TscCalibrationPhase, NUM_SAMPLES, HalpCpuClockFrequency.QuadPart);
        __writeeflags(Flags);
        return;
    }

    /* Calculate an average, using simplified linear regression */
    HalpCpuClockFrequency.QuadPart = DoLinearRegression(NUM_SAMPLES - 1,
                                                        TscCalibrationArray);

    /* Restore flags */
    __writeeflags(Flags);

}

CODE_SEG("INIT")
VOID
NTAPI
HalpCalibrateStallExecution(VOID)
{
    // Timer interrupt is now active

    HalpInitializeTsc();

    HalpStallScaleFactor = (ULONG)(HalpCpuClockFrequency.QuadPart / 1000000);
    KeGetPcr()->StallScaleFactor = HalpStallScaleFactor;
}

/* PUBLIC FUNCTIONS ***********************************************************/

LARGE_INTEGER
NTAPI
KeQueryPerformanceCounter(
    OUT PLARGE_INTEGER PerformanceFrequency OPTIONAL)
{
    LARGE_INTEGER Result;
    ULONG64 Tsc, Seconds, Remainder, Frequency;

    /* Make sure it's calibrated */
    ASSERT(HalpCpuClockFrequency.QuadPart != 0);

    /* Does the caller want the frequency? */
    if (PerformanceFrequency)
    {
        /* Return tsc frequency */
        PerformanceFrequency->QuadPart = HALP_PERFORMANCE_FREQUENCY;
    }

    /* Return the current value */
    Frequency = HalpCpuClockFrequency.QuadPart;
    Tsc = __rdtsc();
    Seconds = Tsc / Frequency;
    Remainder = Tsc % Frequency;
    Result.QuadPart = Seconds * HALP_PERFORMANCE_FREQUENCY + (Remainder * HALP_PERFORMANCE_FREQUENCY) / Frequency;
    return Result;
}

VOID
NTAPI
KeStallExecutionProcessor(ULONG MicroSeconds)
{
    ULONG64 StartTime, EndTime;

    /* Get the initial time */
    StartTime = __rdtsc();

    /* Calculate the ending time */
    EndTime = HalpComputeStallEndTime(StartTime,
                                      KeGetPcr()->StallScaleFactor,
                                      MicroSeconds);

    /* Loop until time is elapsed */
    while (__rdtsc() < EndTime);
}

VOID
NTAPI
HalCalibratePerformanceCounter(
    IN volatile PLONG Count,
    IN ULONGLONG NewCount)
{
    UNIMPLEMENTED;
    ASSERT(FALSE);
}

