/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that the ARMv7 ksecdd entropy counter reads CNTVCT only on processors with the generic timer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
typedef uint32_t ULONG;
typedef uint64_t ULONG64;
typedef int64_t LONGLONG;
typedef void VOID;
typedef ULONG KSEC_MACHINE_SPECIFIC_COUNTERS, *PKSEC_MACHINE_SPECIFIC_COUNTERS;
typedef union { struct { ULONG LowPart; int32_t HighPart; }; LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
#define NTAPI
#define _Out_
#define _M_ARM 1
/* ID_PFR1 is CP15 c0, c1, 1 (op1 0); its bits 19:16 report the Generic Timer Extension (ARM ARM B4.1.94). */
static ULONG IdPfr1;
static unsigned CntvctReads, UndefinedInstructions, PerformanceCounterReads;
static ULONG64 Cntvct;
static LONGLONG PerformanceCounter;
static unsigned long long Mrc(unsigned Op1, unsigned CRn, unsigned CRm, unsigned Op2)
{
    assert(Op1 == 0 && CRn == 0 && CRm == 1 && Op2 == 1);
    return IdPfr1;
}
#define ARM64_AARCH32_MRC(Op1, CRn, CRm, Op2) Mrc(Op1, CRn, CRm, Op2)
static ULONG64 ReadTimeStampCounter(VOID)
{
    ++CntvctReads;
    if (((IdPfr1 >> 16) & 0xF) == 0)
        ++UndefinedInstructions;
    return Cntvct;
}
static LARGE_INTEGER KeQueryPerformanceCounter(PLARGE_INTEGER Frequency)
{
    LARGE_INTEGER Value;
    assert(Frequency == NULL);
    ++PerformanceCounterReads;
    Value.QuadPart = PerformanceCounter;
    return Value;
}
#include "arm_machine_counter.h"
static void Reset(ULONG Pfr1)
{
    IdPfr1 = Pfr1;
    CntvctReads = UndefinedInstructions = PerformanceCounterReads = 0;
    Cntvct = 0x1122334455667788ULL;
    PerformanceCounter = 0x0000000A99AABBCCLL;
}

int main(void)
{
    KSEC_MACHINE_SPECIFIC_COUNTERS Counters;

    /* Surface RT (Tegra 3, Cortex-A9): ID_PFR1 0x00000011, no generic timer. CNTVCT is undefined there. */
    Reset(0x00000011);
    Counters = 0;
    KsecReadMachineSpecificCounters(&Counters);
    assert(UndefinedInstructions == 0);
    assert(CntvctReads == 0);
    assert(PerformanceCounterReads == 1);
    assert(Counters == 0x99AABBCC);

    /* Cortex-A15: ID_PFR1 0x00011131, generic timer present. The counter comes from CNTVCT. */
    Reset(0x00011131);
    Counters = 0;
    KsecReadMachineSpecificCounters(&Counters);
    assert(UndefinedInstructions == 0);
    assert(CntvctReads == 1);
    assert(PerformanceCounterReads == 0);
    assert(Counters == 0x55667788);
    return 0;
}
