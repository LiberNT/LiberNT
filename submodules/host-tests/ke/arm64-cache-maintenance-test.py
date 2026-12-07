# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies that ARM64 cache maintenance by VA covers every line and never invalidates data outside the range
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
import ke_timer_fixture as kt

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

root = pathlib.Path(args.root)
src = kt.Sources(args.root)
src.text['cpu.c'] = (root / 'ntos/ke/arm64/cpu.c').read_text()
src.text['gic_common.c'] = (root / 'ntos/hal/armcommon/gic/gic_common.c').read_text()
src.text['ke.h'] = (root / 'ntos/include/internal/arm64/ke.h').read_text()


def optional(file, name):
    return src.definition(file, name) if ('\n' + name + '(') in src.text[file] else ''


functions = (src.definition('ke.h', 'KiArm64GetCacheLineSizes') +
             optional('cpu.c', 'KiArm64CacheWritebackGranule') +
             optional('cpu.c', 'KiArm64GranuleInRange') +
             src.definition('cpu.c', 'KeInvalidateRangeAllCaches') +
             src.definition('cpu.c', 'KeFlushIoBuffers') +
             src.definition('gic_common.c', 'HalpArm64GetCacheLineSize') +
             src.definition('gic_common.c', 'HalpArm64InvalidateDcacheRange'))

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#define VOID void
#define _In_
#define _Out_
#define _Inout_
#define _In_opt_
#define FASTCALL
#define NTAPI
#define FORCEINLINE static inline
#define TRUE 1
#define FALSE 0
#define DPRINT1(...) ((void)0)
#define min(a, b) (((a) < (b)) ? (a) : (b))
typedef unsigned char BOOLEAN;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONG64, ULONGLONG;
typedef uintptr_t ULONG_PTR, SIZE_T, PFN_NUMBER, *PPFN_NUMBER;
typedef void *PVOID;

static unsigned Checks, Failures, Asserts;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s\n", __FILE__, __LINE__, #e); } } while (0)
#define EXPECT(e) do { if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s\n", __FILE__, __LINE__, #e); } } while (0)
#define ASSERT(e) do { if (!(e)) { Asserts++; printf("ASSERT %%s\n", #e); } } while (0)

#define PAGE_SIZE 4096
#define PAGE_SHIFT 12
#define MDL_MAPPED_TO_SYSTEM_VA 0x0001
#define MDL_SOURCE_IS_NONPAGED_POOL 0x0004
#define MDL_IO_SPACE 0x0800
#define NormalPagePriority 16
#define ADDRESS_AND_SIZE_TO_SPAN_PAGES(Va, Size) \
    ((ULONG)((((ULONG_PTR)(Va) & (PAGE_SIZE - 1)) + (Size) + PAGE_SIZE - 1) >> PAGE_SHIFT))
#define PFN_ALIAS_BASE 0x40000000ULL
#define MI_ARM64_PFN_TO_VA(Pfn) (PFN_ALIAS_BASE + ((ULONG_PTR)(Pfn) << PAGE_SHIFT))

typedef struct _MDL
{
    struct _MDL *Next;
    short Size;
    short MdlFlags;
    void *Process;
    PVOID MappedSystemVa;
    PVOID StartVa;
    ULONG ByteCount;
    ULONG ByteOffset;
} MDL, *PMDL;
#define MmGetMdlVirtualAddress(Mdl) ((PVOID)((char *)(Mdl)->StartVa + (Mdl)->ByteOffset))
#define MmGetMdlByteOffset(Mdl) ((Mdl)->ByteOffset)
#define MmGetMdlPfnArray(Mdl) ((PPFN_NUMBER)((Mdl) + 1))
static PVOID MmGetSystemAddressForMdlSafe(PMDL Mdl, int Priority) { (void)Priority; return Mdl->MappedSystemVa; }
static void MmUnmapLockedPages(PVOID Va, PMDL Mdl) { (void)Va; (void)Mdl; }

typedef struct _ARM64_CPU_FEATURES { ULONG DcacheLineSize; ULONG IcacheLineSize; } ARM64_CPU_FEATURES;
static ARM64_CPU_FEATURES Arm64CpuFeatures;
static ULONG KeLargestCacheLine __attribute__((unused)) = 128;
static ULONG KiDmaIoCoherency;
static ULONG HalpGicCacheLineSize;

#define L1 64
#define L2 128
#define CWG 128
static const ULONG64 Ctr = (5ULL << 24) | (4ULL << 16) | 4ULL;

enum { OpCivac, OpCvac, OpIvac, OpIvau, OpDsb, OpIsb };
typedef struct _OP { int Kind; ULONG_PTR Address; } OP;
static OP Ops[65536];
static unsigned OpCount;

static void Record(int Kind, ULONG_PTR Address)
{
    if (OpCount < sizeof(Ops) / sizeof(Ops[0]))
        Ops[OpCount++] = (OP){ Kind, Address };
}

static ULONG64 ReadSysreg(const char *Name)
{
    EXPECT(!strcmp(Name, "CTR_EL0"));
    return Ctr;
}

static int DcKind(const char *Name)
{
    if (!strcmp(Name, "CIVAC")) return OpCivac;
    if (!strcmp(Name, "CVAC")) return OpCvac;
    if (!strcmp(Name, "IVAC")) return OpIvac;
    EXPECT(!"unexpected DC operation");
    return -1;
}

static void IcOp(const char *Name, ULONG_PTR Address)
{
    EXPECT(!strcmp(Name, "IVAU"));
    Record(OpIvau, Address);
}

#define ARM64_READ_SYSREG(r) ReadSysreg(#r)
#define ARM64_DC(Op, Address) Record(DcKind(#Op), (ULONG_PTR)(Address))
#define ARM64_IC(Op, Address) IcOp(#Op, (ULONG_PTR)(Address))
#define ARM64_DSB(x) Record(OpDsb, 0)
#define ARM64_ISB() Record(OpIsb, 0)

%(functions)s

static int Covered(ULONG_PTR Line, ULONG Size, int Kind1, int Kind2, int Kind3)
{
    unsigned i;
    for (i = 0; i < OpCount; i++)
    {
        int Kind = Ops[i].Kind;
        if ((Kind == Kind1 || Kind == Kind2 || Kind == Kind3) && (Ops[i].Address & ~(ULONG_PTR)(Size - 1)) == Line)
            return 1;
    }
    return 0;
}

static unsigned Uncovered(ULONG_PTR Start, ULONG_PTR End, ULONG Size, int Kind1, int Kind2, int Kind3)
{
    ULONG_PTR Line;
    unsigned Missing = 0;
    for (Line = Start & ~(ULONG_PTR)(Size - 1); Line < End; Line += Size)
        Missing += !Covered(Line, Size, Kind1, Kind2, Kind3);
    return Missing;
}

static unsigned InvalidatesOutside(ULONG_PTR Start, ULONG_PTR End)
{
    unsigned i, Bad = 0;
    for (i = 0; i < OpCount; i++)
    {
        ULONG_PTR First = Ops[i].Address & ~(ULONG_PTR)(CWG - 1);
        if (Ops[i].Kind == OpIvac && (First < Start || First + CWG > End))
            Bad++;
    }
    return Bad;
}

static void TestInvalidateRange(ULONG_PTR Base, ULONG Length)
{
    unsigned i, LastDc = 0, FirstIc = 0, LastIc = 0, Between = 0;

    OpCount = 0;
    KeInvalidateRangeAllCaches((PVOID)Base, Length);
    CHECK(Uncovered(Base, Base + Length, L1, OpCivac, OpCivac, OpCivac) == 0);
    CHECK(Uncovered(Base, Base + Length, L2, OpCivac, OpCivac, OpCivac) == 0);
    CHECK(Uncovered(Base, Base + Length, L1, OpIvau, OpIvau, OpIvau) == 0);
    for (i = 0; i < OpCount; i++)
    {
        if (Ops[i].Kind == OpCivac)
            LastDc = i + 1;
        if (Ops[i].Kind == OpIvau)
        {
            if (!FirstIc)
                FirstIc = i + 1;
            LastIc = i + 1;
        }
    }
    CHECK(LastDc && FirstIc && LastDc < FirstIc);
    for (i = LastDc; FirstIc && i + 1 < FirstIc; i++)
        Between |= (Ops[i].Kind == OpDsb);
    CHECK(Between);
    CHECK(LastIc && OpCount >= LastIc + 2 && Ops[OpCount - 2].Kind == OpDsb && Ops[OpCount - 1].Kind == OpIsb);
}

static void TestFlushIoBuffers(ULONG Offset, ULONG Length, BOOLEAN Read, BOOLEAN UsePfns)
{
    struct { MDL Mdl; PFN_NUMBER Pfn[4]; } M;
    ULONG_PTR Start, End;

    memset(&M, 0, sizeof(M));
    M.Mdl.StartVa = (PVOID)(ULONG_PTR)0x7000000000ULL;
    M.Mdl.ByteOffset = Offset;
    M.Mdl.ByteCount = Length;
    M.Pfn[0] = 0x100;
    M.Pfn[1] = 0x101;
    M.Pfn[2] = 0x102;
    if (UsePfns)
    {
        Start = PFN_ALIAS_BASE + (0x100ULL << PAGE_SHIFT) + Offset;
    }
    else
    {
        M.Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA | MDL_IO_SPACE;
        M.Mdl.MappedSystemVa = (PVOID)(ULONG_PTR)(0xFFFF800000100000ULL + Offset);
        Start = (ULONG_PTR)M.Mdl.MappedSystemVa;
    }
    End = Start + Length;

    OpCount = 0;
    KeFlushIoBuffers(&M.Mdl, Read, TRUE);
    if (Read)
    {
        CHECK(Uncovered(Start, End, L1, OpIvac, OpCivac, OpCivac) == 0);
        CHECK(InvalidatesOutside(Start, End) == 0);
        if (Start & (CWG - 1))
            CHECK(Covered(Start & ~(ULONG_PTR)(L1 - 1), L1, OpCivac, OpCivac, OpCivac));
        if (Length >= 3 * CWG)
            CHECK(Covered((Start + CWG - 1) & ~(ULONG_PTR)(CWG - 1), L1, OpIvac, OpIvac, OpIvac));
    }
    else
    {
        CHECK(Uncovered(Start, End, L1, OpCvac, OpCvac, OpCvac) == 0);
    }
    CHECK(OpCount && Ops[OpCount - 1].Kind == OpDsb);
}

static void TestHalInvalidate(ULONG_PTR Base, SIZE_T Length)
{
    OpCount = 0;
    HalpArm64InvalidateDcacheRange((PVOID)Base, Length);
    CHECK(Uncovered(Base, Base + Length, L1, OpIvac, OpCivac, OpCivac) == 0);
    CHECK(InvalidatesOutside(Base, Base + Length) == 0);
    CHECK(Covered((Base + CWG - 1) & ~(ULONG_PTR)(CWG - 1), L1, OpIvac, OpIvac, OpIvac) || Length < 2 * CWG);
}

int main(void)
{
    TestInvalidateRange(0xFFFF800000200000ULL, 4096);
    TestInvalidateRange(0xFFFF800000200040ULL, 200);
    TestInvalidateRange(0xFFFF8000002000C0ULL, 64);
    TestFlushIoBuffers(0x40, 4096 + 256, TRUE, TRUE);
    TestFlushIoBuffers(0x40, 4096 + 256, FALSE, TRUE);
    TestFlushIoBuffers(0, 8192, TRUE, TRUE);
    TestFlushIoBuffers(0xC0, 1000, TRUE, FALSE);
    TestFlushIoBuffers(0xC0, 1000, FALSE, FALSE);
    TestHalInvalidate(0x40100040ULL, 4096);
    TestHalInvalidate(0x40100000ULL, 4096);
    TestHalInvalidate(0x40100080ULL, 64);
    Arm64CpuFeatures.DcacheLineSize = L1;
    Arm64CpuFeatures.IcacheLineSize = L1;
    TestInvalidateRange(0xFFFF800000200040ULL, 4096);
    TestFlushIoBuffers(0x40, 4096, TRUE, TRUE);
    CHECK(Asserts == 0);
    printf("arm64-cache-maintenance: %%u checks, %%u failures\n", Checks, Failures);
    return Failures != 0;
}
'''

text = fixture % {'functions': functions}

with tempfile.TemporaryDirectory(prefix='ke-cache-maintenance-') as tmp:
    path = pathlib.Path(tmp)
    c_file = path / 'test.c'
    bin_file = path / 'test'
    c_file.write_text(text)
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                    '-Wno-unused-parameter', str(c_file), '-o', str(bin_file)], check=True)
    result = subprocess.run([str(bin_file)], capture_output=True, text=True, timeout=60)
    print(result.stdout, end='')
    if result.stderr:
        print(result.stderr, end='', file=sys.stderr)
    if result.returncode != 0:
        raise SystemExit(result.returncode)
