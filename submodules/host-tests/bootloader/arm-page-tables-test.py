# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verifies the ARMv7 loader's short-descriptor tables with a hardware-style walk (ARM ARM B3.5)
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

root = pathlib.Path(args.root)
osl = (root / 'bootloader/arch/arm/archosl.c').read_text()
arc = (root / 'sdk/include/libernt/arc/arc.h').read_text()


def definition(source, name):
    index = source.index('\n' + name + '(')
    start = index
    while True:
        line_start = source.rfind('\n', 0, start) + 1
        line = source[line_start:start].strip()
        if line == '' or line.endswith('*/') or line.endswith(';') or line.endswith('}') or line.startswith('#'):
            break
        start = line_start - 1
    start = start + 1 if source[start] == '\n' else start
    depth = 1
    end = source.index('{', index) + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'


names = ('ArmIsRamType', 'ArmAllocateTable', 'ArmGetLeaf', 'ArmMapPages', 'ArmAllocateTables', 'ArmMapIdentity')
defines = re.search(r'^#define ARM_PTE_XN .*?^#define ARM_EXTRA_TABLES .*?\n', osl, re.M | re.S)
state = re.search(r'^typedef struct _ARM_LOADER_STATE\n.*?^} ARM_LOADER_STATE;\n', osl, re.M | re.S)
kseg0 = re.search(r'^#define ARM_LOADER_KSEG0_BASE .*?^#define ARM_LOADER_KSEG0_SIZE .*?\n', arc, re.M | re.S)
missing = [name for name in names if '\n' + name + '(' not in osl]
if missing or not defines or not state or not kseg0:
    print('FAIL archosl.c has no short-descriptor table builder (%s)' % ', '.join(missing or ['definitions']))
    sys.exit(1)

# The loader runs with 32-bit pointers; the host keeps its tables in an arena and translates at the two casts.
functions = ''.join(definition(osl, name) for name in names)
casts = (('(PULONG)(ULONG_PTR)(', '(PULONG)Host('), ('(ULONG_PTR)Table', 'Guest(Table)'))
for old, new in casts:
    if old not in functions:
        print('FAIL archosl.c no longer converts table addresses with %s' % old)
        sys.exit(1)
    functions = functions.replace(old, new)

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN, UCHAR;
typedef uint32_t ULONG, *PULONG, PFN_NUMBER;
typedef uint64_t ULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef void *PVOID;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define MM_PAGE_SHIFT 12
#define MM_PAGE_SIZE 0x1000
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define ALIGN_UP_POINTER_BY(p, a) ((PVOID)(((ULONG_PTR)(p) + (a) - 1) & ~(ULONG_PTR)((a) - 1)))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))

static unsigned Asserts;
#define ASSERT(e) do { if (!(e)) { Asserts++; if (Asserts < 10) printf("ASSERT %%s\n", #e); } } while (0)

typedef enum { LoaderFree, LoaderMemoryData, LoaderReserve, LoaderBad, LoaderMaximum } TYPE_OF_MEMORY;
typedef struct { TYPE_OF_MEMORY MemoryType; PFN_NUMBER BasePage; PFN_NUMBER PageCount; } FREELDR_MEMORY_DESCRIPTOR, *PFREELDR_MEMORY_DESCRIPTOR;
typedef struct { TYPE_OF_MEMORY PageAllocated; } PAGE_LOOKUP_TABLE_ITEM, *PPAGE_LOOKUP_TABLE_ITEM;

#define GUEST_BASE 0x40000000UL
#define RAM_PAGES 0x10000UL
#define ARENA_PAGES 128
static UCHAR *Arena;
static ULONG ArenaOffset;

static ULONG Guest(PVOID Pointer)
{
    ULONG_PTR Offset = (ULONG_PTR)Pointer - (ULONG_PTR)Arena;
    if (Offset >= ARENA_PAGES * MM_PAGE_SIZE) { printf("FAIL table %%p outside the arena\n", Pointer); exit(1); }
    return (ULONG)(GUEST_BASE + Offset);
}

static PVOID Host(ULONG Address)
{
    if (Address < GUEST_BASE || Address - GUEST_BASE >= ARENA_PAGES * MM_PAGE_SIZE)
    {
        printf("FAIL table address 0x%%08X outside the pool\n", Address);
        exit(1);
    }
    return Arena + (Address - GUEST_BASE);
}

static FREELDR_MEMORY_DESCRIPTOR Map[] = { { LoaderFree, GUEST_BASE >> MM_PAGE_SHIFT, RAM_PAGES } };
static PAGE_LOOKUP_TABLE_ITEM Lookup[RAM_PAGES];
static PFN_NUMBER MmLowestPhysicalPage = GUEST_BASE >> MM_PAGE_SHIFT;

static PFREELDR_MEMORY_DESCRIPTOR FwGetMemoryMap(ULONG *Count) { *Count = 1; return Map; }
static PPAGE_LOOKUP_TABLE_ITEM MmGetMemoryMap(PFN_NUMBER *Count) { *Count = RAM_PAGES; return Lookup; }
static PVOID ArmAllocateResident(SIZE_T Size, TYPE_OF_MEMORY Type)
{
    (void)Type;
    if (ArenaOffset + Size > ARENA_PAGES * MM_PAGE_SIZE) return NULL;
    memset(Arena + ArenaOffset, 0, Size);
    return Arena + ArenaOffset;
}

%(kseg0)s
%(defines)s
%(state)s
static ARM_LOADER_STATE ArmLoader;
%(functions)s

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; if (Failures < 20) printf("FAIL %%s:%%d %%s\n", __FILE__, __LINE__, #e); } } while (0)

/* Short-descriptor walk with TTBCR.N = 0 (ARM ARM B3.5.4): 0 = fault, else the descriptor that maps Va. */
static ULONG Walk(ULONG Va, ULONG *Pa)
{
    PULONG Root = (PULONG)Host(Guest(ArmLoader.Root));
    ULONG First = Root[Va >> 20], Second;

    if ((First & 3) == 2) { *Pa = (First & 0xFFF00000) | (Va & 0xFFFFF); return First; }
    if ((First & 3) != 1) return 0;
    Second = ((PULONG)Host(First & 0xFFFFFC00))[(Va >> 12) & 0xFF];
    if (!(Second & 2)) return 0;
    *Pa = (Second & 0xFFFFF000) | (Va & 0xFFF);
    return Second;
}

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

int main(void)
{
    ULONG Offset, Page;

    if (posix_memalign((void **)&Arena, 0x10000, ARENA_PAGES * MM_PAGE_SIZE)) return 2;
    for (Page = 0; Page < RAM_PAGES; Page++)
        Lookup[Page].PageAllocated = ((Page << MM_PAGE_SHIFT) >> 20) == 0x080 ? LoaderReserve : LoaderFree;
    for (Offset = 0; Offset < 4; Offset++) Run(Offset);
    printf("%%s: %%u checks, %%u failures\n", Failures ? "FAIL" : "PASS", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    temp = pathlib.Path(temp)
    (temp / 'test.c').write_text(fixture % {
        'kseg0': kseg0.group(0),
        'defines': defines.group(0),
        'state': state.group(0),
        'functions': functions,
    })
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Werror', '-Wno-unused-function', '-Wno-unused-macros',
                    str(temp / 'test.c'), '-o', str(temp / 'test')], check=True)
    result = subprocess.run([str(temp / 'test')], capture_output=True, text=True)
    sys.stdout.write(result.stdout)
    sys.exit(result.returncode)
