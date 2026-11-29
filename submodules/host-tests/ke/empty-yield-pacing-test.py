# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies that empty yields are paced only once a yield spin outlasts the free window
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
src.text['schedule.c'] = (root / 'ntos/ke/schedule.c').read_text()
arch = (root / 'ntos/include/internal/arm64/ke.h').read_text()


def define(text, name):
    return int(re.search(r'^#define ' + name + r' (\d+)\s*$', text, re.M).group(1))


free_ns = define(src.text['schedule.c'], 'KI_EMPTY_YIELD_FREE_NS')
gap_ns = define(src.text['schedule.c'], 'KI_EMPTY_YIELD_GAP_NS')
stall_ns = define(arch, 'KI_EMPTY_YIELD_STALL_NS')

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define VOID void
#define _In_
#define DISPATCH_LEVEL 2
#define KE_MAXIMUM_PROCESSORS 64
#define KI_EMPTY_YIELD_FREE_NS %(free)d
#define KI_EMPTY_YIELD_GAP_NS %(gap)d
#define KI_EMPTY_YIELD_STALL_NS %(stall)d

typedef unsigned char KIRQL;
typedef unsigned long ULONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct _KTHREAD { int Id; } KTHREAD, *PKTHREAD;
typedef struct _KPRCB { ULONG Number; } KPRCB, *PKPRCB;

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s\n", __FILE__, __LINE__, #e); } } while (0)
#define ASSERT(e) do { if (!(e)) { printf("ASSERT %%s:%%d %%s\n", __FILE__, __LINE__, #e); abort(); } } while (0)

static LONGLONG Clock, Frequency;
static PKPRCB CurrentPrcb;
static PKTHREAD CurrentThread;

static KIRQL KeGetCurrentIrql(void) { return DISPATCH_LEVEL; }
static PKPRCB KeGetCurrentPrcb(void) { return CurrentPrcb; }
static PKTHREAD KeGetCurrentThread(void) { return CurrentThread; }
static LARGE_INTEGER KeQueryPerformanceCounter(PLARGE_INTEGER Freq)
{
    LARGE_INTEGER Now = { Clock };
    if (Freq)
        Freq->QuadPart = Frequency;
    return Now;
}

%(typedef)s
%(slots)s
%(track)s

static LONGLONG Ns(LONGLONG Value) { return Value * Frequency / 1000000000LL; }
static LONGLONG ToNs(LONGLONG Ticks) { return Ticks * 1000000000LL / Frequency; }

static ULONGLONG Yield(PKPRCB Prcb, PKTHREAD Thread, LONGLONG CostNs)
{
    ULONGLONG Stall;

    CurrentPrcb = Prcb;
    CurrentThread = Thread;
    Clock += Ns(CostNs);
    Stall = KiTrackEmptyYield(Prcb, Thread);
    Clock += (LONGLONG)Stall;
    return Stall;
}

static void Run(LONGLONG Hz, LONGLONG CostNs)
{
    KPRCB P0 = { 0 }, P1 = { 1 };
    KTHREAD A = { 1 }, B = { 2 };
    LONGLONG Start, Spin, CostTicks, FreeTicks;
    ULONG Free = 0, Paced = 0, i;
    ULONGLONG Stall, Expected;

    Frequency = Hz;
    Clock = Ns(1000000);
    for (i = 0; i < KE_MAXIMUM_PROCESSORS; i++)
        KiEmptyYields[i].Thread = NULL;
    Expected = ((ULONGLONG)Frequency * KI_EMPTY_YIELD_STALL_NS + 999999999ULL) / 1000000000ULL;
    CostTicks = Ns(CostNs);
    FreeTicks = (LONGLONG)(((ULONGLONG)Frequency * KI_EMPTY_YIELD_FREE_NS + 999999999ULL) / 1000000000ULL);
    CHECK(CostTicks > 0 && FreeTicks > 2 * CostTicks);

    for (i = 0; (LONGLONG)(i + 1) * CostTicks < FreeTicks; i++)
        CHECK(Yield(&P0, &A, CostNs) == 0);

    Clock += Ns(KI_EMPTY_YIELD_GAP_NS * 4);
    Start = Clock;
    for (i = 0; i < 256; i++)
    {
        Stall = Yield(&P0, &A, CostNs);
        CHECK(Stall == 0 || Stall == Expected);
        if (Stall == 0)
        {
            CHECK(Paced == 0);
            Free++;
        }
        else
        {
            Paced++;
        }
    }
    Spin = ToNs(Clock - Start);
    CHECK(Free == (ULONG)((FreeTicks + CostTicks - 1) / CostTicks));
    CHECK(Paced == 256 - Free);
    CHECK(Spin >= 70000);

    CHECK(Yield(&P0, &A, CostNs) == Expected);
    Clock += Ns(KI_EMPTY_YIELD_GAP_NS * 2);
    CHECK(Yield(&P0, &A, CostNs) == 0);

    for (i = 0; i < 200; i++)
        Yield(&P0, &A, CostNs);
    CHECK(Yield(&P0, &A, CostNs) == Expected);
    CHECK(Yield(&P0, &B, CostNs) == 0);
    CHECK(Yield(&P1, &A, CostNs) == 0);

    printf("%%lld Hz, %%lld ns yields: %%lu free, %%lu paced, 256 yields span %%lld us\n",
           (long long)Hz, (long long)CostNs, Free, Paced, (long long)(Spin / 1000));
}

int main(void)
{
    Run(24000000, 150);
    Run(1000000000, 150);
    Run(1000000000, 60);
    Run(1000000000, 53);
    Run(62500000, 90);
    printf("empty-yield-pacing: %%u checks, %%u failures\n", Checks, Failures);
    return Failures != 0;
}
'''

slots = re.search(r'^static KI_EMPTY_YIELD KiEmptyYields\[KE_MAXIMUM_PROCESSORS\];$', src.text['schedule.c'], re.M).group(0)
track = src.definition('schedule.c', 'KiTrackEmptyYield')
typedef = src.typedef('schedule.c', 'KI_EMPTY_YIELD')
text = fixture % {'free': free_ns, 'gap': gap_ns, 'stall': stall_ns, 'typedef': typedef, 'slots': slots, 'track': track}

with tempfile.TemporaryDirectory(prefix='ke-empty-yield-') as tmp:
    path = pathlib.Path(tmp)
    c_file = path / 'test.c'
    bin_file = path / 'test'
    c_file.write_text(text)
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                    str(c_file), '-o', str(bin_file)], check=True)
    result = subprocess.run([str(bin_file)], capture_output=True, text=True, timeout=60)
    print(result.stdout, end='')
    if result.stderr:
        print(result.stderr, end='', file=sys.stderr)
    if result.returncode != 0:
        raise SystemExit(result.returncode)
