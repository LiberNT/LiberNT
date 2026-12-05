#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A cache range flush uses the unordered line flush when the processor has it, fenced on both sides
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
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
source = (pathlib.Path(args.root) / 'ntos/ke/amd64/cpu.c').read_text()


def fail(what):
    print('FAIL ' + what)
    print('cache range flush: FAIL')
    sys.exit(1)


match = re.search(r'(?ms)^VOID\nFASTCALL\nKeInvalidateRangeAllCaches\(.*?^\}\n', source)
if match is None:
    fail('KeInvalidateRangeAllCaches found')
function = match.group(0)

fixture = r'''
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef void VOID, *PVOID;
typedef unsigned int ULONG, UINT32;
typedef uintptr_t ULONG_PTR;
typedef unsigned char BOOLEAN;
typedef char CHAR;
#define TRUE 1
#define FALSE 0
#define FASTCALL
#define _In_
typedef union { UINT32 AsUINT32[4]; struct { ULONG Eax, Ebx, Ecx, Edx; }; } CPU_INFO, *PCPU_INFO;
static int Failures;
#define ASSERT(e) do { if (!(e)) { printf("FAIL assertion %s\n", #e); Failures++; } } while (0)
static ULONG KeLargestCacheLine = 64;
static ULONG MaxLeaf, Leaf1Edx, Leaf7Ebx;
static int Ordered, Unordered, Wbinvd, Fences, FencesAfterLast, Events;
static ULONG_PTR FirstLine, LastLine;
static void KiCpuId(PCPU_INFO Info, ULONG Function)
{
    memset(Info, 0, sizeof(*Info));
    if (Function == 0)
        Info->Eax = MaxLeaf;
    else if (Function == 1)
        Info->Edx = Leaf1Edx;
}
static void KiCpuIdEx(PCPU_INFO Info, ULONG Function, ULONG SubFunction)
{
    memset(Info, 0, sizeof(*Info));
    if (Function == 7 && SubFunction == 0 && MaxLeaf >= 7)
        Info->Ebx = Leaf7Ebx;
}
static void Line(ULONG_PTR Address)
{
    if (Ordered + Unordered == 0)
        FirstLine = Address;
    LastLine = Address;
    FencesAfterLast = 0;
    if (Fences == 0)
        Failures++, printf("FAIL a line is flushed before the leading fence\n");
}
static void _mm_clflush(const void *Address) { Line((ULONG_PTR)Address); Ordered++; }
static void KiFlushCacheLineUnordered(PVOID Address) { Line((ULONG_PTR)Address); Unordered++; }
static void _mm_mfence(void) { Fences++; FencesAfterLast++; }
static void __wbinvd(void) { Wbinvd++; }
'''

checks = r'''
static int Checks;
#define CHECK(e, what) do { ++Checks; if (!(e)) { printf("FAIL %s\n", what); Failures++; } } while (0)

static void Run(ULONG Max, ULONG Edx, ULONG Ebx)
{
    MaxLeaf = Max;
    Leaf1Edx = Edx;
    Leaf7Ebx = Ebx;
    Ordered = Unordered = Wbinvd = Fences = FencesAfterLast = 0;
    KeInvalidateRangeAllCaches((PVOID)(ULONG_PTR)0x10020, 0x1000);
}

int main(void)
{
    Run(0x20, 1u << 19, 1u << 23);
    CHECK(Unordered == 65 && Ordered == 0, "a processor with the unordered flush flushes every line with it");
    CHECK(FirstLine == 0x10000 && LastLine == 0x11000, "the flush covers the lines the range touches");
    CHECK(FencesAfterLast == 1, "the unordered flushes are fenced before returning");

    Run(0x20, 1u << 19, 0);
    CHECK(Ordered == 65 && Unordered == 0, "without the unordered flush every line is flushed in order");

    Run(6, 1u << 19, 1u << 23);
    CHECK(Ordered == 65 && Unordered == 0, "a processor without leaf 7 flushes in order");

    Run(0x20, 0, 1u << 23);
    CHECK(Wbinvd == 1 && Ordered + Unordered == 0, "without a line flush the whole cache is written back");

    printf("cache range flush: %d checks, %d failed\n", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    c = pathlib.Path(tmp) / 'test.c'
    exe = pathlib.Path(tmp) / 'test'
    c.write_text(fixture + function + checks)
    build = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-fsanitize=address,undefined',
                            '-o', str(exe), str(c)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stderr)
        fail('the extracted code compiled')
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    if run.returncode != 0:
        print('cache range flush: FAIL')
        sys.exit(1)
print('cache range flush: PASS')
