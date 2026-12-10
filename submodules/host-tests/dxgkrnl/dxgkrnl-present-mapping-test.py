#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A virtual present addresses an allocation through the user-mode driver's own mapping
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
root = pathlib.Path(args.root)
gpuva = (root / 'drivers/directx/dxgkrnl/gpuva.c').read_text()
vidmm = (root / 'drivers/directx/dxgkrnl/vidmm.c').read_text()
failures = 0


def check(condition, what):
    global failures
    if not condition:
        print('FAIL ' + what)
        failures += 1


lookup = re.search(r'(?ms)^BOOLEAN\nDxgkGpuVaFindAllocationMapping\(.*?^\}\n', gpuva)
check(lookup is not None, 'DxgkGpuVaFindAllocationMapping found')
source = lookup.group(0) if lookup else ''
deferred = 'CreationAddress' in source[:source.find(')')]

mapper = re.search(r'(?ms)^DxgkVidMmMapVirtualPresentAllocation\(.*?^\}\n', vidmm)
check(mapper is not None, 'DxgkVidMmMapVirtualPresentAllocation found')
check(mapper is not None and 'Allocation->CreationGpuVirtualAddress' in mapper.group(0),
      'the present mapper names the mapping dxgkrnl made at creation')
create = re.search(r'pAllocationInfo2\[MapIndex\]\.GpuVirtualAddress =\s*GpuVirtualAddress;', vidmm)
check(create is not None, 'creation reports its mapping')
check(re.search(r'Allocation->CreationGpuVirtualAddress = GpuVirtualAddress;', vidmm) is not None,
      'creation records the mapping it made on the allocation')

call = 'DxgkGpuVaFindAllocationMapping(&Process, Handle, Size, CreationAddress, &Address)' if deferred else \
       'DxgkGpuVaFindAllocationMapping(&Process, Handle, Size, &Address)'

fixture = r'''
#include <stdio.h>
#include <stddef.h>
typedef unsigned char BOOLEAN;
typedef unsigned int UINT;
typedef unsigned long long ULONGLONG;
typedef ULONGLONG D3DGPU_VIRTUAL_ADDRESS;
typedef void *HANDLE;
#define TRUE 1
#define FALSE 0
#define NULL ((void *)0)
#define _In_
#define _Out_
#define PAGED_CODE()
#define ASSERT(x) do { if (!(x)) { printf("FAIL assertion %s\n", #x); AssertFailures++; } } while (0)
static int AssertFailures;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
typedef struct { int Held; } FAST_MUTEX;
static void ExAcquireFastMutex(FAST_MUTEX *M) { M->Held++; }
static void ExReleaseFastMutex(FAST_MUTEX *M) { M->Held--; }
typedef enum { GpuVaStateFree = 0, GpuVaStateReserved = 1, GpuVaStateMapped = 2 } DXGKRNL_GPUVA_STATE;
typedef struct { int Unused; } DXGKRNL_GPUVA_BINDING;
typedef struct { UINT Write : 1, Execute : 1, Zero : 1, NoAccess : 1, SystemUseOnly : 1; } PROTECTION;
typedef struct _DXGKRNL_GPUVA_RANGE
{
    D3DGPU_VIRTUAL_ADDRESS GpuVirtualAddress;
    ULONGLONG SizeInBytes;
    DXGKRNL_GPUVA_STATE State;
    HANDLE hAllocation;
    DXGKRNL_GPUVA_BINDING *Binding;
    ULONGLONG AllocationOffset;
    PROTECTION Protection;
    LIST_ENTRY RangeListEntry;
} DXGKRNL_GPUVA_RANGE, *PDXGKRNL_GPUVA_RANGE;
typedef struct _DXGKRNL_PROCESS { FAST_MUTEX GpuVaLock; LIST_ENTRY GpuVaRangeList; } DXGKRNL_PROCESS, *PDXGKRNL_PROCESS;
''' + source + r'''
static int Failures;
static void Check(int Condition, const char *What) { if (!Condition) { printf("FAIL %s\n", What); Failures++; } }
static DXGKRNL_PROCESS Process;
static DXGKRNL_GPUVA_BINDING Binding;
static DXGKRNL_GPUVA_RANGE Ranges[4];
static void Build(const ULONGLONG *Addresses, const ULONGLONG *Sizes, const HANDLE *Handles, int Count)
{
    int i;
    Process.GpuVaRangeList.Flink = Process.GpuVaRangeList.Blink = &Process.GpuVaRangeList;
    for (i = 0; i < Count; i++)
    {
        DXGKRNL_GPUVA_RANGE *R = &Ranges[i];
        R->GpuVirtualAddress = Addresses[i];
        R->SizeInBytes = Sizes[i];
        R->State = GpuVaStateMapped;
        R->hAllocation = Handles[i];
        R->Binding = &Binding;
        R->AllocationOffset = 0;
        R->Protection = (PROTECTION){ 1, 1, 0, 0, 0 };
        R->RangeListEntry.Blink = Process.GpuVaRangeList.Blink;
        R->RangeListEntry.Flink = &Process.GpuVaRangeList;
        Process.GpuVaRangeList.Blink->Flink = &R->RangeListEntry;
        Process.GpuVaRangeList.Blink = &R->RangeListEntry;
    }
}
static D3DGPU_VIRTUAL_ADDRESS Find(HANDLE Handle, ULONGLONG Size, D3DGPU_VIRTUAL_ADDRESS CreationAddress, BOOLEAN *Found)
{
    D3DGPU_VIRTUAL_ADDRESS Address = 0;
    (void)CreationAddress;
    *Found = ''' + call + r''';
    Check(Process.GpuVaLock.Held == 0, "the range lock is released");
    return Address;
}
int main(void)
{
    /* Measured on the UHD 770: the GL back buffer (handle 0x4d4d4079, 0x220000 bytes) got 0x800003060000 from
     * dxgkrnl at creation, and the ICD mapped it again at 0xb80208260000 inside the window its AUX table covers.
     * The present blit read the CCS-compressed source through the creation address, which the ICD's AUX table
     * has no entry for, and the 3D pipe hung until the engine reset ~480 ms later. */
    HANDLE Mine = (HANDLE)0x4d4d4079, Other = (HANDLE)0x4d4d4055;
    const ULONGLONG Size = 0x220000, Creation = 0x800003060000ULL, Umd = 0xb80208260000ULL;
    BOOLEAN Found;
    D3DGPU_VIRTUAL_ADDRESS Address;

    {
        ULONGLONG A[] = { Creation, Umd }, S[] = { Size, Size };
        HANDLE H[] = { Mine, Mine };
        Build(A, S, H, 2);
        Address = Find(Mine, Size, Creation, &Found);
        Check(Found && Address == Umd, "the user-mode driver's mapping wins over the creation mapping below it");
    }
    {
        ULONGLONG A[] = { Umd, Creation + 0x400000000000ULL }, S[] = { Size, Size };
        HANDLE H[] = { Mine, Mine };
        Build(A, S, H, 2);
        Address = Find(Mine, Size, Creation + 0x400000000000ULL, &Found);
        Check(Found && Address == Umd, "the user-mode driver's mapping wins over the creation mapping above it");
    }
    {
        ULONGLONG A[] = { Creation }, S[] = { Size };
        HANDLE H[] = { Mine };
        Build(A, S, H, 1);
        Address = Find(Mine, Size, Creation, &Found);
        Check(Found && Address == Creation, "the creation mapping is used when it is the only one");
    }
    {
        ULONGLONG A[] = { Creation, Umd }, S[] = { Size, Size - 0x1000 };
        HANDLE H[] = { Mine, Mine };
        Build(A, S, H, 2);
        Address = Find(Mine, Size, Creation, &Found);
        Check(Found && Address == Creation, "a mapping too small for the allocation is never chosen");
    }
    {
        ULONGLONG A[] = { Creation, Umd }, S[] = { Size, Size };
        HANDLE H[] = { Mine, Other };
        Build(A, S, H, 2);
        Address = Find(Mine, Size, Creation, &Found);
        Check(Found && Address == Creation, "another allocation's mapping is never chosen");
    }
    {
        ULONGLONG A[] = { Creation, Umd }, S[] = { Size, Size };
        HANDLE H[] = { Mine, Mine };
        Build(A, S, H, 2);
        Address = Find(Mine, Size, 0, &Found);
        Check(Found && Address == Creation, "without a creation mapping the lowest mapping is chosen");
    }
    {
        ULONGLONG A[] = { Creation, Umd }, S[] = { Size, Size };
        HANDLE H[] = { Other, Other };
        Build(A, S, H, 2);
        Address = Find(Mine, Size, Creation, &Found);
        Check(!Found && Address == 0, "an allocation with no mapping is not found");
    }
    return Failures != 0 || AssertFailures != 0;
}
'''

if lookup is not None:
    with tempfile.TemporaryDirectory() as temp:
        csource = pathlib.Path(temp) / 'present_mapping.c'
        binary = pathlib.Path(temp) / 'present_mapping'
        csource.write_text(fixture)
        build = subprocess.run([args.cc, '-std=c99', '-Wall', '-Wno-unused-function', '-o', str(binary), str(csource)],
                               capture_output=True, text=True)
        if build.returncode != 0:
            print(build.stdout + build.stderr)
            print('FAIL fixture does not build')
            sys.exit(1)
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        sys.stdout.write(run.stdout)
        if run.returncode != 0:
            failures += 1

print('present mapping: %s' % ('FAIL' if failures else 'PASS'))
sys.exit(1 if failures else 0)
