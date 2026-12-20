/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies the ARMv7 secondary processor's temporary root wherever RAM is (ARM ARM B3.2.4, B3.5)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
typedef unsigned char BOOLEAN, UCHAR, *PUCHAR;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG;
typedef uint64_t ULONGLONG;
typedef int64_t LONGLONG;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef void *PVOID;
typedef struct { ULONG Dummy; } KTHREAD, *PKTHREAD;
typedef union { struct { ULONG LowPart; LONG HighPart; }; LONGLONG QuadPart; } PHYSICAL_ADDRESS;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define DECLSPEC_ALIGN(x) __attribute__((aligned(x)))
#define PAGE_SIZE 0x1000
#define MAXULONG 0xFFFFFFFFUL
#define ROUND_UP(n, a) (((n) + (a) - 1) & ~((a) - 1))
#define RtlZeroMemory(d, n) memset((d), 0, (n))

static unsigned Asserts;
#define ASSERT(e) do { if (!(e)) { Asserts++; if (Asserts < 10) printf("ASSERT %s\n", #e); } } while (0)

#include "arm_startup_loader.h"
#include "arm_startup_block.h"

ULONG KiArmDcacheLineSize = 32;

/* Guest physical memory: the arena is RAM at GuestBase, mapped there and at its KSEG0 address so the kernel's casts hold */
#define ARENA_BYTES 0x40000
static UCHAR *Arena;
static ULONG GuestBase, ArenaUsed;
static int ArenaFile = -1;
static struct { struct { struct { ULONGLONG Kseg0PhysicalBase; } Arm; } u; } LoaderBlock, *KeLoaderBlock = &LoaderBlock;
static ULONG GuestOf(PVOID Host) { return (ULONG)(ULONG_PTR)Host; }

static void MapArena(ULONG RamBase, ULONG Kseg0Base)
{
    static PVOID Mapped[2];
    ULONG Bases[2], Index;

    for (Index = 0; Index < 2; Index++)
        if (Mapped[Index])
            munmap(Mapped[Index], ARENA_BYTES), Mapped[Index] = NULL;
    if (ArenaFile < 0 && ((ArenaFile = memfd_create("arm-startup-root", 0)) < 0 || ftruncate(ArenaFile, ARENA_BYTES)))
        exit(2);
    Bases[0] = RamBase;
    Bases[1] = RamBase - Kseg0Base + ARM_LOADER_KSEG0_BASE;
    for (Index = 0; Index < (Bases[1] == Bases[0] ? 1u : 2u); Index++)
    {
        Mapped[Index] = mmap((PVOID)(ULONG_PTR)Bases[Index], ARENA_BYTES, PROT_READ | PROT_WRITE,
                             MAP_SHARED | MAP_FIXED_NOREPLACE, ArenaFile, 0);
        if (Mapped[Index] != (PVOID)(ULONG_PTR)Bases[Index]) { printf("FAIL no arena at 0x%08X\n", Bases[Index]); exit(2); }
    }
    Arena = Mapped[0];
    GuestBase = RamBase;
    LoaderBlock.u.Arm.Kseg0PhysicalBase = Kseg0Base;
}

static struct { ULONG DirectoryTableBase; } Pcb;
static struct { typeof(Pcb) Pcb; } KiInitialProcess;
static ULONG TrampolineVa;
#define KiArmSecondaryEntry ((PVOID)(ULONG_PTR)(TrampolineVa + 0x81))
#define KiArmSecondaryTrampoline ((PVOID)(ULONG_PTR)(TrampolineVa + 1))

static ULONG Prrr = ARM_LOADER_PRRR, Nmrr = ARM_LOADER_NMRR;
static BOOLEAN RemapAsserts;
static ULONG KiArmReadCp15(ULONG CRn, ULONG Op1, ULONG CRm, ULONG Op2)
{
    if (CRn == 10 && CRm == 2) return Op2 ? Nmrr : Prrr;
    if (CRn == 3) return ARM_LOADER_DACR;
    if (CRn == 2) return 0;
    (void)Op1;
    return 0x30C5187D;
}
static VOID KiArmCleanToPointOfCoherency(PVOID Address, SIZE_T Length) { (void)Address; (void)Length; }
static PVOID MmAllocateContiguousMemory(SIZE_T Size, PHYSICAL_ADDRESS Highest)
{
    PVOID Memory;
    (void)Highest;
    if (ArenaUsed + Size > ARENA_BYTES) return NULL;
    Memory = Arena + ArenaUsed;
    ArenaUsed += (ULONG)ROUND_UP(Size, PAGE_SIZE);
    return Memory;
}
static PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Pa;
    Pa.QuadPart = GuestOf(Address);
    return Pa;
}

#include "arm_startup_code.h"

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; if (Failures < 30) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #e); } } while (0)

/* Short-descriptor walk, sections only (ARM ARM B3.5.1): 0 = fault. */
static ULONG Walk(PULONG Root, ULONG Va, ULONG *Pa)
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

    MapArena(RamBase, Kseg0Base);
    memset(Arena, 0, ARENA_BYTES);
    memset(&Block, 0, sizeof(Block));
    ArenaUsed = 0;
    Asserts = 0;
    TrampolineVa = TrampolinePa - Kseg0Base + ARM_LOADER_KSEG0_BASE;

    /* The system root maps KSEG0 with sections, as the kernel half of a real root maps it with pages. */
    System = MmAllocateContiguousMemory(KI_ARM_ROOT_BYTES, (PHYSICAL_ADDRESS){ .QuadPart = MAXULONG });
    for (Va = ARM_LOADER_KSEG0_BASE; Va - ARM_LOADER_KSEG0_BASE < ARM_LOADER_KSEG0_SIZE; Va += 0x100000)
        System[Va >> 20] = (Va - ARM_LOADER_KSEG0_BASE + Kseg0Base) | KI_ARM_SECTION_S | KI_ARM_SECTION_AF | KI_ARM_SECTION;
    KiInitialProcess.Pcb.DirectoryTableBase = GuestOf(System);

    Result = KiArmPrepareStartupBlock(&Block, TrampolinePa);
    CHECK(Result == Expected);
    CHECK(RemapAsserts ? Asserts != 0 : Asserts == 0);
    if (!Result || !Expected) return;

    CHECK(Block.SystemTtbr0 == (GuestOf(System) | ARM_LOADER_TTBR_ATTRIBUTES));
    CHECK((Block.TemporaryTtbr0 & 0x3FFF) == ARM_LOADER_TTBR_ATTRIBUTES);
    Temporary = (PULONG)(Arena + ((Block.TemporaryTtbr0 & ~0x3FFFUL) - GuestBase));
    CHECK(Temporary == Block.TemporaryRoot);

    /* The trampoline turns translation on where it runs, then branches to its kernel address: both run its code. */
    for (Index = 0; Index < 0x1000; Index += 4)
    {
        Desc = Walk(Temporary, TrampolinePa + 0x80 + Index, &Pa);
        CHECK(Desc && Pa == TrampolinePa + 0x80 + Index);
        Desc = Walk(Temporary, TrampolineVa + 0x80 + Index, &Pa);
        CHECK(Desc && Pa == TrampolinePa + 0x80 + Index);
        CHECK(!(Desc & 0x10));
    }

    /* The temporary root maps nothing else: no kernel VA reaches anything but the trampoline's code. */
    for (Index = 0, Mapped = 0; Index < KI_ARM_ROOT_ENTRIES; Index++)
        Mapped += Temporary[Index] != 0;
    CHECK(Mapped == (TrampolineVa == TrampolinePa ? 2u : 4u));
}

int main(void)
{
    Run(0x40000000UL, 0x40000000UL, 0x40AFFF80UL - 0x80, TRUE);
    Run(0x80000000UL, 0x80000000UL, 0x80AFFF80UL - 0x80, TRUE);
    Run(0x90000000UL, 0x90000000UL, 0x90AFFF80UL - 0x80, TRUE);
    Run(0x80000000UL, 0x80000000UL, 0xBBF12000UL, TRUE);
    Run(0x80000000UL, 0x80000000UL, 0xFFF12000UL, FALSE);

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
    printf("%s: %u checks, %u failures\n", Failures ? "FAIL" : "PASS", Checks, Failures);
    return Failures != 0;
}
