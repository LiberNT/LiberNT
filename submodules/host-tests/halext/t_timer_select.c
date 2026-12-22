/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin how the ARM HAL picks its system timer: a registered one, else the generic timer, else a named bugcheck
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONG64;
typedef uintptr_t ULONG_PTR;
typedef int32_t NTSTATUS;
typedef unsigned char BOOLEAN;
typedef void VOID, *PVOID;
typedef const char *PCSTR;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _Out_
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_TOO_LATE ((NTSTATUS)0xC0000189)
#define HAL_INITIALIZATION_FAILED 0x5C
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define ASSERT assert
#define DPRINT1(...) ((void)0)
static unsigned Cp15c14, IdReads;
static int HasGenericTimer;
#define CNTFRQ_EL0 1
#define CNTVCT_EL0 2
#define CNTV_CTL_EL0 3
#define CNTV_CVAL_EL0 4
static ULONG64 SysReg[5];
#define ARM64_READ_SYSREG(r) (++Cp15c14, SysReg[r])
#define ARM64_WRITE_SYSREG(r, v) (++Cp15c14, SysReg[r] = (v))
#define ARM64_ISB() ((void)0)
#define HalpArchHasGenericTimer() (++IdReads, HasGenericTimer)
static jmp_buf BugCheckJump;
static ULONG BugCheckCode, BugCheckParameter1;
static void KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    BugCheckCode = Code;
    BugCheckParameter1 = (ULONG)P1;
    longjmp(BugCheckJump, 1);
}
static PVOID ReadPointerAcquire(PVOID volatile *Source) { return *Source; }
static PVOID InterlockedCompareExchangePointer(PVOID volatile *Target, PVOID Exchange, PVOID Comparand)
{
    PVOID Previous = *Target;
    if (Previous == Comparand)
        *Target = Exchange;
    return Previous;
}

#include "timer_select.h"
#include "timer_select_code.h"
static ULONG64 Frequency(VOID) { return 1000000; }
static ULONG64 Counter(VOID) { return 42; }
static BOOLEAN Start(ULONG Number, PULONG Vector) { *Vector = 32 + Number; return TRUE; }
static VOID Deadline(ULONG64 Value) { }
static BOOLEAN Acknowledge(VOID) { return TRUE; }
static int Mapped;
static BOOLEAN Map(VOID) { ++Mapped; return TRUE; }
static const HAL_ARM64_TIMER Board = { "board", Frequency, Counter, Start, Deadline, Acknowledge, Map };
static const HAL_ARM64_TIMER Other = { "other", Frequency, Counter, Start, Deadline, Acknowledge, NULL };
static const HAL_ARM64_TIMER Incomplete = { "incomplete", Frequency, NULL, Start, Deadline, Acknowledge, NULL };

static void Reset(int Generic)
{
    HalpArm64Timer = NULL;
    HasGenericTimer = Generic;
    Cp15c14 = IdReads = 0;
    BugCheckCode = BugCheckParameter1 = 0;
    Mapped = 0;
}

int main(void)
{
    const HAL_ARM64_TIMER *Timer;
    ULONG Vector;

    /* No generic timer and nothing registered: a named bugcheck, and CP15 c14 is never touched. */
    Reset(0);
    if (!setjmp(BugCheckJump))
    {
        HalArm64GetTimer();
        assert(!"no bugcheck");
    }
    assert(BugCheckCode == HAL_INITIALIZATION_FAILED && BugCheckParameter1 == HAL_ARM64_BUGCHECK_NO_TIMER);
    assert(Cp15c14 == 0 && HalpArm64Timer == NULL);
    assert(HalpArm64TimerPhase1MapRuntimeMmio() && Cp15c14 == 0);

    /* A registered timer serves every request, without consulting ID_PFR1 or CP15 c14. */
    Reset(0);
    assert(HalpArm64RegisterTimer(&Board) == STATUS_SUCCESS);
    Timer = HalArm64GetTimer();
    assert(Timer == &Board && Timer->ReadCounter() == 42 && Timer->QueryFrequency() == 1000000);
    assert(Timer->StartClock(2, &Vector) && Vector == 34);
    assert(IdReads == 0 && Cp15c14 == 0);
    assert(HalpArm64TimerPhase1MapRuntimeMmio() && Mapped == 1);
    assert(HalpArm64RegisterTimer(&Other) == STATUS_TOO_LATE && HalArm64GetTimer() == &Board);

    /* Incomplete timers are refused and leave the choice open. */
    Reset(0);
    assert(HalpArm64RegisterTimer(&Incomplete) == STATUS_INVALID_PARAMETER);
    assert(HalpArm64RegisterTimer(NULL) == STATUS_INVALID_PARAMETER);
    assert(HalpArm64Timer == NULL);

    /* With the generic timer present, the first request hands it out for good: a later registration is too late. */
    Reset(1);
    SysReg[CNTFRQ_EL0] = 62500000;
    SysReg[CNTVCT_EL0] = 1234;
    Timer = HalArm64GetTimer();
    assert(Timer != &Board && Timer->QueryFrequency() == 62500000 && Timer->ReadCounter() == 1234);
    assert(Timer->StartClock(1, &Vector) && Vector == 27);
    Timer->SetClockDeadline(5000);
    assert(SysReg[CNTV_CVAL_EL0] == 5000 && SysReg[CNTV_CTL_EL0] == 1 && !Timer->AcknowledgeClock());
    SysReg[CNTV_CTL_EL0] |= 4;
    assert(Timer->AcknowledgeClock());
    assert(HalpArm64RegisterTimer(&Board) == STATUS_TOO_LATE && HalArm64GetTimer() == Timer);
    assert(HalpArm64TimerPhase1MapRuntimeMmio() && Mapped == 0);
    return 0;
}
