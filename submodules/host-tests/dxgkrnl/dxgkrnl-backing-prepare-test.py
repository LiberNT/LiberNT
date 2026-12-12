#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     New allocation backing is zeroed and flushed only where the memory manager and a snooping GPU leave it to VidMm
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
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/vidmm.c').read_text()


def fail(what):
    print('FAIL ' + what)
    print('backing prepare: FAIL')
    sys.exit(1)


def function(name):
    m = re.search(r'(?ms)^(?:static\s+)?(?:VOID|BOOLEAN)\n' + name + r'\(.*?^\}\n', source)
    return m.group(0) if m else ''


flush = function('DxgkpVidMmFlushCpuCache')
if not flush:
    fail('DxgkpVidMmFlushCpuCache found')
block = re.search(r'(?ms)^        Alloc->SystemMemory = DxgkpVidMmAllocateBacking\(Alloc, AllocSize\);\n'
                  r'(.*?)\n        if \(!Placed\)\n', source)
if block is None:
    fail('the backing step of the tracked allocation found')
helpers = function('DxgkpVidMmGpuSnoopsCachedBacking') + function('DxgkpVidMmPrepareBacking')

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef void VOID, *PVOID;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned int ULONG;
typedef int NTSTATUS;
typedef size_t SIZE_T;
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_reads_bytes_(n)
#define MAXULONG 0xFFFFFFFFu
#define min(a, b) ((a) < (b) ? (a) : (b))
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define DPRINT1(...) ((void)0)
static int Failures;
#define ASSERT(e) do { if (!(e)) { printf("FAIL assertion %s\n", #e); Failures++; } } while (0)
typedef struct { ULONG ByteCount; } MDL, *PMDL;
#define MmGetMdlByteCount(m) ((m)->ByteCount)
typedef struct { union { struct { unsigned CacheCoherent : 1; }; unsigned Value; } Flags; } DXGKRNL_SEGMENT, *PDXGKRNL_SEGMENT;
typedef struct { BOOLEAN GpuMmuCapsValid; struct { unsigned CacheCoherentMemorySupported : 1; } GpuMmuCaps;
                 PVOID Segments; ULONG SegmentCount; } DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
#define ADAPTER_SEGMENTS(Adapter) ((PDXGKRNL_SEGMENT)(Adapter)->Segments)
typedef struct { PVOID SystemMemory; PMDL SysMemPagesMdl; BOOLEAN Cached; PDXGKRNL_ADAPTER Adapter; ULONG SegmentId; }
    DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
static SIZE_T Zeroed, Flushed;
#define RtlZeroMemory(d, n) (memset((d), 0, (n)), Zeroed += (n))
static void KeInvalidateRangeAllCaches(PVOID Address, ULONG Length) { (void)Address; Flushed += Length; }
static BOOLEAN FromPages;
static MDL PagesMdl;
/* The memory manager hands out zero-filled pages; contiguous memory and pool come back as they were. */
static PVOID DxgkpVidMmAllocateBacking(PDXGKVMM_ALLOCATION Allocation, SIZE_T Bytes)
{
    PUCHAR Memory = malloc(Bytes);
    memset(Memory, FromPages ? 0 : 0xCD, Bytes);
    PagesMdl.ByteCount = (ULONG)Bytes;
    Allocation->SysMemPagesMdl = FromPages ? &PagesMdl : NULL;
    return Memory;
}
'''

checks = r'''
static NTSTATUS PrepareTracked(PDXGKVMM_ALLOCATION Alloc, SIZE_T AllocSize)
{
    NTSTATUS Status = 0;
    Alloc->SystemMemory = DxgkpVidMmAllocateBacking(Alloc, AllocSize);
BLOCK
    return Status;
FailTrackedAllocation:
    return Status;
}

static int Checks;
#define CHECK(e, what) do { ++Checks; if (!(e)) { printf("FAIL %s\n", what); Failures++; } } while (0)
#define SIZE (256 * 1024)

static void Run(BOOLEAN Pages, BOOLEAN Cached, BOOLEAN CapsValid, BOOLEAN GpuCoherent, ULONG SegmentId, BOOLEAN SegmentCoherent,
                SIZE_T WantZeroed, SIZE_T WantFlushed, const char *What)
{
    DXGKRNL_SEGMENT Segment = { { { 0 } } };
    DXGKRNL_ADAPTER Adapter = { 0 };
    DXGKVMM_ALLOCATION Alloc = { 0 };
    SIZE_T Index;
    int Clean = 1;
    char Line[256];

    Segment.Flags.CacheCoherent = SegmentCoherent;
    Adapter.GpuMmuCapsValid = CapsValid;
    Adapter.GpuMmuCaps.CacheCoherentMemorySupported = GpuCoherent;
    Adapter.Segments = &Segment;
    Adapter.SegmentCount = 1;
    Alloc.Adapter = &Adapter;
    Alloc.Cached = Cached;
    Alloc.SegmentId = SegmentId;
    FromPages = Pages;
    Zeroed = Flushed = 0;
    CHECK(PrepareTracked(&Alloc, SIZE) == 0 && Alloc.SystemMemory != NULL, "the backing is allocated");
    for (Index = 0; Index < SIZE; Index++)
        Clean &= ((PUCHAR)Alloc.SystemMemory)[Index] == 0;
    snprintf(Line, sizeof(Line), "%s: the backing reads as zeroes", What);
    CHECK(Clean, Line);
    snprintf(Line, sizeof(Line), "%s: zeroed %zu bytes again, expected %zu", What, Zeroed, WantZeroed);
    CHECK(Zeroed == WantZeroed, Line);
    snprintf(Line, sizeof(Line), "%s: flushed %zu bytes, expected %zu", What, Flushed, WantFlushed);
    CHECK(Flushed == WantFlushed, Line);
    free(Alloc.SystemMemory);
}

int main(void)
{
    Run(TRUE, FALSE, TRUE, TRUE, 0, FALSE, 0, 0, "write-combined pages");
    Run(TRUE, TRUE, TRUE, TRUE, 0, FALSE, 0, 0, "cached pages behind a snooping GPU MMU");
    Run(TRUE, TRUE, TRUE, TRUE, 1, TRUE, 0, 0, "cached pages in a cache-coherent segment");
    Run(TRUE, TRUE, TRUE, FALSE, 0, FALSE, 0, SIZE, "cached pages behind a GPU MMU that does not snoop");
    Run(TRUE, TRUE, FALSE, FALSE, 0, FALSE, 0, SIZE, "cached pages without GPU MMU caps");
    Run(TRUE, TRUE, TRUE, TRUE, 1, FALSE, 0, SIZE, "cached pages in a segment that is not cache coherent");
    Run(FALSE, FALSE, TRUE, TRUE, 0, FALSE, SIZE, SIZE, "write-combined contiguous memory");
    Run(FALSE, TRUE, TRUE, TRUE, 0, FALSE, SIZE, SIZE, "cached pool");
    printf("backing prepare: %d checks, %d failed\n", Checks, Failures);
    return Failures != 0;
}
'''
checks = checks.replace('BLOCK', block.group(1))

with tempfile.TemporaryDirectory() as tmp:
    c = pathlib.Path(tmp) / 'test.c'
    exe = pathlib.Path(tmp) / 'test'
    c.write_text(fixture + flush + helpers + checks)
    build = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-Wno-unused-label',
                            '-fsanitize=address,undefined', '-o', str(exe), str(c)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stderr)
        fail('the extracted code compiled')
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    if run.returncode != 0:
        print('backing prepare: FAIL')
        sys.exit(1)
print('backing prepare: PASS')
