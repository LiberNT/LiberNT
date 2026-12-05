# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies that the ARM64 ASID allocator uses 16-bit tags when the CPU has them and never lets a process hit another process's translations
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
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
trapc = (root / 'ntos/ke/arm64/trapc.c').read_text()
src.text['trapc.c'] = trapc

names = ('KiArm64ReserveUserAsidsLocked', 'KiArm64InitializeAsidSpace', 'KiArm64AcquireAsidLock', 'KiArm64ReleaseAsidLock',
         'KiArm64FlushLocalAsidGeneration', 'KiArm64ReserveAsidLocked', 'KiArm64AllocateAsidIndexLocked',
         'KiArm64RollAsidGenerationLocked', 'KiArm64SwitchAddressSpace')
missing = [name for name in names if '\n' + name + '(' not in trapc]
state = re.search(r'^#define KI_ARM64_ASID_MAX_COUNT .*?^static USHORT KiArm64ActiveAsid\[MAXIMUM_PROCESSORS\];\n', trapc, re.M | re.S)
seen = re.search(r'^static ULONG KiArm64AsidGenerationSeen\[MAXIMUM_PROCESSORS\];\nstatic BOOLEAN KiArm64AsidsDisabled;\n', trapc, re.M)
if missing or not state or not seen:
    print('FAIL trapc.c has no runtime-sized ASID allocator (%s)' % ', '.join(missing or ['state']))
    sys.exit(1)
functions = ''.join(src.definition('trapc.c', name) for name in names)

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN, UCHAR;
typedef unsigned short USHORT;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef uint64_t ULONG64, ULONGLONG;
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define MAXIMUM_PROCESSORS 8
#define CPUS 4
#define CPU_AUDIT_ASID 0
#define YieldProcessor() ((void)0)
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define ARM64_READ_SYSREG(r) 0ULL
#define ARM64_WRITE_SYSREG(r, v) ((void)(v))
#define ARM64_DAIFSET(v) ((void)0)
#define ARM64_DSB(x) ((void)0)
#define ARM64_ISB() ((void)0)
#define ARM64_TLBI_ALL(op) LocalFlush()

static unsigned Asserts;
#define ASSERT(e) do { if (!(e)) { Asserts++; if (Asserts < 5) printf("ASSERT %%s\n", #e); } } while (0)

typedef struct _KPROCESS { ULONG Asid; ULONG Id; } KPROCESS, *PKPROCESS;

static ULONG Current;
static BOOLEAN KiCpuAuditActive;
static ULONGLONG KiCpuAuditClock(void) { return 0; }
static void KiCpuAuditEvent(int a, int b, ULONGLONG c, ULONGLONG d) { (void)a; (void)b; (void)c; (void)d; }
static LONG InterlockedCompareExchange(volatile LONG *Target, LONG Exchange, LONG Comparand)
{ LONG Old = *Target; if (Old == Comparand) *Target = Exchange; return Old; }
static LONG InterlockedExchange(volatile LONG *Target, LONG Value) { LONG Old = *Target; *Target = Value; return Old; }
static ULONG KeGetCurrentProcessorNumber(void) { return Current; }

/* CPUs 2n and 2n+1 share a TLB, as SMT siblings may. Owner[tlb][asid] is the process whose
   translations that tag holds there (0 = none). */
#define TLB(Cpu) ((Cpu) / 2)
static ULONG Owner[CPUS / 2][1 << 16];
static ULONG InstalledAsid[CPUS], MaxAsid, Aliases, FullFlushes, LocalFlushes, OddAsids;
static PKPROCESS InstalledProcess[CPUS];

static void LocalFlush(void) { memset(Owner[TLB(Current)], 0, sizeof(Owner[TLB(Current)])); LocalFlushes++; }
static void KiArm64WriteUserTtbr(ULONGLONG User, ULONGLONG Kernel, USHORT Asid, BOOLEAN FlushAll)
{
    (void)User; (void)Kernel;
    if (FlushAll) { memset(Owner, 0, sizeof(Owner)); FullFlushes++; }
    InstalledAsid[Current] = Asid;
    if (Asid > MaxAsid) MaxAsid = Asid;
    if (Asid & 1) OddAsids++;
}
static void Run(ULONG Cpu)
{
    ULONG Asid = InstalledAsid[Cpu];
    PKPROCESS Process = InstalledProcess[Cpu];
    if (Asid == 0 || Process == NULL) return;
    if (Owner[TLB(Cpu)][Asid] != 0 && Owner[TLB(Cpu)][Asid] != Process->Id) Aliases++;
    Owner[TLB(Cpu)][Asid] = Process->Id;
}

%(state)s
%(seen)s
%(functions)s

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s\n", __FILE__, __LINE__, #e); } } while (0)

static void Reset2(ULONG Bits, BOOLEAN Kva);

static void Reset(ULONG Bits)
{
    Reset2(Bits, FALSE);
}

static void Reset2(ULONG Bits, BOOLEAN Kva)
{
    memset(KiArm64AsidBitmap, 0, sizeof(KiArm64AsidBitmap));
    KiArm64AsidBitmap[0] = 1;
    memset(KiArm64ActiveAsid, 0, sizeof(KiArm64ActiveAsid));
    memset(KiArm64AsidGenerationSeen, 0, sizeof(KiArm64AsidGenerationSeen));
    memset(Owner, 0, sizeof(Owner));
    memset(InstalledAsid, 0, sizeof(InstalledAsid));
    memset(InstalledProcess, 0, sizeof(InstalledProcess));
    KiArm64AsidCount = 1UL << 8;
    KiArm64AsidGeneration = 1UL << 8;
    KiArm64NextAsid = 1;
    KiArm64AsidsDisabled = FALSE;
    KiArm64KvaShadow = Kva;
    MaxAsid = Aliases = FullFlushes = LocalFlushes = OddAsids = 0;
    KiArm64InitializeAsidSpace(Bits);
}

static BOOLEAN Switch(ULONG Cpu, PKPROCESS Process)
{
    BOOLEAN Tagged;
    Current = Cpu;
    Tagged = KiArm64SwitchAddressSpace(Process, 0x1000, 0x2000);
    InstalledProcess[Cpu] = Process;
    Run(Cpu);
    return Tagged;
}

static unsigned long long Rng = 88172645463325252ULL;
static ULONG Random(ULONG Limit) { Rng ^= Rng << 13; Rng ^= Rng >> 7; Rng ^= Rng << 17; return (ULONG)(Rng %% Limit); }

static void Churn2(ULONG Bits, ULONG Live, ULONG Creations, ULONG Switches, BOOLEAN Kva)
{
    PKPROCESS Processes = calloc(Live, sizeof(KPROCESS));
    ULONG NextId = 1, i, Created = 0;

    Reset2(Bits, Kva);
    for (i = 0; i < Live; i++) Processes[i].Id = NextId++;
    for (i = 0; i < Switches; i++)
    {
        ULONG Slot = Random(Live);
        if (Random(2) == 0)
        {
            Run(Random(CPUS));
            continue;
        }
        if (Created < Creations && Random(2) == 0)
        {
            for (ULONG Cpu = 0; Cpu < CPUS; Cpu++)
                if (InstalledProcess[Cpu] == &Processes[Slot]) Slot = (Slot + 1) %% Live;
            for (ULONG Cpu = 0; Cpu < CPUS; Cpu++)
                if (InstalledProcess[Cpu] == &Processes[Slot]) goto Busy;
            memset(&Processes[Slot], 0, sizeof(KPROCESS));
            Processes[Slot].Id = NextId++;
            Created++;
        }
Busy:
        Switch(Random(CPUS), &Processes[Slot]);
    }
    free(Processes);
}

static void Churn(ULONG Bits, ULONG Live, ULONG Creations, ULONG Switches)
{
    Churn2(Bits, Live, Creations, Switches, FALSE);
}

int main(void)
{
    static KPROCESS Many[1000];
    ULONG i, Distinct = 1;

    Reset(16);
    CHECK(KiArm64AsidCount == 65536 && KiArm64AsidGeneration == 65536);
    for (i = 0; i < 1000; i++) { Many[i].Id = i + 1; CHECK(Switch(i %% CPUS, &Many[i])); }
    for (i = 1; i < 1000; i++) Distinct += (Many[i].Asid & 0xFFFF) != (Many[i - 1].Asid & 0xFFFF);
    CHECK(Distinct == 1000);
    CHECK(KiArm64AsidGeneration == 65536);
    CHECK(MaxAsid >= 1000);
    CHECK(LocalFlushes == CPUS && FullFlushes == 0);
    for (i = 0; i < 1000; i++) CHECK(Switch((i + 1) %% CPUS, &Many[i]) && Aliases == 0);
    CHECK(KiArm64AsidGeneration == 65536 && LocalFlushes == CPUS);

    Reset(8);
    CHECK(KiArm64AsidCount == 256);
    memset(Many, 0, sizeof(Many));
    for (i = 0; i < 1000; i++) { Many[i].Id = i + 1; Switch(i %% CPUS, &Many[i]); }
    CHECK(MaxAsid <= 255);
    CHECK(KiArm64AsidGeneration > 256);
    CHECK(Aliases == 0 && FullFlushes == 0);

    {
        static KPROCESS Sibling, Fill[255], Rolling;
        Reset(8);
        Sibling.Id = 9001;
        Switch(1, &Sibling);
        for (i = 0; i < 254; i++) { Fill[i].Id = 9100 + i; Switch(2, &Fill[i]); }
        CHECK(KiArm64AsidGeneration == 256);
        Rolling.Id = 9002;
        Switch(0, &Rolling);
        CHECK(KiArm64AsidGeneration == 512);
        CHECK((Rolling.Asid & 0xFF) != (Sibling.Asid & 0xFF));
        Run(1);
        CHECK(Aliases == 0);
    }

    Churn(8, 600, 5000, 80000);
    CHECK(Aliases == 0 && !KiArm64AsidsDisabled);
    CHECK(KiArm64AsidGeneration > 256 && MaxAsid <= 255);

    Churn(16, 3000, 140000, 1200000);
    CHECK(Aliases == 0 && !KiArm64AsidsDisabled);
    CHECK(KiArm64AsidGeneration >= 3 * 65536);
    CHECK(MaxAsid > 255 && FullFlushes == 0);

    Reset2(8, TRUE);
    memset(Many, 0, sizeof(Many));
    for (i = 0; i < 300; i++) { Many[i].Id = i + 1; Switch(i %% CPUS, &Many[i]); }
    CHECK(OddAsids == 0 && MaxAsid <= 254);
    CHECK(KiArm64AsidGeneration > 256);
    CHECK(Aliases == 0);

    Churn2(8, 600, 5000, 80000, TRUE);
    CHECK(Aliases == 0 && OddAsids == 0 && !KiArm64AsidsDisabled);
    Churn2(16, 3000, 70000, 600000, TRUE);
    CHECK(Aliases == 0 && OddAsids == 0 && KiArm64AsidGeneration >= 3 * 65536 && MaxAsid > 255);

    CHECK(Asserts == 0);
    printf("arm64-asid-allocator: %%u checks, %%u failures\n", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory(prefix='arm64-asid-allocator-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture % {'state': state.group(0), 'seen': seen.group(0), 'functions': functions})
    subprocess.run([args.cc, '-std=gnu11', '-O2', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                    '-Wno-unused-but-set-variable', str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    result = subprocess.run([str(path / 'test')], capture_output=True, text=True, timeout=120)
    print(result.stdout, end='')
    sys.exit(result.returncode)
