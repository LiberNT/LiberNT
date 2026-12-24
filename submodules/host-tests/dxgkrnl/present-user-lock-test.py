#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A present must not hold the shared-surface rundown while it waits for the USER lock
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = args.root / 'drivers/directx/dxgkrnl'
present = (root / 'present.c').read_text()
dma = (root / 'dma.c').read_text()


def function(text, name):
    match = re.search(r'(?ms)^(?:static )?\w+\n' + name + r'\(.*?^\}\n', text)
    if match is None:
        raise SystemExit(f'FAIL {name} not found')
    return match[0]


# The mode switch waits for the rundown inside the USER lock, so USER callouts run with it released
body = function(dma, 'DxgkpPresent')
suspend = body.find('DxgkpSuspendSharedSurfaceSnapshot(&Entry.SharedSurface)')
resume = body.find('DxgkpResumeSharedSurfaceSnapshot(&Entry.SharedSurface)')
if suspend < 0 or resume < suspend:
    raise SystemExit('FAIL DxgkpPresent does not release the rundown around its USER callouts')
for callout in ('DxgkQueryWindowPresentState(', 'DxgkpResolveWindowBltDestination(',
                'DxgkpResolveScreenBltDestination(', 'DxgkpResolveRedirectedBltRects(',
                'DxgkpAdmitWindowRedirectedBlt(', 'DxgkCancelWindowBltTarget('):
    for match in re.finditer(re.escape(callout), body):
        if not suspend < match.start() < resume:
            raise SystemExit(f'FAIL {callout} runs with the shared-surface rundown held')

fixture = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char BOOLEAN;
typedef unsigned long long ULONG64;
typedef long NTSTATUS;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define PAGED_CODE()
#define ASSERT assert
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_GRAPHICS_PRESENT_OCCLUDED ((NTSTATUS)0xC01E0006L)
#define ReadULong64NoFence(p) (*(volatile ULONG64 *)(p))
typedef struct { long Count; BOOLEAN Active; } EX_RUNDOWN_REF;
typedef struct _DXGKRNL_ADAPTER {
    EX_RUNDOWN_REF SharedSurfaceRundown;
    ULONG64 SharedSurfaceGeneration;
    unsigned SharedSurfaceMutationDepth;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { PDXGKRNL_ADAPTER Adapter; ULONG64 Generation; BOOLEAN RundownHeld; }
    DXGKRNL_SHARED_SURFACE_SNAPSHOT, *PDXGKRNL_SHARED_SURFACE_SNAPSHOT;
static BOOLEAN ExAcquireRundownProtection(EX_RUNDOWN_REF *r)
{
    if (r->Active) return FALSE;
    ++r->Count;
    return TRUE;
}
static void ExReleaseRundownProtection(EX_RUNDOWN_REF *r) { assert(r->Count > 0); --r->Count; }
static void ExWaitForRundownProtectionRelease(EX_RUNDOWN_REF *r)
{
    if (r->Count != 0) { puts("FAIL the mode switch waits forever on a present that holds the rundown"); assert(0); }
    r->Active = TRUE;
}
static void ExReInitializeRundownProtection(EX_RUNDOWN_REF *r) { r->Active = FALSE; }
#define InterlockedExchange(p, v) (*(p) = (v))
''' + function(present, 'DxgkpSuspendSharedSurfaceSnapshot') + function(present, 'DxgkpResumeSharedSurfaceSnapshot') + r'''
static void mode_switch(PDXGKRNL_ADAPTER a)
{
    a->SharedSurfaceMutationDepth++;
    ExWaitForRundownProtectionRelease(&a->SharedSurfaceRundown);
    a->SharedSurfaceMutationDepth--;
    a->SharedSurfaceGeneration++;
    ExReInitializeRundownProtection(&a->SharedSurfaceRundown);
}
int main(void)
{
    DXGKRNL_ADAPTER a = {{0, FALSE}, 7, 0};
    DXGKRNL_SHARED_SURFACE_SNAPSHOT s = {&a, 7, FALSE};
    assert(ExAcquireRundownProtection(&a.SharedSurfaceRundown));
    s.RundownHeld = TRUE;
    DxgkpSuspendSharedSurfaceSnapshot(&s);
    assert(!s.RundownHeld && a.SharedSurfaceRundown.Count == 0);
    DxgkpSuspendSharedSurfaceSnapshot(&s);
    assert(a.SharedSurfaceRundown.Count == 0);
    assert(DxgkpResumeSharedSurfaceSnapshot(&s) == STATUS_SUCCESS);
    assert(s.RundownHeld && a.SharedSurfaceRundown.Count == 1);
    DxgkpSuspendSharedSurfaceSnapshot(&s);
    mode_switch(&a);
    assert(DxgkpResumeSharedSurfaceSnapshot(&s) == STATUS_GRAPHICS_PRESENT_OCCLUDED);
    assert(s.RundownHeld && a.SharedSurfaceRundown.Count == 1);
    DxgkpSuspendSharedSurfaceSnapshot(&s);
    a.SharedSurfaceRundown.Active = TRUE;
    assert(DxgkpResumeSharedSurfaceSnapshot(&s) == STATUS_GRAPHICS_PRESENT_OCCLUDED);
    assert(!s.RundownHeld && a.SharedSurfaceRundown.Count == 0);
    puts("PASS a present releases the shared-surface rundown around USER and drops a frame across a mode switch");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp) / 'present.c'
    binary = Path(tmp) / 'present'
    source.write_text(fixture)
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Wextra', '-Werror', str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
