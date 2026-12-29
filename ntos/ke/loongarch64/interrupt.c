/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 boot processor exceptions and interrupt time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include "boot/clock.h"

#define LA64_CRMD_IE (1U << 2)
#define LA64_TIMER_IRQ (1U << 11)
#define KI_LA_TEXT(Value) #Value
#define KI_LA_VALUE(Value) KI_LA_TEXT(Value)
#define LA64_TCFG_ENABLE 1

C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, InterruptTime) == 8);
C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, SystemTime) == 0x14);

__attribute__((used)) volatile ULONG64 KiBootTimerInterrupts;
static ULONG64 KiCounterStart;
static ULONG64 KiCounterSync;
static ULONG64 KiCounterUpdate;
static ULONG64 KiClockMode;
static ULONG64 KiTimerPeriod;
static ULONG KiTimeIncrement;
static LARGE_INTEGER KiInitialTime;

#if DBG
static BOOLEAN KiBootExceptionActive;

VOID
FASTCALL
CHECK_PAGED_CODE_RTL(char *File, int Line)
{
    if (KiBootExceptionActive || KeGetCurrentIrql() > APC_LEVEL)
    {
        DbgPrint("LA64 ERROR pageable RTL in exception at %s(%d)\r\n", File, Line);
        ASSERT(!KiBootExceptionActive);
        ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    }
}
#endif

__attribute__((used, noreturn))
VOID
KiBootException(ULONG64 Status, ULONG64 Pc, ULONG64 Address)
{
#if DBG
    KiBootExceptionActive = TRUE;
#endif
    DbgPrint("LA64 ERROR exception ESTAT=%I64x ERA=%I64x BADV=%I64x\r\n", Status, Pc, Address);
    for (;;)
        __asm__ volatile ("idle 0" ::: "memory");
}

__attribute__((naked, aligned(PAGE_SIZE)))
VOID
KiBootVector(VOID)
{
    __asm__ volatile (
        "csrwr $r21, " KI_LA_VALUE(LA64_CSR_PCR) "\n"
        "st.d $t0, $r21, " KI_LA_VALUE(LA64_KPCR_TRAP_SCRATCH) "\n"
        "st.d $t1, $r21, " KI_LA_VALUE(LA64_KPCR_TRAP_SCRATCH + 8) "\n"
        "move $t0, $r21\n"
        "csrwr $t0, " KI_LA_VALUE(LA64_CSR_PCR) "\n"
        "st.d $t0, $r21, " KI_LA_VALUE(LA64_KPCR_TRAP_SCRATCH + 16) "\n"
        "csrrd $t0, 0x5\n"
        "bstrpick.d $t1, $t0, 21, 16\n"
        "bnez $t1, 1f\n"
        "andi $t1, $t0, 0x800\n"
        "beqz $t1, 1f\n"
        "addi.d $t0, $zero, 1\n"
        "csrwr $t0, 0x44\n"
        "la.local $t0, KiBootTimerInterrupts\n"
        "addi.d $t1, $zero, 1\n"
        "amadd_db.d $zero, $t1, $t0\n"
        "csrrd $t1, 0x1\n"
        "andi $t1, $t1, 3\n"
        "ld.d $t0, $r21, " KI_LA_VALUE(LA64_KPCR_TRAP_SCRATCH) "\n"
        "beqz $t1, 2f\n"
        "ld.d $t1, $r21, " KI_LA_VALUE(LA64_KPCR_TRAP_SCRATCH + 8) "\n"
        "ld.d $r21, $r21, " KI_LA_VALUE(LA64_KPCR_TRAP_SCRATCH + 16) "\n"
        "ertn\n"
        "2:\n"
        "ld.d $t1, $r21, " KI_LA_VALUE(LA64_KPCR_TRAP_SCRATCH + 8) "\n"
        "ertn\n"
        "1:\n"
        "move $a0, $t0\n"
        "csrrd $a1, 0x6\n"
        "csrrd $a2, 0x7\n"
        "b KiBootException");
}

static VOID
KiSetBootInterrupts(BOOLEAN Enable)
{
    ULONG_PTR Mode = Enable ? LA64_CRMD_IE : 0;

    __asm__ volatile ("csrxchg %0, %1, 0x0" : "+&r"(Mode) : "r"(LA64_CRMD_IE) : "memory");
}

BOOLEAN
KiInitializeBootClock(VOID)
{
    ULONG_PTR Value;
    ULONG64 Previous, Current;
    ULONG Attempt, TimerBits;
    LARGE_INTEGER Frequency;

    KiCounterStart = KeQueryPerformanceCounter(&Frequency).QuadPart;
    __asm__ volatile ("csrrd %0, 0x0" : "=r"(Value));
    ASSERT(!(Value & LA64_CRMD_IE));
    __asm__ volatile ("csrrd %0, 0x21" : "=r"(Value));
    TimerBits = ((Value >> 4) & 255) + 1;
    if ((Value & 15) < 2 || TimerBits > 64 || Frequency.QuadPart <= 0 ||
        !KiLaClockPeriod(Frequency.QuadPart, &KiTimerPeriod, &KiTimeIncrement) ||
        (TimerBits < 64 && KiTimerPeriod >> TimerBits))
        return FALSE;

    Value = 0;
    __asm__ volatile ("csrwr %0, 0x41" : "+r"(Value) : : "memory");
    Value = 1;
    __asm__ volatile ("csrwr %0, 0x44" : "+r"(Value) : : "memory");
    Value = (ULONG_PTR)KiBootVector;
    ASSERT(!(Value & (PAGE_SIZE - 1)));
    __asm__ volatile ("csrwr %0, 0xC" : "+r"(Value) : : "memory");
    __asm__ volatile ("csrrd %0, 0xC" : "=r"(Value));
    if (Value != (ULONG_PTR)KiBootVector)
        return FALSE;

    Value = LA64_TIMER_IRQ;
    __asm__ volatile ("csrwr %0, 0x4" : "+r"(Value) : : "memory");
    Previous = ReadULong64Acquire(&KiBootTimerInterrupts);
    ASSERT(Previous == 0);
    for (Attempt = 0; Attempt < 2; ++Attempt)
    {
        Value = LA64_TCFG_QUANTUM | LA64_TCFG_ENABLE;
        __asm__ volatile ("csrwr %0, 0x41" : "+r"(Value) : : "memory");
        KiSetBootInterrupts(TRUE);
        do
        {
            Current = ReadULong64Acquire(&KiBootTimerInterrupts);
        } while (Current == Previous);
        KiSetBootInterrupts(FALSE);

        __asm__ volatile ("csrrd %0, 0x5" : "=r"(Value));
        if (Current != Previous + 1 || (Value & LA64_TIMER_IRQ))
            return FALSE;
        Previous = Current;
    }

    DbgPrint("LA64 timer vector=0x%016I64X interrupts=0x%016I64X period=0x%016I64X\r\n",
             (ULONG64)KiBootVector,
             Current,
             KiTimerPeriod);
    return TRUE;
}

ULONG
NTAPI
KeQueryTimeIncrement(VOID)
{
    ASSERT(KiTimeIncrement != 0);
    return KiTimeIncrement;
}

static VOID
KiPublishBootTime(volatile KSYSTEM_TIME *Target, LARGE_INTEGER Value)
{
    Target->High2Time = Value.HighPart;
    KeMemoryBarrier();
    Target->LowPart = Value.LowPart;
    KeMemoryBarrier();
    Target->High1Time = Value.HighPart;
    KeMemoryBarrier();
}

static LARGE_INTEGER
KiReadBootTime(const volatile KSYSTEM_TIME *Source)
{
    LARGE_INTEGER Value;

    do
    {
        Value.HighPart = Source->High1Time;
        KeMemoryBarrier();
        Value.LowPart = Source->LowPart;
        KeMemoryBarrier();
    } while (Value.HighPart != Source->High2Time);
    return Value;
}

ULONGLONG
NTAPI
KeQueryInterruptTime(VOID)
{
    return KiReadBootTime(&SharedUserData->InterruptTime).QuadPart;
}

VOID
NTAPI
KeQuerySystemTime(PLARGE_INTEGER CurrentTime)
{
    ASSERT(CurrentTime != NULL);
    *CurrentTime = KiReadBootTime(&SharedUserData->SystemTime);
}

VOID
KiSetBootTime(LARGE_INTEGER Time)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Time.QuadPart > 0);
    ASSERT(KiCounterSync == 0);
    KiCounterSync = KeQueryPerformanceCounter(NULL).QuadPart;
    ASSERT(KiCounterSync >= KiCounterStart);
    KiInitialTime = Time;
    KiPublishBootTime(&MmWriteableSharedUserData->SystemTime, Time);
}

VOID
KiArmBootClock(VOID)
{
    ULONG64 Value = KiTimerPeriod | LA64_TCFG_ENABLE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KiCounterSync != 0);
    ASSERT(KiTimerPeriod >= LA64_TCFG_QUANTUM);
    ASSERT(!(KiTimerPeriod % LA64_TCFG_QUANTUM));
    __asm__ volatile ("csrwr %0, 0x41" : "+r"(Value) : : "memory");
    do
    {
        __asm__ volatile ("idle 0\n\tcsrrd %0, 0x5" : "=r"(Value) : : "memory");
    } while (!(Value & LA64_TIMER_IRQ));
}

BOOLEAN
KiDispatchBootClock(VOID)
{
    ULONG64 Status, Mode, Now, Frequency, Elapsed, Delta;
    LARGE_INTEGER Time;

    __asm__ volatile ("csrrd %0, 0x5" : "=r"(Status));
    if (!(Status & LA64_TIMER_IRQ))
        return FALSE;

    Status = 1;
    __asm__ volatile ("csrwr %0, 0x44" : "+r"(Status) : : "memory");
    __asm__ volatile ("csrrd %0, 0x1" : "=r"(Mode));
    ASSERT((Mode & 7) == 7);
    ASSERT(KeGetCurrentProcessorNumber() == 0);
    Now = KeQueryPerformanceCounter(NULL).QuadPart;
    Frequency = SharedUserData->QpcFrequency;
    if (Now < KiCounterSync || Now < KiCounterUpdate ||
        !KiLaElapsedTime(Now - KiCounterStart, Frequency, &Elapsed) ||
        !KiLaElapsedTime(Now - KiCounterSync, Frequency, &Delta) ||
        Delta > (ULONG64)(MAXLONGLONG - KiInitialTime.QuadPart))
    {
        return FALSE;
    }

    Time.QuadPart = Elapsed;
    KiPublishBootTime(&MmWriteableSharedUserData->InterruptTime, Time);
    Time.QuadPart = KiInitialTime.QuadPart + Delta;
    KiPublishBootTime(&MmWriteableSharedUserData->SystemTime, Time);
    KiClockMode = Mode & 7;
    KiCounterUpdate = Now;
    InterlockedIncrement64((volatile LONG64 *)&KiBootTimerInterrupts);
    return TRUE;
}

BOOLEAN
KiCheckBootClock(VOID)
{
    LARGE_INTEGER Time;
    ULONG64 Interrupt = KeQueryInterruptTime();

    KeQuerySystemTime(&Time);
    if (ReadULong64Acquire(&KiBootTimerInterrupts) != 3 || !Interrupt || Time.QuadPart <= KiInitialTime.QuadPart)
        return FALSE;

    DbgPrint("LA64 user timer mode=0x%016I64X start=0x%016I64X sync=0x%016I64X current=0x%016I64X elapsed=0x%016I64X updated=0x%016I64X\r\n",
             KiClockMode,
             KiCounterStart,
             KiCounterSync,
             KiCounterUpdate,
             Interrupt,
             Time.QuadPart);
    return TRUE;
}
