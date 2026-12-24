#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A page-table update larger than one paging buffer is split instead of rejected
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
gpuva = (args.root / 'drivers/directx/dxgkrnl/gpuva.c').read_text()
match = re.search(r'(?ms)^static NTSTATUS\nGpuVaExecutePageTableBatch\(.*?^\}\n', gpuva)
if match is None:
    raise SystemExit('FAIL GpuVaExecutePageTableBatch not found')

fixture = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN, *PBOOLEAN;
typedef unsigned int ULONG, *PULONG, D3DKMT_HANDLE;
typedef int LONG, NTSTATUS;
typedef long long LONGLONG, LONG64;
typedef unsigned long long ULONGLONG;
typedef size_t SIZE_T;
typedef void *PVOID;
#define VOID void
#define CONST const
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _In_reads_(n)
#define _Inout_
#define _Inout_opt_
#define PAGED_CODE()
#define ASSERT assert
#define PAGE_SIZE 4096
#define NonPagedPool 0
#define TAG_DXGK_GPUVA_PT 0
#define GPUVA_PAGING_SYNC_TIMEOUT_MS 2000
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_REMOVED ((NTSTATUS)0xC00002B6)
#define STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER ((NTSTATUS)0xC01E0001)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define RtlCopyMemory memcpy
typedef enum { DxgkPagingOpUpdatePageTable, DxgkPagingOpFlushTlb } OP_TYPE;
typedef struct { OP_TYPE Type; ULONG StartIndex, NumPageTableEntries, NodeOrdinal; } DXGKRNL_PAGING_OP, *PDXGKRNL_PAGING_OP;
typedef struct { ULONG PagingBufferSize; } *PDXGKRNL_SEGMENT;
typedef struct { PVOID Segments; ULONG SegmentCount; PVOID KmdTransactionOwnerThread; LONG QueuedPageTableFenceId; } DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { D3DKMT_HANDLE SyncObject; ULONGLONG FenceValue; LONG64 *Counter; PVOID Device; } *PDXGK_GPUVA_FLUSH_SIGNAL;
#define PsGetCurrentThread() ((PVOID)1)
static LONG64 InterlockedCompareExchange64(LONG64 *p, LONG64 x, LONG64 c) { LONG64 o = *p; if (o == c) *p = x; return o; }
static LONG64 InterlockedIncrement64(LONG64 *p) { return ++*p; }
static LONG InterlockedExchange(LONG *p, LONG x) { LONG o = *p; *p = x; return o; }
static ULONG waited;
static int allocations, transactions = 1;
static PVOID ExAllocatePoolWithTag(int t, SIZE_T n, int g) { ++allocations; return malloc(n); }
static void ExFreePoolWithTag(PVOID p, int g) { --allocations; free(p); }
static void DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a) { --transactions; }
static NTSTATUS DxgkPagingWaitForFence(PDXGKRNL_ADAPTER a, ULONG f, ULONG ms) { waited = f; return STATUS_SUCCESS; }

typedef struct { ULONG Opened, OpenedAfter; } DXGKRNL_PROCESS, *PDXGKRNL_PROCESS;
static ULONG packets;
#define DxgkpPagingNode(a, n) (n)
static void VidSchOpenAddressSpaceEngine(PDXGKRNL_ADAPTER a, PDXGKRNL_PROCESS p, ULONG node)
{
    assert(node == 3 && transactions == 1 && waited == 0);
    ++p->Opened;
    p->OpenedAfter = packets;
}

#define BUFFER_LIMIT (1024 * 1024)
#define ENTRY_BYTES 8
static ULONG written, signals, signal_packet, fail_packet, attempts;
static NTSTATUS DxgkPagingExecuteBatch(PDXGKRNL_ADAPTER a, PVOID d, CONST DXGKRNL_PAGING_OP *ops, ULONG count, PVOID r, ULONG rc,
                                       D3DKMT_HANDLE sync, ULONGLONG value, PVOID sd, PULONG fence, PVOID x)
{
    ULONG i, bytes = 0, updates = 0;

    assert(++attempts < 1000);
    assert(count != 0 && ops[count - 1].Type == DxgkPagingOpFlushTlb);
    for (i = 0; i + 1 < count; ++i)
    {
        assert(ops[i].Type == DxgkPagingOpUpdatePageTable);
        bytes += ops[i].NumPageTableEntries * ENTRY_BYTES;
    }
    if (bytes > BUFFER_LIMIT)
        return STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
    if (packets + 1 == fail_packet)
        return STATUS_DEVICE_REMOVED;
    for (i = 0; i + 1 < count; ++i)
        assert(ops[i].StartIndex == written + updates++);
    written += updates;
    *fence = ++packets;
    if (sync != 0)
    {
        ++signals;
        signal_packet = packets;
        assert(value == 8);
    }
    return STATUS_SUCCESS;
}
''' + match[0] + r'''
static NTSTATUS Run(ULONG segment, ULONG tables, ULONG entries, BOOLEAN signaled, ULONG fail)
{
    struct { ULONG PagingBufferSize; } seg = { segment };
    DXGKRNL_ADAPTER a = { &seg, 1, (PVOID)1, 0 };
    DXGKRNL_PAGING_OP ops[65];
    LONG64 counter = 7;
    struct { D3DKMT_HANDLE SyncObject; ULONGLONG FenceValue; LONG64 *Counter; PVOID Device; } s = { 9, 0, &counter, NULL };
    ULONG i, queued = 0;
    BOOLEAN held = TRUE;
    DXGKRNL_PROCESS process = { 0 };
    NTSTATUS status;

    assert(tables <= 64);
    for (i = 0; i < tables; ++i)
        ops[i] = (DXGKRNL_PAGING_OP){ DxgkPagingOpUpdatePageTable, i, entries, 3 };
    ops[tables] = (DXGKRNL_PAGING_OP){ DxgkPagingOpFlushTlb, 0, 0, 3 };
    packets = written = signals = signal_packet = attempts = waited = 0;
    fail_packet = fail;
    transactions = 1;
    status = GpuVaExecutePageTableBatch(&a, &process, ops, tables + 1, signaled ? (PDXGK_GPUVA_FLUSH_SIGNAL)&s : NULL, &queued, &held);
    assert(allocations == 0);
    assert(transactions == (held ? 1 : 0));
    assert(process.Opened == (packets != 0) && process.OpenedAfter == packets);
    if (NT_SUCCESS(status) && signaled)
        assert(signals == 1 && signal_packet == packets && counter == 8 && s.FenceValue == 8 && queued == packets);
    else
        assert(counter == 7 && s.FenceValue == 0 && queued == 0);
    return status;
}

int main(void)
{
    NTSTATUS status = Run(131072, 14, 32768, FALSE, 0);

    if (status != STATUS_SUCCESS || written != 14)
    {
        printf("FAIL 14 full page tables: status 0x%08X, %u of 14 written\n", (unsigned)status, written);
        return 1;
    }
    assert(waited == packets && packets >= 4);
    assert(Run(131072, 14, 32768, TRUE, 0) == STATUS_SUCCESS && written == 14);
    assert(Run(131072, 64, 32768, TRUE, 0) == STATUS_SUCCESS && written == 64);
    assert(Run(131072, 64, 32768, FALSE, 0) == STATUS_SUCCESS && written == 64);
    assert(Run(131072, 14, 16, FALSE, 0) == STATUS_SUCCESS && packets == 1 && attempts == 1);
    assert(Run(131072, 1, 262144, FALSE, 0) == STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER && packets == 0);
    assert(Run(131072, 14, 32768, FALSE, 2) == STATUS_DEVICE_REMOVED && packets == 1 && waited == 1);
    puts("PASS a page-table update larger than one paging buffer is split");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp) / 'split.c'
    binary = Path(tmp) / 'split'
    source.write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-Wno-unused-variable', str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
