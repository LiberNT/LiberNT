/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that the ARMv7 ksecdd entropy counter reads CNTVCT only on processors with the generic timer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <ndk/exfuncs.h>
#include <ndk/ketypes.h>
#include <pseh/pseh2.h>
#include <ntstrsafe.h>
#include <tomcrypt.h>
#include <libernt/arm64/sysreg.h>

/* ID_PFR1 is CP15 c0, c1, 1 (op1 0); its bits 19:16 report the Generic Timer Extension (ARM ARM B4.1.94). */
static ULONG IdPfr1;
static unsigned CntvctReads, UndefinedInstructions, PerformanceCounterReads;
static ULONG64 Cntvct;
static LONGLONG PerformanceCounter;
static ULONG Mrc(unsigned Op1, unsigned CRn, unsigned CRm, unsigned Op2);
static ULONG64 ReadCounter(VOID);
#define _M_ARM 1
#undef ReadTimeStampCounter
#undef ARM64_AARCH32_MRC
#define ReadTimeStampCounter() ReadCounter()
#define ARM64_AARCH32_MRC(Op1, CRn, CRm, Op2) Mrc(Op1, CRn, CRm, Op2)
#include "drivers/crypto/ksecdd/random.c"
#include <hostrt.h>

static ULONG Mrc(unsigned Op1, unsigned CRn, unsigned CRm, unsigned Op2)
{
    HOST_CHECK(Op1 == 0 && CRn == 0 && CRm == 1 && Op2 == 1);
    return IdPfr1;
}

static ULONG64 ReadCounter(VOID)
{
    ++CntvctReads;
    if (((IdPfr1 >> 16) & 0xF) == 0)
        ++UndefinedInstructions;
    return Cntvct;
}

LARGE_INTEGER KeQueryPerformanceCounter(PLARGE_INTEGER Frequency)
{
    LARGE_INTEGER Value;

    HOST_CHECK(Frequency == NULL);
    ++PerformanceCounterReads;
    Value.QuadPart = PerformanceCounter;
    return Value;
}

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
    HOST_CHECK(UndefinedInstructions == 0);
    HOST_CHECK(CntvctReads == 0);
    HOST_CHECK(PerformanceCounterReads == 1);
    HOST_CHECK(Counters == 0x99AABBCC);

    /* Cortex-A15: ID_PFR1 0x00011131, generic timer present. The counter comes from CNTVCT. */
    Reset(0x00011131);
    Counters = 0;
    KsecReadMachineSpecificCounters(&Counters);
    HOST_CHECK(UndefinedInstructions == 0);
    HOST_CHECK(CntvctReads == 1);
    HOST_CHECK(PerformanceCounterReads == 0);
    HOST_CHECK(Counters == 0x55667788);

    /* Only bits 19:16 decide, whatever the neighbouring fields report. */
    Reset(0xFFF0FFFF);
    KsecReadMachineSpecificCounters(&Counters);
    HOST_CHECK(CntvctReads == 0 && PerformanceCounterReads == 1);
    Reset(0x00010000);
    KsecReadMachineSpecificCounters(&Counters);
    HOST_CHECK(CntvctReads == 1 && PerformanceCounterReads == 0);
    return HOST_CHECK_DONE();
}
