/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies the ARMv7 loader's short-descriptor tables with a hardware-style walk (ARM ARM B3.5)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "guestmemory.h"
#include "bootloader/arch/arm/archosl.c"
#include <hostcheck.h>
#include <setjmp.h>

#define RAM_PAGES 0x10000UL
#define HANDOFF_RAM_PAGES 0x1000UL
#define ARENA_PAGES 128
#define ARENA_BYTES (ARENA_PAGES * MM_PAGE_SIZE)
#define CACHE_LINE 32

static ULONG GuestBase, ArenaOffset;
static ULONG CleanedLines[ARENA_PAGES];

/* The handoff stub image: what ArmMapHandoff copies into its page */
#define SYMBOL(Name) SYMBOL_(__USER_LABEL_PREFIX__, Name)
#define SYMBOL_(Prefix, Name) SYMBOL__(Prefix, Name)
#define SYMBOL__(Prefix, Name) #Prefix #Name
__asm__(".data\n.globl " SYMBOL(ArmEnterKernelStart) "\n.globl " SYMBOL(ArmEnterKernelEnd) "\n.balign 4\n"
        SYMBOL(ArmEnterKernelStart) ":\n.byte 0x0A, 0xEE, 0x50, 0x0F, 0x1A, 0xA2, 0xFF, 0x0A\n.space 0x38, 0x5A\n"
        SYMBOL(ArmEnterKernelEnd) ":\n.byte 0xEE\n.text\n");

static FW_MEMORY_DESCRIPTOR Map[] = { { LoaderFree, 0, RAM_PAGES } };
static PAGE_LOOKUP_TABLE_ITEM Lookup[RAM_PAGES];
PFN_NUMBER MmLowestPhysicalPage;
static ULONG RamPages = RAM_PAGES;

PFW_MEMORY_DESCRIPTOR FwGetMemoryMap(PULONG Count) { *Count = 1; return Map; }
PPAGE_LOOKUP_TABLE_ITEM MmGetMemoryMap(PPFN_NUMBER Count) { *Count = RamPages; return Lookup; }
PVOID MmAllocateMemoryWithType(SIZE_T Size, TYPE_OF_MEMORY Type)
{
    ULONG Address = GuestBase + ArenaOffset;

    if (ArenaOffset + Size > ARENA_BYTES)
        return NULL;
    ArenaOffset += (ULONG)ALIGN_UP_BY(Size, MM_PAGE_SIZE);
    memset(GuestPointer(Address), 0xCC, ALIGN_UP_BY(Size, MM_PAGE_SIZE));
    return (PVOID)(ULONG_PTR)Address;
}

/* CTR: 32-byte data cache lines. DCCMVAC cleans the line of an address */
ULONG HostReadCp15(ULONG Crn, ULONG Op1, ULONG Crm, ULONG Op2)
{
    HOST_CHECK(Crn == 0 && Op1 == 0 && Crm == 0 && Op2 == 1);
    return 3 << 16;
}
VOID HostWriteCp15(ULONG Crn, ULONG Op1, ULONG Crm, ULONG Op2, ULONG64 Value)
{
    HOST_CHECK(Crn == 7 && Op1 == 0 && Crm == 10 && Op2 == 1);
    HOST_CHECK(Value % CACHE_LINE == 0 && Value - GuestBase < ARENA_BYTES);
    CleanedLines[(Value - GuestBase) / MM_PAGE_SIZE]++;
}
VOID __dsb(unsigned int Type) { }

static ULONG Entered[7];
static jmp_buf InKernel;
DECLSPEC_NORETURN VOID ArmEnterKernel(ULONG EntryPoint, ULONG LoaderBlock, ULONG KernelStack, ULONG Root, ULONG Stub,
                                      ULONG SwitchRoot, ULONG StubAlias)
{
    ULONG Values[] = { EntryPoint, LoaderBlock, KernelStack, Root, Stub, SwitchRoot, StubAlias };

    memcpy(Entered, Values, sizeof(Entered));
    longjmp(InKernel, 1);
}

static ULONG Guest(PVOID Pointer)
{
    HOST_CHECK((ULONG_PTR)Pointer - GuestBase < ARENA_BYTES);
    return (ULONG)(ULONG_PTR)Pointer;
}

static PULONG Host(ULONG Address)
{
    if (Address - GuestBase < ARENA_BYTES)
        return GuestPointer(Address);
    HOST_CHECK_MSG(FALSE, "table address 0x%08X outside the pool", Address);
    exit(HOST_CHECK_DONE());
}

/* Short-descriptor walk with TTBCR.N = 0 (ARM ARM B3.5.4): 0 = fault, else the descriptor that maps Va. */
static ULONG WalkRoot(PULONG RootTable, ULONG Va, PULONG Pa)
{
    PULONG Root = Host(Guest(RootTable));
    ULONG First = Root[Va >> 20], Second;

    if ((First & 3) == 2) { *Pa = (First & 0xFFF00000) | (Va & 0xFFFFF); return First; }
    if ((First & 3) != 1) return 0;
    Second = Host(First & 0xFFFFFC00)[(Va >> 12) & 0xFF];
    if (!(Second & 2)) return 0;
    *Pa = (Second & 0xFFFFF000) | (Va & 0xFFF);
    return Second;
}

static ULONG Walk(ULONG Va, PULONG Pa) { return WalkRoot(ArmLoader.Root, Va, Pa); }

static void Run(ULONG Offset)
{
    ULONG Va, Pa, Desc, Index, Slot, Tables;
    PULONG Root, Table, Seen[ARENA_PAGES], RootWords;

    memset(&ArmLoader, 0, sizeof(ArmLoader));
    ArenaOffset = Offset * MM_PAGE_SIZE;
    ArmLoader.Kseg0PhysicalBase = GuestBase;

    HOST_CHECK(ArmAllocateTables());
    Root = ArmLoader.Root;
    HOST_CHECK((Guest(Root) & 0x3FFF) == 0);
    RootWords = Host(Guest(Root));
    HOST_CHECK(Root >= ArmLoader.Pool && Root + ARM_ROOT_WORDS <= ArmLoader.Pool + ArmLoader.PoolCount * 1024);

    /* KSEG0 across a 4 MB root slot, a device page, and a handoff page inside the identity range. */
    HOST_CHECK(ArmMapPages(ARM_LOADER_KSEG0_BASE + 0x3FE000, GuestBase + 0x3FE000, 0x403, ARM_PTE_KERNEL));
    HOST_CHECK(ArmMapPages(0xBC000000, 0x09000000, 1, ARM_PTE_DEVICE));
    HOST_CHECK(ArmMapPages(GuestBase + 0x101000, GuestBase + 0x101000, 1, ARM_PTE_HANDOFF));
    HOST_CHECK(ArmMapPages(GuestBase + 0x101000, GuestBase + 0x101000, 1, ARM_PTE_HANDOFF));
    HOST_CHECK(!ArmMapPages(GuestBase + 0x101000, GuestBase + 0x102000, 1, ARM_PTE_HANDOFF));
    HOST_CHECK(!ArmMapPages(0xBC001000, 0x100000000ULL, 1, ARM_PTE_DEVICE));
    HOST_CHECK(ArmMapIdentity());

    for (Va = ARM_LOADER_KSEG0_BASE + 0x3FE000; Va < ARM_LOADER_KSEG0_BASE + 0x3FE000 + 0x403 * MM_PAGE_SIZE; Va += MM_PAGE_SIZE)
    {
        Desc = Walk(Va + 0x123, &Pa);
        HOST_CHECK(Desc == (ARM_PTE_KERNEL | (Va - ARM_LOADER_KSEG0_BASE + GuestBase)) && Pa == Va - ARM_LOADER_KSEG0_BASE + GuestBase + 0x123);
    }
    HOST_CHECK(Walk(ARM_LOADER_KSEG0_BASE + 0x3FD000, &Pa) == 0);
    HOST_CHECK(Walk(ARM_LOADER_KSEG0_BASE + 0x3FE000 + 0x403 * MM_PAGE_SIZE, &Pa) == 0);
    HOST_CHECK(Walk(0xBC000000, &Pa) == (ARM_PTE_DEVICE | 0x09000000) && Pa == 0x09000000);
    HOST_CHECK(Walk(0xBC001000, &Pa) == 0);

    /* Identity below KSEG0: sections, except the MB that already has a table; RAM is Normal, the rest Device. */
    for (Va = 0; Va < ARM_LOADER_KSEG0_BASE; Va += MM_PAGE_SIZE)
    {
        BOOLEAN Ram = Va >= GuestBase && Va < GuestBase + RAM_PAGES * MM_PAGE_SIZE && (Va >> 20) != 0x480;
        Desc = Walk(Va, &Pa);
        if (!Desc || Pa != Va) { HOST_CHECK(Desc && Pa == Va); continue; }
        if ((Va >> 22) == ((GuestBase + 0x101000) >> 22))
        {
            HOST_CHECK((RootWords[Va >> 20] & 3) == 1);
            HOST_CHECK(Desc == (Va == GuestBase + 0x101000 ? (ARM_PTE_HANDOFF | Va) : (ARM_PTE_DATA | Va)));
        }
        else if ((Va & 0xFFFFF) == 0)
        {
            HOST_CHECK((Desc & 3) == 2);
            HOST_CHECK(Desc == ((Ram ? ARM_SECTION_DATA : ARM_SECTION_DEVICE_MAP) | Va));
        }
    }

    /* Every root slot is four words: all empty, all sections, or the four 1 KB quarters of one table frame. */
    for (Slot = 0, Tables = 0; Slot < 1024; Slot++)
    {
        ULONG Type = RootWords[Slot * 4] & 3;
        for (Index = 1; Index < 4; Index++) HOST_CHECK((RootWords[Slot * 4 + Index] & 3) == Type);
        if (Type != 1) continue;
        HOST_CHECK((RootWords[Slot * 4] & 0xFFF) == 1);
        for (Index = 1; Index < 4; Index++) HOST_CHECK(RootWords[Slot * 4 + Index] == RootWords[Slot * 4] + Index * 0x400);
        Table = (PULONG)(ULONG_PTR)(RootWords[Slot * 4] & 0xFFFFF000);
        HOST_CHECK(Table < Root || Table >= Root + ARM_ROOT_WORDS);
        for (Index = 0; Index < Tables; Index++) HOST_CHECK(Seen[Index] != Table);
        if (Tables < ARENA_PAGES) Seen[Tables++] = Table;
    }
    HOST_CHECK(Tables == 5);

    /* Exhaust the pool: no table may land inside the root. */
    for (Index = Tables; (Table = ArmAllocateTable()) != NULL; Index++)
    {
        HOST_CHECK(Table < Root || Table >= Root + ARM_ROOT_WORDS);
        HOST_CHECK((Guest(Table) & 0xFFF) == 0);
        HOST_CHECK(Table + 1024 <= ArmLoader.Pool + ArmLoader.PoolCount * 1024);
    }
    HOST_CHECK(Index == ArmLoader.PoolCount - ARM_ROOT_PAGES);
    HOST_CHECK(Index >= RAM_PAGES / 1024 + ARM_EXTRA_TABLES);
}

/* The stub turns translation on where it runs (VA == PA, ARM ARM B3.2.4) through a switch root that maps only its
 * page there and at its KSEG0 alias; the kernel's root keeps its KSEG0 view of that VA, even when it is in the kernel half. */
static void RunHandoff(ULONG RamBase, ULONG Kseg0Base)
{
    ULONG Va, Pa, Desc, Stub, Alias, Mapped, Before, BeforePa, Page;
    static LOADER_PARAMETER_BLOCK LoaderBlock;
    PULONG Switch;

    memset(&ArmLoader, 0, sizeof(ArmLoader));
    GuestBase = RamBase;
    Map[0].BasePage = RamBase >> MM_PAGE_SHIFT;
    Map[0].PageCount = RamPages = HANDOFF_RAM_PAGES;
    MmLowestPhysicalPage = RamBase >> MM_PAGE_SHIFT;
    for (Page = 0; Page < RAM_PAGES; Page++)
        Lookup[Page].PageAllocated = LoaderFree;
    ArenaOffset = 0;
    ArmLoader.Kseg0PhysicalBase = Kseg0Base;

    HOST_CHECK(ArmAllocateTables());
    ArmLoader.Handoff = ArmAllocateResident(MM_PAGE_SIZE, LoaderLoadedProgram);
    HOST_CHECK(ArmLoader.Handoff != NULL);
    if (!ArmLoader.Handoff) return;
    Stub = Guest(ArmLoader.Handoff);
    Alias = ARM_LOADER_KSEG0_BASE + (Stub - Kseg0Base);
    HOST_CHECK(ArmMapKseg0());
    Before = Walk(Stub, &BeforePa);

    HOST_CHECK(ArmMapHandoff());
    HOST_CHECK(memcmp(Host(Stub), ArmEnterKernelStart, 0x40) == 0);

    /* The kernel's root: the stub runs there at its KSEG0 alias, executable; nothing else changed. */
    Desc = Walk(Alias, &Pa);
    HOST_CHECK(Desc == (ARM_PTE_KERNEL | Stub) && Pa == Stub);
    HOST_CHECK(Walk(Stub, &Pa) == Before && (!Before || Pa == BeforePa));

    LoaderBlock.KernelStack = 0x8F000000UL;
    memset(CleanedLines, 0, sizeof(CleanedLines));
    if (!setjmp(InKernel))
        OslArchStartKernel((PVOID)(ULONG_PTR)0x80401000UL, &LoaderBlock);
    HOST_CHECK(Entered[0] == 0x80401000UL && Entered[1] == (ULONG)(ULONG_PTR)&LoaderBlock && Entered[2] == 0x8F000000UL);
    HOST_CHECK(Entered[3] == Guest(ArmLoader.Root) && Entered[4] == Stub && Entered[6] == Alias);
    Switch = (PULONG)(ULONG_PTR)Entered[5];
    /* The walker of the MMU, and the instruction fetch, may read memory past the data cache */
    for (Page = 0; Page < ArmLoader.PoolCount; Page++)
        HOST_CHECK(CleanedLines[(Guest(ArmLoader.Pool) - RamBase) / MM_PAGE_SIZE + Page] == MM_PAGE_SIZE / CACHE_LINE);
    for (Page = 0; Page < ARM_ROOT_PAGES + 1; Page++)
        HOST_CHECK(CleanedLines[(Guest(Switch) - RamBase) / MM_PAGE_SIZE + Page] == MM_PAGE_SIZE / CACHE_LINE);
    HOST_CHECK(CleanedLines[(Stub - RamBase) / MM_PAGE_SIZE] == MM_PAGE_SIZE / CACHE_LINE);
    HOST_CHECK(Switch != ArmLoader.Root);
    HOST_CHECK((Guest(Switch) & 0x3FFF) == 0);
    HOST_CHECK(Switch + ARM_ROOT_WORDS <= ArmLoader.Pool || Switch >= ArmLoader.Pool + ArmLoader.PoolCount * 1024);
    Desc = WalkRoot(Switch, Stub + 0x24, &Pa);
    HOST_CHECK(Desc == (ARM_PTE_HANDOFF | Stub) && Pa == Stub + 0x24);
    Desc = WalkRoot(Switch, Alias + 0x24, &Pa);
    HOST_CHECK(Desc == (ARM_PTE_HANDOFF | Stub) && Pa == Stub + 0x24);
    for (Va = 0, Mapped = 0; ; Va += MM_PAGE_SIZE)
    {
        if (WalkRoot(Switch, Va, &Pa)) Mapped++;
        if (Va == 0xFFFFF000) break;
    }
    HOST_CHECK(Mapped == (Alias == Stub ? 1u : 2u));
}

int main(void)
{
    ULONG Offset, Page;

    GuestInitialize();
    GuestMap(0x40000000UL, ARENA_BYTES);
    GuestMap(0x80000000UL, ARENA_BYTES);
    GuestMap(0x90000000UL, ARENA_BYTES);
    GuestBase = 0x40000000UL;
    Map[0].BasePage = MmLowestPhysicalPage = GuestBase >> MM_PAGE_SHIFT;
    for (Page = 0; Page < RAM_PAGES; Page++)
        Lookup[Page].PageAllocated = ((Page << MM_PAGE_SHIFT) >> 20) == 0x080 ? LoaderReserve : LoaderFree;
    for (Offset = 0; Offset < 4; Offset++)
        Run(Offset);
    RunHandoff(0x40000000UL, 0x40000000UL);
    RunHandoff(0x80000000UL, 0x80000000UL);
    RunHandoff(0x90000000UL, 0x90000000UL);
    return HOST_CHECK_DONE();
}
