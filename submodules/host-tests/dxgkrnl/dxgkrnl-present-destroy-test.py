#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A present queued before its allocation is destroyed still binds the allocation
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
vidmm = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/vidmm.c').read_text()
failures = 0


def check(condition, what):
    global failures
    if not condition:
        print('FAIL ' + what)
        failures += 1


binding = re.search(r'(?ms)^(?:NTSTATUS\s+)?DxgkVidMmCreatePresentBinding\(.*?^\}\n', vidmm)
check(binding is not None, 'DxgkVidMmCreatePresentBinding found')
gate = None
if binding is not None:
    gate = re.search(r'ExAcquireFastMutex\(&DxgkVidMmAllocationListLock\);\s*(?:/\*.*?\*/\s*)?(if \(.*?\))\s*\n\s*Status = STATUS_DELETE_PENDING;',
                     binding.group(0), re.S)
check(gate is not None, 'the binding refuses an unusable allocation under the allocation list lock')

fixture = r'''
#include <stdio.h>
typedef int LONG;
static LONG InterlockedCompareExchange(volatile LONG *Target, LONG Exchange, LONG Comparand)
{
    LONG Old = *Target;
    if (Old == Comparand)
        *Target = Exchange;
    return Old;
}
typedef struct { volatile LONG Destroying; volatile LONG ReferenceCount; } DXGKVMM_ALLOCATION;
static int Refused(DXGKVMM_ALLOCATION *BackingAllocation)
{
    ''' + (gate.group(1) if gate else 'if (1)') + r'''
        return 1;
    return 0;
}
int main(void)
{
    int Failures = 0;
    /* The queued present holds the reference it took when it was queued; destruction waits for it. */
    DXGKVMM_ALLOCATION Queued = { 1, 1 };
    DXGKVMM_ALLOCATION Live = { 0, 1 };
    DXGKVMM_ALLOCATION Drained = { 1, 0 };
    DXGKVMM_ALLOCATION Unreferenced = { 0, 0 };

    if (Refused(&Queued)) { printf("FAIL a present queued before the destruction is refused\n"); Failures++; }
    if (Refused(&Live)) { printf("FAIL a live allocation is refused\n"); Failures++; }
    if (!Refused(&Drained)) { printf("FAIL a drained allocation being destroyed is accepted\n"); Failures++; }
    if (!Refused(&Unreferenced)) { printf("FAIL an unreferenced allocation is accepted\n"); Failures++; }
    return Failures != 0;
}
'''

if gate is not None:
    with tempfile.TemporaryDirectory() as temp:
        source = pathlib.Path(temp) / 'present_destroy.c'
        binary = pathlib.Path(temp) / 'present_destroy'
        source.write_text(fixture)
        build = subprocess.run([args.cc, '-std=c99', '-Wall', '-o', str(binary), str(source)],
                               capture_output=True, text=True)
        if build.returncode != 0:
            print(build.stdout + build.stderr)
            print('FAIL fixture does not build')
            sys.exit(1)
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        sys.stdout.write(run.stdout)
        if run.returncode != 0:
            failures += 1

print('present destroy: %s' % ('FAIL' if failures else 'PASS'))
sys.exit(1 if failures else 0)
