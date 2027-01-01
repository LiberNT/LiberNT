/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies the ARMv7 secondary processor's temporary root wherever RAM is (ARM ARM B3.2.4, B3.5)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

/* Where the image of the kernel has the two routines of trap.S */
static ULONG TrampolineVa;
#define KiArmSecondaryTrampoline ((PVOID)(ULONG_PTR)(TrampolineVa + 1))
#define KiArmSecondaryEntry ((PVOID)(ULONG_PTR)(TrampolineVa + 0x81))

#include <hostasmsource.h>
#include "ntos/ke/arm/mproc.c"
#include <hostasmsourceend.h>
#include <hostrt.h>

ULONG KiArmDcacheLineSize = 32;
EPROCESS KiInitialProcess;

static ULONG Asserts;
VOID NTAPI RtlAssert(PVOID Assertion, PVOID File, ULONG Line, PCHAR Message)
{
    (void)Assertion; (void)File; (void)Line; (void)Message;
    Asserts++;
}

/* Guest physical memory: the arena is RAM at GuestBase */
static __attribute__((aligned(KI_ARM_ROOT_BYTES))) UCHAR Arena[0x40000];
static ULONG GuestBase, ArenaUsed, CleanedLines, Skew;
static ULONG GuestOf(PVOID Host) { return GuestBase + (ULONG)((PUCHAR)Host - Arena); }

static ULONG Prrr = ARM_LOADER_PRRR, Nmrr = ARM_LOADER_NMRR;
static BOOLEAN RemapAsserts;
ULONG HostReadCp15(ULONG CRn, ULONG Op1, ULONG CRm, ULONG Op2)
{
    if (CRn == 10 && CRm == 2) return Op2 ? Nmrr : Prrr;
    if (CRn == 3) return ARM_LOADER_DACR;
    if (CRn == 2) return 0;
    HOST_CHECK(CRn == 1 && Op1 == 0 && CRm == 0 && Op2 == 0);
    return 0x30C5187D;
}
VOID HostWriteCp15(ULONG CRn, ULONG Op1, ULONG CRm, ULONG Op2, ULONG64 Value)
{
    HOST_CHECK(CRn == 7 && Op1 == 0 && CRm == 10 && Op2 == 1);
    HOST_CHECK((PUCHAR)Value >= Arena && (PUCHAR)Value < Arena + ArenaUsed);
    CleanedLines++;
}
PVOID NTAPI MmAllocateContiguousMemory(SIZE_T Size, PHYSICAL_ADDRESS Highest)
{
    PVOID Memory = Arena + ArenaUsed;

    HOST_CHECK(Highest.QuadPart == MAXULONG);
    if (ArenaUsed + Size > sizeof(Arena)) return NULL;
    ArenaUsed += (ULONG)ROUND_UP(Size, PAGE_SIZE);
    return Memory;
}
PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Pa;

    Pa.QuadPart = GuestOf(Address);
    return Pa;
}

/* Short-descriptor walk, sections only (ARM ARM B3.5.1): 0 = fault. */
static ULONG Walk(PULONG Root, ULONG Va, PULONG Pa)
{
    ULONG First = Root[Va >> 20];
    if ((First & 3) != 2) return 0;
    *Pa = (First & 0xFFF00000) | (Va & 0xFFFFF);
    return First;
}

/* RAM at RamBase, KSEG0 at Kseg0Base, the trampoline at RamBase + 0xA12F80 (its code crosses into the next MB). */
static void Run(ULONG RamBase, ULONG Kseg0Base, ULONG TrampolinePa, BOOLEAN Expected)
{
    static KI_ARM_STARTUP_BLOCK Block;
    PULONG System, Temporary;
    ULONG Va, Pa, Desc, Index, Mapped;
    BOOLEAN Result;

    GuestBase = RamBase;
    memset(Arena, 0xCC, sizeof(Arena));
    memset(&Block, 0, sizeof(Block));
    ArenaUsed = CleanedLines = 0;
    Asserts = 0;
    TrampolineVa = TrampolinePa - Kseg0Base + ARM_LOADER_KSEG0_BASE;

    /* The system root maps KSEG0 with sections, as the kernel half of a real root maps it with pages. */
    System = MmAllocateContiguousMemory(KI_ARM_ROOT_BYTES, (PHYSICAL_ADDRESS){ .QuadPart = MAXULONG });
    memset(System, 0, KI_ARM_ROOT_BYTES);
    ArenaUsed += Skew;
    for (Va = ARM_LOADER_KSEG0_BASE; Va - ARM_LOADER_KSEG0_BASE < ARM_LOADER_KSEG0_SIZE; Va += 0x100000)
        System[Va >> 20] = (Va - ARM_LOADER_KSEG0_BASE + Kseg0Base) | KI_ARM_SECTION_S | KI_ARM_SECTION_AF | KI_ARM_SECTION;
    KiInitialProcess.Pcb.DirectoryTableBase = GuestOf(System);

    Result = KiArmPrepareStartupBlock(&Block, TrampolinePa);
    HOST_CHECK(Result == Expected);
    HOST_CHECK(RemapAsserts ? Asserts != 0 : Asserts == 0);
    if (!Result || !Expected) return;

    HOST_CHECK(Block.SystemTtbr0 == (GuestOf(System) | ARM_LOADER_TTBR_ATTRIBUTES));
    HOST_CHECK((Block.TemporaryTtbr0 & 0x3FFF) == ARM_LOADER_TTBR_ATTRIBUTES);
    Temporary = (PULONG)(Arena + ((Block.TemporaryTtbr0 & ~0x3FFFUL) - GuestBase));
    HOST_CHECK(Temporary == Block.TemporaryRoot);
    HOST_CHECK(CleanedLines == KI_ARM_ROOT_BYTES / KiArmDcacheLineSize);
    HOST_CHECK(Block.Continuation == TrampolineVa + 0x81);

    /* The trampoline turns translation on where it runs, then branches to its kernel address: both run its code. */
    for (Index = 0; Index < 0x1000; Index += 4)
    {
        Desc = Walk(Temporary, TrampolinePa + 0x80 + Index, &Pa);
        HOST_CHECK(Desc && Pa == TrampolinePa + 0x80 + Index);
        Desc = Walk(Temporary, TrampolineVa + 0x80 + Index, &Pa);
        HOST_CHECK(Desc && Pa == TrampolinePa + 0x80 + Index);
        HOST_CHECK(!(Desc & 0x10));
    }

    /* The temporary root maps nothing else: no kernel VA reaches anything but the trampoline's code. */
    for (Index = 0, Mapped = 0; Index < KI_ARM_ROOT_ENTRIES; Index++)
        Mapped += Temporary[Index] != 0;
    HOST_CHECK(Mapped == (TrampolineVa == TrampolinePa ? 2u : 4u));
}

int main(void)
{
    Run(0x40000000UL, 0x40000000UL, 0x40AFFF80UL - 0x80, TRUE);
    Run(0x80000000UL, 0x80000000UL, 0x80AFFF80UL - 0x80, TRUE);
    Run(0x90000000UL, 0x90000000UL, 0x90AFFF80UL - 0x80, TRUE);
    Run(0x80000000UL, 0x80000000UL, 0xBBF12000UL, TRUE);
    Run(0x80000000UL, 0x80000000UL, 0xFFF12000UL, FALSE);

    /* Contiguous memory is only page aligned, the root needs 16 KB */
    for (Skew = PAGE_SIZE; Skew < KI_ARM_ROOT_BYTES; Skew += PAGE_SIZE)
        Run(0x90000000UL, 0x90000000UL, 0x90AFFF80UL - 0x80, TRUE);
    Skew = 0;

    /* Two mappings that share one of their megabytes cannot both be right */
    Run(0x80000000UL, ARM_LOADER_KSEG0_BASE + 0x100000UL, ARM_LOADER_KSEG0_BASE + 0xBFFF00UL, FALSE);
    Run(0x80000000UL, ARM_LOADER_KSEG0_BASE - 0x100000UL, ARM_LOADER_KSEG0_BASE + 0x9FFF00UL, FALSE);
    Run(0x80000000UL, ARM_LOADER_KSEG0_BASE + 0x200000UL, ARM_LOADER_KSEG0_BASE + 0xCFFF00UL, TRUE);
    Run(0x80000000UL, ARM_LOADER_KSEG0_BASE - 0x200000UL, ARM_LOADER_KSEG0_BASE + 0x8FFF00UL, TRUE);

    /* NOSn are RAZ without Outer Shareable support, index 6 is IMPLEMENTATION DEFINED (ARM ARM B3-144); Cortex-A9 reads it as 0 */
    Prrr = ARM_LOADER_PRRR & ~0xFF003000UL;
    Nmrr = ARM_LOADER_NMRR & ~0x30003000UL;
    Run(0x80000000UL, 0x80000000UL, 0x80AFFF80UL - 0x80, TRUE);

    /* A remapped index that the memory manager uses is still caught */
    RemapAsserts = TRUE;
    Prrr = ARM_LOADER_PRRR ^ 0x3UL;
    Nmrr = ARM_LOADER_NMRR;
    Run(0x80000000UL, 0x80000000UL, 0x80AFFF80UL - 0x80, TRUE);
    Prrr = ARM_LOADER_PRRR;
    Nmrr = ARM_LOADER_NMRR ^ 0x3UL;
    Run(0x80000000UL, 0x80000000UL, 0x80AFFF80UL - 0x80, TRUE);
    return HOST_CHECK_DONE();
}
