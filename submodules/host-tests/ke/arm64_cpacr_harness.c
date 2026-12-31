/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies that every ARM64 way into EL1 enables base FP/SIMD in the real CPACR_EL1 and keeps SVE and SME trapped
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>

#define HCR_RW 0x80000000ULL
#define HCR_E2H (1ULL << 34)
#define FPEN (3ULL << 20)
#define ZEN (3ULL << 16)
#define SMEN (3ULL << 24)
#define SCTLR_OFF 0x30D00800ULL
#define SCTLR_ALIGN 2ULL

typedef struct {
    void (*Routine)(void);
    uint64_t El, HcrEl2, CpacrEl1, CptrEl2, SctlrEl1;
    uint64_t CpacrOut, CptrOut, ElOut, Vector, Sp, Arg0;
} SCENARIO;

enum { ApSctlr, ApVbar, ApEntry, ApStack, ApArg0, ApSync, ApCpacr, ApProgress };

void Run(SCENARIO *Scenario);
int Semihost(int Operation, const void *Argument);
void Returned(void);
void Arm64EnsureEl1EntryState(void);
void Arm64DropToEl1KeepState(void);
void LoaderCommon(void);
void HalpArm64ApTrampolineEntry(void);
void ApVhe(void);
extern uint64_t *ApDataPhys, ApOffsets[];

static uint64_t ApData[32] __attribute__((aligned(64)));
static uint64_t ApStackArea[64] __attribute__((aligned(16)));
static uint32_t ApSyncFlag;
static int Failed;

static void Check(int Passed, const char *Case, const char *What)
{
    if (Passed)
        return;
    Semihost(0x04, Case);
    Semihost(0x04, What);
    Failed = 1;
}

static void CheckFpSimd(const char *Case, const SCENARIO *Scenario, uint64_t Before)
{
    Check(Scenario->ElOut >> 2 == 1, Case, ": did not reach EL1\n");
    Check((Scenario->CpacrOut & FPEN) == FPEN, Case, ": FP/SIMD traps at EL1\n");
    Check(!(Scenario->CpacrOut & (ZEN | SMEN)), Case, ": SVE or SME does not trap at EL1\n");
    Check((Scenario->CpacrOut & ~(FPEN | ZEN | SMEN)) == (Before & ~(FPEN | ZEN | SMEN)), Case, ": another CPACR_EL1 bit changed\n");
    Check(Scenario->CptrOut == (Scenario->HcrEl2 & HCR_E2H && Scenario->El == 2 && Scenario->Routine == LoaderCommon ? FPEN : 0),
          Case, ": CPTR_EL2 traps FP/SIMD to EL2 or has the bits of CPACR_EL1\n");
}

static void Loader(const char *Case, void (*Routine)(void), uint64_t El, uint64_t Hcr)
{
    static const uint64_t Values[] = { 0, ZEN | SMEN, (1ULL << 28) | (1ULL << 16) | (1ULL << 24) };
    unsigned i;

    for (i = 0; i < sizeof(Values) / sizeof(Values[0]); i++)
    {
        int Snapshot = Routine == Arm64EnsureEl1EntryState && (Hcr & HCR_E2H);
        SCENARIO Scenario = { Routine, El, Hcr, Snapshot ? 0 : Values[i], Snapshot ? Values[i] : 0, SCTLR_OFF };

        Run(&Scenario);
        Check(!Scenario.Vector, Case, ": took an exception\n");
        CheckFpSimd(Case, &Scenario, Values[i]);
    }
}

static uint64_t *ApField(int Field)
{
    return (uint64_t *)((char *)ApData + ApOffsets[Field]);
}

static void Ap(const char *Case, void (*Routine)(void), uint64_t El, uint64_t Hcr)
{
    SCENARIO Early = { Routine, El, Hcr, ZEN | SMEN, 0, SCTLR_OFF | SCTLR_ALIGN };
    SCENARIO Whole = { Routine, El, Hcr, 0, 0, SCTLR_OFF };

    /* The first store through a misaligned data pointer stops the processor right after its own CPACR_EL1 update */
    if (!(Hcr & HCR_E2H))
    {
        *ApDataPhys = (uint64_t)ApData + 1;
        Run(&Early);
        Check(Early.Vector == 5, Case, ": did not stop at the first store to its data\n");
        Check((Early.CpacrOut & (FPEN | ZEN | SMEN)) == FPEN, Case, ": FP/SIMD traps before the data is loaded\n");
    }

    ApSyncFlag = 0;
    *ApField(ApSctlr) = SCTLR_OFF;
    *ApField(ApVbar) = 0;
    *ApField(ApEntry) = (uint64_t)Returned;
    *ApField(ApStack) = (uint64_t)(ApStackArea + 64);
    *ApField(ApArg0) = 0x1234;
    *ApField(ApSync) = (uint64_t)&ApSyncFlag;
    *ApField(ApCpacr) = FPEN | (1ULL << 28);
    *ApField(ApProgress) = 0;
    *ApDataPhys = (uint64_t)ApData;
    Run(&Whole);
    Check(!Whole.Vector && Whole.ElOut >> 2 == 1, Case, ": did not reach the kernel entry at EL1\n");
    Check(Whole.CpacrOut == (FPEN | (1ULL << 28)), Case, ": the kernel entry has another CPACR_EL1 than the boot processor prepared\n");
    Check(Whole.Sp == (uint64_t)(ApStackArea + 64) && Whole.Arg0 == 0x1234, Case, ": the kernel entry has another stack or argument\n");
    Check(ApSyncFlag == 1 && (uint32_t)*ApField(ApProgress) == 0x99, Case, ": the boot processor was not told\n");
}

void HarnessMain(void)
{
    static const uint64_t Exits[2][2] = { { 0x20026, 1 }, { 0x20026, 0 } };

    Loader("loader entered at EL1", Arm64EnsureEl1EntryState, 1, HCR_RW);
    Loader("loader entered at EL2", Arm64EnsureEl1EntryState, 2, HCR_RW);
    Loader("loader entered at EL2 with VHE", Arm64EnsureEl1EntryState, 2, HCR_RW | HCR_E2H);
    Loader("loader leaving EL2 with its state", Arm64DropToEl1KeepState, 2, HCR_RW);
    Loader("loader at EL2 where VHE stays on", LoaderCommon, 2, HCR_RW | HCR_E2H);
    Ap("processor started at EL1", HalpArm64ApTrampolineEntry, 1, HCR_RW);
    Ap("processor started at EL2", HalpArm64ApTrampolineEntry, 2, HCR_RW);
    Ap("processor started at EL2 where VHE stays on", ApVhe, 2, HCR_RW | HCR_E2H);
    Semihost(0x04, Failed ? "FAIL\n" : "PASS\n");
    Semihost(0x18, Exits[!Failed]);
}
