#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     The paging process gets its address space before the paging engine can run a buffer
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
directory = pathlib.Path(args.root) / 'drivers/directx/dxgkrnl'
adapter = (directory / 'adapter.c').read_text()
paging = (directory / 'paging.c').read_text()
core = (directory / 'gpuva_core.c').read_text()
header = (directory / 'gpuva_core.h').read_text()
failures = 0


def check(condition, what):
    global failures
    if not condition:
        print('FAIL ' + what)
        failures += 1


def extract(source, prefix, name):
    match = re.search(r'(?ms)^' + prefix + r'\n' + name + r'\([^;]*?^\{.*?^\}\n', source)
    if not match:
        raise RuntimeError(name + ' not found')
    return match.group(0) + '\n'


start = extract(adapter, 'NTSTATUS', 'DxgkAdapterStart')
complete = extract(adapter, 'static VOID', 'DxgkpCompleteAdapterStart')
bringup = 'DxgkGpuVaInitializePageTablePool(Adapter)'
gate = 'InterlockedExchange(&Adapter->SubmitDmaStopping, 0);'
check(start.count(bringup) == 1, 'adapter start brings the paging process address space up once')
check(start.count(gate) == 1, 'adapter start opens tracked submission once')
check(bringup not in complete, 'the address space is not left to the end of adapter start')
if start.count(bringup) == 1 and start.count(gate) == 1:
    position = start.index(bringup)
    check(start.index('DxgkCreatePagingSystemContext(Adapter)') < position, 'the paging context exists first')
    check(start.index(gate) < position, 'the bring-up runs once the scheduler takes packets')
    between = start[start.index(gate):position]
    check(re.fullmatch(r'[^;]*;\s*InterlockedExchange\(&Adapter->VidSchStopping, 0\);\s*\(VOID\)', between) is not None,
          'nothing else runs between opening the scheduler and the bring-up')
    check(position < start.index('DxgkPresentResume(Adapter)'), 'presents resume after the bring-up')
    check(position < start.index('DxgkDisplayRegister(Adapter)'), 'the display registers after the bring-up')

submits = [match.start() for match in re.finditer(r'VidSchSubmitCommandTracked\(', paging)]
check(len(submits) == 3, 'three paging submit sites')
for position in submits:
    line = paging.rfind('\n', 0, paging.rfind('\n', 0, position)) + 1
    check('ASSERT(!Adapter->GpuMmuCapsValid || DxgkGpuVaCorePagingBufferReachable(' in paging[line:position],
          'a paging submit asserts its buffer is reachable')

fixture = r'''
#include <stdio.h>
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG;
#define TRUE 1
#define FALSE 0
#define _In_
'''
fixture += ''.join(line + '\n' for line in header.splitlines() if re.match(r'#define DXGK_GPUVA_CORE_UPDATE_\w+\s+\d+$', line))

fixture += r"""
#include <stdint.h>
#include <assert.h>
#include <stddef.h>
typedef int32_t LONG;
typedef struct {
    LONG SubmitDmaStopping, FenceProgressEvent;
    volatile ULONG NodeLastSubmittedFenceId[16], NodeLastTerminalFenceId[16];
    ULONG NodeCount;
    BOOLEAN PhysicalAdapterCapsValid;
    struct { ULONG PagingNodeIndex; } PhysicalAdapterCaps;
    volatile ULONG LastCompletedSubmissionFenceId, NodeLastCompletedFenceId[16];
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct {
    PDXGKRNL_ADAPTER Adapter;
    BOOLEAN PendingPlacement;
    ULONG PagingFenceId;
} DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
#define _Inout_
#define ASSERT assert
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define DXGK_MAX_TRACKED_NODES 16
static LONG ConcurrentFence;
static LONG InterlockedCompareExchange(volatile LONG *p, LONG exchange, LONG compare)
{
    if (exchange && ConcurrentFence)
    {
        *p = ConcurrentFence;
        ConcurrentFence = 0;
    }
    LONG old = *p;
    if (old == compare) *p = exchange;
    return old;
}
"""
fixture += extract(paging, '(?:static )?ULONG', 'DxgkpPagingNode')
for name in ('DxgkPagingFenceCompleted', 'DxgkPagingSyncPlacement', 'DxgkPagingAllocationReadyForSubmission'):
    fixture += extract(paging, 'BOOLEAN', name)

redirection = (directory / 'redirection.c').read_text()
fixture += r"""
typedef void VOID;
typedef int NTSTATUS;
typedef uint64_t ULONGLONG;
typedef struct { int64_t QuadPart; } LARGE_INTEGER;
#define FORCEINLINE static inline
#define PAGED_CODE() ((void)0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER -1
#define STATUS_DEVICE_REMOVED -2
#define STATUS_IO_TIMEOUT -3
#define DXGKP_REDIRECTION_SYNC_TIMEOUT_MS 1
#define KeClearEvent(e) (*(e) = 0)
#define DxgkRetireCompletedDmaBuffers(a) ((void)(a))
#define KeWaitForSingleObject(e, r, m, a, t) assert((t)->QuadPart < 0 && !"unexpected wait")
static PDXGKRNL_ADAPTER Waiting;
static unsigned Samples, Action, Reports;
#define DXGKRNL_TRACE(...) ((void)0)
#define DXGKRNL_WARN(fmt, adapter, node, target, submitted, completed, terminal) do { \
    assert((adapter) == Waiting && (node) == 5 && (target) == 100 && (submitted) == 101); \
    assert((completed) == 99 && (terminal) == 98); ++Reports; } while (0)
static ULONGLONG KeQueryInterruptTime(void)
{
    if (!Samples++) return 0;
    if (Action == 1) Waiting->NodeLastCompletedFenceId[5] = 100;
    if (Action == 2) Waiting->SubmitDmaStopping = 1;
    return 10000;
}
"""
fixture += extract(adapter, 'FORCEINLINE BOOLEAN', 'DxgkpFenceIdReached')
fixture += extract(adapter, 'static VOID', 'DxgkpUpdateCompletedFence')
fixture += extract(paging, 'NTSTATUS', 'DxgkPagingWaitForFence')
fixture += extract(redirection, 'static BOOLEAN', 'DxgkpRedirectionFenceReached')
fixture += extract(redirection, 'static NTSTATUS', 'DxgkpWaitForRedirectionFence')

harness = r'''
static int Failures;

static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL %s\n", What);
        Failures++;
    }
}

int main(void)
{
    Check(DxgkGpuVaCorePagingBufferReachable(DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL, FALSE, FALSE), "CPU-written tables place no demand on the paging buffer");
    Check(DxgkGpuVaCorePagingBufferReachable(DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL, FALSE, FALSE), "GPU_VIRTUAL tables can still be written with the CPU");
    Check(!DxgkGpuVaCorePagingBufferReachable(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL, FALSE, FALSE), "a GPU_PHYSICAL adapter cannot run a paging buffer without an address in the paging process");
    Check(DxgkGpuVaCorePagingBufferReachable(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL, TRUE, FALSE), "the paging process's own initialization is completed with the CPU");
    Check(DxgkGpuVaCorePagingBufferReachable(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL, FALSE, TRUE), "a buffer mapped in the paging process runs there");
    DXGKRNL_ADAPTER adapter = { .NodeCount = 14, .PhysicalAdapterCapsValid = TRUE, .PhysicalAdapterCaps = {5} };
    DXGKVMM_ALLOCATION allocation = { &adapter, TRUE, 100 };
    adapter.LastCompletedSubmissionFenceId = adapter.NodeLastCompletedFenceId[0] = 101;
    adapter.NodeLastCompletedFenceId[5] = 99;
    Check(!DxgkPagingAllocationReadyForSubmission(&allocation), "another engine cannot release a paging dependency");
    Check(!DxgkPagingSyncPlacement(&allocation), "a later render fence cannot publish placement");
    Check(allocation.PendingPlacement && allocation.PagingFenceId == 100, "unretired placement keeps its fence");
    adapter.NodeLastCompletedFenceId[5] = 100;
    Check(DxgkPagingAllocationReadyForSubmission(&allocation), "the paging engine has reached its fence");
    Check(DxgkPagingSyncPlacement(&allocation), "publish placement on paging completion");
    Check(!allocation.PendingPlacement && !allocation.PagingFenceId, "published placement releases its fence");
    Check(DxgkPagingSyncPlacement(&allocation), "repeated synchronization is harmless");
    adapter.NodeLastCompletedFenceId[5] = 0;
    Check(!DxgkPagingFenceCompleted(&adapter, UINT32_MAX), "an idle engine has no completion even near wrap");
    adapter.NodeLastCompletedFenceId[5] = 1;
    Check(DxgkPagingFenceCompleted(&adapter, UINT32_MAX), "a real completion crosses fence wrap");
    Check(!DxgkPagingFenceCompleted(&adapter, 2), "a later target stays pending");
    volatile ULONG watermark = 0;
    DxgkpUpdateCompletedFence(&watermark, UINT32_MAX - 1);
    Check(watermark == UINT32_MAX - 1, "first fence after reset can be in the high half");
    watermark = UINT32_MAX - 1;
    DxgkpUpdateCompletedFence(&watermark, 0);
    Check(watermark == UINT32_MAX - 1, "empty snapshot must not erase progress");
    DxgkpUpdateCompletedFence(&watermark, 1);
    DxgkpUpdateCompletedFence(&watermark, UINT32_MAX);
    Check(watermark == 1, "late pre-wrap update cannot undo progress");
    ConcurrentFence = 4;
    DxgkpUpdateCompletedFence(&watermark, 3);
    Check(watermark == 4, "concurrent later completion wins");
    Waiting = &adapter;
    adapter.NodeLastSubmittedFenceId[5] = 101;
    adapter.NodeLastTerminalFenceId[0] = 100;
    adapter.NodeLastTerminalFenceId[5] = 98;
    for (int redirect = 0; redirect <= 1; ++redirect)
    {
        for (Action = 0; Action < 3; ++Action)
        {
            Samples = Reports = 0;
            adapter.SubmitDmaStopping = 0;
            adapter.NodeLastCompletedFenceId[5] = 99;
            NTSTATUS status = redirect ? DxgkpWaitForRedirectionFence(&adapter, 5, 100)
                                       : DxgkPagingWaitForFence(&adapter, 100, 1);
            Check(Samples == 2, "sample deadline once");
            if (Action == 1) Check(status == STATUS_SUCCESS, "completion before deadline sample wins");
            else if (Action == 2) Check(status == STATUS_DEVICE_REMOVED, "shutdown before deadline is device removal");
            else Check(status == STATUS_IO_TIMEOUT, "an earlier termination and another node cannot satisfy wait");
            Check(Reports == (!Action && !redirect), "only true paging timeout reports the node state");
        }
    }
    Action = Samples = Reports = 0;
    adapter.SubmitDmaStopping = 0;
    adapter.NodeLastCompletedFenceId[5] = 99;
    adapter.NodeLastTerminalFenceId[5] = 100;
    Check(DxgkPagingWaitForFence(&adapter, 100, 1) == STATUS_SUCCESS && !Reports, "a packet aborted by a reset ends its wait");
    adapter.PhysicalAdapterCapsValid = FALSE;
    Check(DxgkPagingFenceCompleted(&adapter, 101), "node zero when no physical caps are available");
    Check(!DxgkPagingFenceCompleted(NULL, 1), "no adapter cannot complete work");
    Check(DxgkPagingFenceCompleted(NULL, 0), "zero names no work");
    return Failures != 0;
}
'''

program = fixture + extract(core, 'BOOLEAN', 'DxgkGpuVaCorePagingBufferReachable') + harness
with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'test.c'
    binary = pathlib.Path(temp) / 'test'
    path.write_text(program)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-o', str(binary), str(path)], check=True)
    failures += subprocess.run([str(binary)]).returncode
print('%s: %d failure(s)' % ('FAIL' if failures else 'PASS', failures))
sys.exit(failures != 0)
