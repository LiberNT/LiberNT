/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies the ARMv7 loader's short-descriptor tables with a hardware-style walk (ARM ARM B3.5)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <sys/mman.h>
typedef unsigned char BOOLEAN, UCHAR, *PUCHAR;
typedef uint32_t ULONG, *PULONG, PFN_NUMBER;
typedef uint64_t ULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef void *PVOID;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define DECLSPEC_NORETURN
typedef const char *PCSTR;
#define MM_PAGE_SHIFT 12
#define MM_PAGE_SIZE 0x1000
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define ALIGN_UP_POINTER_BY(p, a) ((PVOID)(((ULONG_PTR)(p) + (a) - 1) & ~(ULONG_PTR)((a) - 1)))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))

static unsigned Asserts;
#define ASSERT(e) do { if (!(e)) { Asserts++; if (Asserts < 10) printf("ASSERT %s\n", #e); } } while (0)

typedef enum { LoaderFree, LoaderMemoryData, LoaderLoadedProgram, LoaderReserve, LoaderBad, LoaderMaximum } TYPE_OF_MEMORY;
typedef struct { TYPE_OF_MEMORY MemoryType; PFN_NUMBER BasePage; PFN_NUMBER PageCount; } FREELDR_MEMORY_DESCRIPTOR, *PFREELDR_MEMORY_DESCRIPTOR;
typedef struct { TYPE_OF_MEMORY PageAllocated; } PAGE_LOOKUP_TABLE_ITEM, *PPAGE_LOOKUP_TABLE_ITEM;

static ULONG GuestBase = 0x40000000UL;
#define GUEST_BASE GuestBase
#define RAM_PAGES 0x10000UL
#define ARENA_PAGES 128
static UCHAR *Arena;
static ULONG ArenaOffset;

/* The loader runs with 32-bit pointers: the arena sits at its guest physical address, so the loader's casts hold */
static void MapArena(ULONG Base)
{
    if (Arena)
        munmap(Arena, ARENA_PAGES * MM_PAGE_SIZE);
    Arena = mmap((PVOID)(ULONG_PTR)Base, ARENA_PAGES * MM_PAGE_SIZE, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (Arena != (UCHAR *)(ULONG_PTR)Base) { printf("FAIL no arena at 0x%08X\n", Base); exit(2); }
    GuestBase = Base;
}

static ULONG Guest(PVOID Pointer)
{
    ULONG_PTR Offset = (ULONG_PTR)Pointer - (ULONG_PTR)Arena;
    if (Offset >= ARENA_PAGES * MM_PAGE_SIZE) { printf("FAIL table %p outside the arena\n", Pointer); exit(1); }
    return (ULONG)(ULONG_PTR)Pointer;
}

static PVOID Host(ULONG Address)
{
    if (Address < GUEST_BASE || Address - GUEST_BASE >= ARENA_PAGES * MM_PAGE_SIZE)
    {
        printf("FAIL table address 0x%08X outside the pool\n", Address);
        exit(1);
    }
    return (PVOID)(ULONG_PTR)Address;
}

static FREELDR_MEMORY_DESCRIPTOR Map[] = { { LoaderFree, 0x40000000UL >> MM_PAGE_SHIFT, RAM_PAGES } };
static PAGE_LOOKUP_TABLE_ITEM Lookup[RAM_PAGES];
static PFN_NUMBER MmLowestPhysicalPage = 0x40000000UL >> MM_PAGE_SHIFT;

static PFREELDR_MEMORY_DESCRIPTOR FwGetMemoryMap(ULONG *Count) { *Count = 1; return Map; }
static PPAGE_LOOKUP_TABLE_ITEM MmGetMemoryMap(PFN_NUMBER *Count) { *Count = RAM_PAGES; return Lookup; }
static PVOID ArmAllocateResident(SIZE_T Size, TYPE_OF_MEMORY Type)
{
    (void)Type;
    if (ArenaOffset + Size > ARENA_PAGES * MM_PAGE_SIZE) return NULL;
    memset(Arena + ArenaOffset, 0, Size);
    ArenaOffset += (ULONG)((Size + MM_PAGE_SIZE - 1) & ~(SIZE_T)(MM_PAGE_SIZE - 1));
    return Arena + ArenaOffset - ((Size + MM_PAGE_SIZE - 1) & ~(SIZE_T)(MM_PAGE_SIZE - 1));
}

/* The handoff stub image: what ArmMapHandoff copies into its page */
static UCHAR ArmEnterKernelStart[0x40] = { 0x0A, 0xEE, 0x50, 0x0F, 0x1A, 0xA2, 0xFF, 0x0A };
#define ArmEnterKernelEnd (ArmEnterKernelStart + sizeof(ArmEnterKernelStart))

typedef struct { ULONG_PTR KernelStack; } LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
static VOID ArmCleanRange(ULONG_PTR Start, SIZE_T Length) { (void)Start; (void)Length; }

/* What OslArchStartKernel hands to the stub; the argument count tells the old interface from the new one */
static ULONG Entered[8], EnteredCount;
#define ARM_ARGUMENTS(...) ARM_ARGUMENTS_(__VA_ARGS__, 8, 7, 6, 5, 4, 3, 2, 1)
#define ARM_ARGUMENTS_(A1, A2, A3, A4, A5, A6, A7, A8, N, ...) N
#define ArmEnterKernel(...) EnterKernel(ARM_ARGUMENTS(__VA_ARGS__), __VA_ARGS__)
static VOID EnterKernel(ULONG Count, ...)
{
    va_list Arguments;
    ULONG Index;
    va_start(Arguments, Count);
    for (Index = 0; Index < Count && Index < 8; Index++)
        Entered[Index] = va_arg(Arguments, ULONG);
    va_end(Arguments);
    EnteredCount = Count;
}

#include "arm_kseg0.h"
#include "arm_page_tables.h"
static ARM_LOADER_STATE ArmLoader;
#include "arm_page_tables_code.h"


static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; if (Failures < 20) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #e); } } while (0)

/* Short-descriptor walk with TTBCR.N = 0 (ARM ARM B3.5.4): 0 = fault, else the descriptor that maps Va. */
static ULONG WalkRoot(PULONG RootTable, ULONG Va, ULONG *Pa)
{
    PULONG Root = (PULONG)Host(Guest(RootTable));
    ULONG First = Root[Va >> 20], Second;

    if ((First & 3) == 2) { *Pa = (First & 0xFFF00000) | (Va & 0xFFFFF); return First; }
    if ((First & 3) != 1) return 0;
    Second = ((PULONG)Host(First & 0xFFFFFC00))[(Va >> 12) & 0xFF];
    if (!(Second & 2)) return 0;
    *Pa = (Second & 0xFFFFF000) | (Va & 0xFFF);
    return Second;
}

static ULONG Walk(ULONG Va, ULONG *Pa) { return WalkRoot(ArmLoader.Root, Va, Pa); }

static void Run(ULONG Offset)
{
    ULONG Va, Pa, Desc, Index, Slot, Tables;
    PULONG Root, Table, Seen[ARENA_PAGES];

    memset(&ArmLoader, 0, sizeof(ArmLoader));
    ArenaOffset = Offset * MM_PAGE_SIZE;
    ArmLoader.Kseg0PhysicalBase = GUEST_BASE;
    Asserts = 0;

    CHECK(ArmAllocateTables());
    Root = ArmLoader.Root;
    CHECK((Guest(Root) & 0x3FFF) == 0);
    CHECK(Root >= ArmLoader.Pool && Root + ARM_ROOT_WORDS <= ArmLoader.Pool + ArmLoader.PoolCount * 1024);

    /* KSEG0 across a 4 MB root slot, a device page, and a handoff page inside the identity range. */
    CHECK(ArmMapPages(ARM_LOADER_KSEG0_BASE + 0x3FE000, GUEST_BASE + 0x3FE000, 0x403, ARM_PTE_KERNEL));
    CHECK(ArmMapPages(0xBC000000, 0x09000000, 1, ARM_PTE_DEVICE));
    CHECK(ArmMapPages(GUEST_BASE + 0x101000, GUEST_BASE + 0x101000, 1, ARM_PTE_HANDOFF));
    CHECK(ArmMapPages(GUEST_BASE + 0x101000, GUEST_BASE + 0x101000, 1, ARM_PTE_HANDOFF));
    CHECK(!ArmMapPages(GUEST_BASE + 0x101000, GUEST_BASE + 0x102000, 1, ARM_PTE_HANDOFF));
    CHECK(!ArmMapPages(0xBC001000, 0x100000000ULL, 1, ARM_PTE_DEVICE));
    CHECK(ArmMapIdentity());

    for (Va = ARM_LOADER_KSEG0_BASE + 0x3FE000; Va < ARM_LOADER_KSEG0_BASE + 0x3FE000 + 0x403 * MM_PAGE_SIZE; Va += MM_PAGE_SIZE)
    {
        Desc = Walk(Va + 0x123, &Pa);
        CHECK(Desc == (ARM_PTE_KERNEL | (Va - ARM_LOADER_KSEG0_BASE + GUEST_BASE)) && Pa == Va - ARM_LOADER_KSEG0_BASE + GUEST_BASE + 0x123);
    }
    CHECK(Walk(ARM_LOADER_KSEG0_BASE + 0x3FD000, &Pa) == 0);
    CHECK(Walk(ARM_LOADER_KSEG0_BASE + 0x3FE000 + 0x403 * MM_PAGE_SIZE, &Pa) == 0);
    CHECK(Walk(0xBC000000, &Pa) == (ARM_PTE_DEVICE | 0x09000000) && Pa == 0x09000000);
    CHECK(Walk(0xBC001000, &Pa) == 0);

    /* Identity below KSEG0: sections, except the MB that already has a table; RAM is Normal, the rest Device. */
    for (Va = 0; Va < ARM_LOADER_KSEG0_BASE; Va += MM_PAGE_SIZE)
    {
        BOOLEAN Ram = Va >= GUEST_BASE && Va < GUEST_BASE + RAM_PAGES * MM_PAGE_SIZE && (Va >> 20) != 0x480;
        Desc = Walk(Va, &Pa);
        if (!Desc || Pa != Va) { CHECK(Desc && Pa == Va); continue; }
        if ((Va >> 22) == ((GUEST_BASE + 0x101000) >> 22))
        {
            CHECK((Root[Va >> 20] & 3) == 1);
            CHECK(Desc == (Va == GUEST_BASE + 0x101000 ? (ARM_PTE_HANDOFF | Va) : (ARM_PTE_DATA | Va)));
        }
        else if ((Va & 0xFFFFF) == 0)
        {
            CHECK((Desc & 3) == 2);
            CHECK(Desc == ((Ram ? ARM_SECTION_DATA : ARM_SECTION_DEVICE_MAP) | Va));
        }
    }

    /* Every root slot is four words: all empty, all sections, or the four 1 KB quarters of one table frame. */
    for (Slot = 0, Tables = 0; Slot < 1024; Slot++)
    {
        ULONG Type = Root[Slot * 4] & 3;
        for (Index = 1; Index < 4; Index++) CHECK((Root[Slot * 4 + Index] & 3) == Type);
        if (Type != 1) continue;
        CHECK((Root[Slot * 4] & 0xFFF) == 1);
        for (Index = 1; Index < 4; Index++) CHECK(Root[Slot * 4 + Index] == Root[Slot * 4] + Index * 0x400);
        Table = (PULONG)Host(Root[Slot * 4] & 0xFFFFF000);
        CHECK(Table < Root || Table >= Root + ARM_ROOT_WORDS);
        for (Index = 0; Index < Tables; Index++) CHECK(Seen[Index] != Table);
        if (Tables < ARENA_PAGES) Seen[Tables++] = Table;
    }
    CHECK(Tables == 5);

    /* Exhaust the pool: no table may land inside the root. */
    for (Index = Tables; (Table = ArmAllocateTable()) != NULL; Index++)
    {
        CHECK(Table < Root || Table >= Root + ARM_ROOT_WORDS);
        CHECK((Guest(Table) & 0xFFF) == 0);
        CHECK(Table + 1024 <= ArmLoader.Pool + ArmLoader.PoolCount * 1024);
    }
    CHECK(Index == ArmLoader.PoolCount - ARM_ROOT_PAGES);
    CHECK(Index >= RAM_PAGES / 1024 + ARM_EXTRA_TABLES);
    CHECK(Asserts == 0);
}

/* The stub turns translation on where it runs (VA == PA, ARM ARM B3.2.4) through a switch root that maps only its
 * page there and at its KSEG0 alias; the kernel's root keeps its KSEG0 view of that VA, even when it is in the kernel half. */
static void RunHandoff(ULONG RamBase, ULONG Kseg0Base)
{
    ULONG Va, Pa, Desc, Stub, Alias, Mapped, Before, BeforePa, Page;
    LOADER_PARAMETER_BLOCK LoaderBlock;
    PULONG Switch;

    memset(&ArmLoader, 0, sizeof(ArmLoader));
    MapArena(RamBase);
    Map[0].BasePage = RamBase >> MM_PAGE_SHIFT;
    MmLowestPhysicalPage = RamBase >> MM_PAGE_SHIFT;
    for (Page = 0; Page < RAM_PAGES; Page++)
        Lookup[Page].PageAllocated = LoaderFree;
    ArenaOffset = 0;
    ArmLoader.Kseg0PhysicalBase = Kseg0Base;
    Asserts = 0;

    CHECK(ArmAllocateTables());
    ArmLoader.Handoff = ArmAllocateResident(MM_PAGE_SIZE, LoaderLoadedProgram);
    CHECK(ArmLoader.Handoff != NULL);
    if (!ArmLoader.Handoff) return;
    Stub = Guest(ArmLoader.Handoff);
    Alias = ARM_LOADER_KSEG0_BASE + (Stub - Kseg0Base);
    CHECK(ArmMapKseg0());
    Before = Walk(Stub, &BeforePa);

    CHECK(ArmMapHandoff());
    CHECK(memcmp(ArmLoader.Handoff, ArmEnterKernelStart, sizeof(ArmEnterKernelStart)) == 0);

    /* The kernel's root: the stub runs there at its KSEG0 alias, executable; nothing else changed. */
    Desc = Walk(Alias, &Pa);
    CHECK(Desc == (ARM_PTE_KERNEL | Stub) && Pa == Stub);
    CHECK(Walk(Stub, &Pa) == Before && (!Before || Pa == BeforePa));

    LoaderBlock.KernelStack = 0x8F000000UL;
    EnteredCount = 0;
    OslArchStartKernel((PVOID)(ULONG_PTR)0x80401000UL, &LoaderBlock);
    CHECK(EnteredCount == 7);
    CHECK(Entered[3] == Guest(ArmLoader.Root) && Entered[4] == Stub);
    CHECK(EnteredCount < 7 || Entered[6] == Alias);
    Switch = EnteredCount == 7 ? (PULONG)Host(Entered[5]) : NULL;
    CHECK(Switch != NULL);
    if (!Switch) return;
    CHECK(Switch != ArmLoader.Root);
    CHECK((Guest(Switch) & 0x3FFF) == 0);
    CHECK(Switch + ARM_ROOT_WORDS <= ArmLoader.Pool || Switch >= ArmLoader.Pool + ArmLoader.PoolCount * 1024);
    Desc = WalkRoot(Switch, Stub + 0x24, &Pa);
    CHECK(Desc == (ARM_PTE_HANDOFF | Stub) && Pa == Stub + 0x24);
    Desc = WalkRoot(Switch, Alias + 0x24, &Pa);
    CHECK(Desc == (ARM_PTE_HANDOFF | Stub) && Pa == Stub + 0x24);
    for (Va = 0, Mapped = 0; ; Va += MM_PAGE_SIZE)
    {
        if (WalkRoot(Switch, Va, &Pa)) Mapped++;
        if (Va == 0xFFFFF000) break;
    }
    CHECK(Mapped == (Alias == Stub ? 1u : 2u));
    CHECK(Asserts == 0);
}

int main(void)
{
    ULONG Offset, Page;

    MapArena(0x40000000UL);
    for (Page = 0; Page < RAM_PAGES; Page++)
        Lookup[Page].PageAllocated = ((Page << MM_PAGE_SHIFT) >> 20) == 0x080 ? LoaderReserve : LoaderFree;
    for (Offset = 0; Offset < 4; Offset++) Run(Offset);
    RunHandoff(0x40000000UL, 0x40000000UL);
    RunHandoff(0x80000000UL, 0x80000000UL);
    RunHandoff(0x90000000UL, 0x90000000UL);
    printf("%s: %u checks, %u failures\n", Failures ? "FAIL" : "PASS", Checks, Failures);
    return Failures != 0;
}
