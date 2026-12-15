# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Check that a reset-requiring GPU page fault gets the reset it asks for
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "drivers/directx/dxgkrnl/vidsch.c").read_text()
start = source.index("static VOID\nNTAPI\nVidSchpFaultDumpWorker(")
end = source.index("\n}\n", start) + 3
worker = source[start:end]

fixture = r"""
#include <assert.h>
#include <stdarg.h>
#include <string.h>
typedef int NTSTATUS, LONG, BOOLEAN;
typedef unsigned ULONG, UINT, KIRQL;
typedef void VOID, *PVOID;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
#define NTAPI
#define _In_
#define TRUE 1
#define FALSE 0
#define NULL ((void *)0)
#define NT_SUCCESS(s) ((s) >= 0)
#define PAGED_CODE()
#define min(a, b) ((a) < (b) ? (a) : (b))
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
enum { DXGK_PAGE_FAULT_WRITE = 1, DXGK_PAGE_FAULT_FENCE_INVALID = 2, DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED = 4,
       DXGK_PAGE_FAULT_ENGINE_RESET_REQUIRED = 8, DXGK_PAGE_FAULT_FATAL_HARDWARE_ERROR = 16 };
#define VIDSCH_BASE_SCAN_FIRST 1
#define VIDSCH_BASE_SCAN_FIRST_LIMIT 1024
#define VIDSCH_BASE_SCAN_CHUNK 1
typedef struct { int Unused; } DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { int Unused; } VIDSCH_DMA_PACKET, *PVIDSCH_DMA_PACKET;
typedef struct
{
    PDXGKRNL_ADAPTER Adapter;
    ULONG SchedulerOrdinal, LastFaultFlags, LastFaultFence, LastFaultDmaSize;
    ULONGLONG LastFaultDmaGpuVa, LastFaultVa, LastFaultSubmissionCount, LastFaultBaseCommandCount;
    PVOID LastFaultProcess, LastFaultContext;
    LONGLONG LastFaultBaseSequence[5];
    ULONGLONG LastFaultBaseAddress[5];
    PVIDSCH_DMA_PACKET FaultDumpPacket;
    LONG FaultDumpQueued;
    int QueueLock;
} VIDSCH_ENGINE, *PVIDSCH_ENGINE;

static unsigned engine_resets, adapter_requests, released;
static NTSTATUS engine_status;
static BOOLEAN engine_aborts_paging;
static ULONG second_fault;
static PVIDSCH_ENGINE current;
static LONG InterlockedExchange(volatile LONG *p, LONG v) { LONG o = *p; *p = v; return o; }
static NTSTATUS VidSchResetEngine(PDXGKRNL_ADAPTER a, ULONG node, BOOLEAN tdr, BOOLEAN *aborted)
{
    (void)a; (void)node; assert(!tdr && aborted);
    ++engine_resets;
    *aborted = engine_aborts_paging;
    return engine_status;
}
static void DxgkpRequestAdapterTimeoutRecovery(PDXGKRNL_ADAPTER a) { assert(a == current->Adapter); ++adapter_requests; }
static void KeAcquireSpinLock(int *l, KIRQL *o) { assert(!*l); *l = 1; *o = 0;
    if (second_fault) { current->LastFaultFlags = second_fault; second_fault = 0; } }
static void KeReleaseSpinLock(int *l, KIRQL o) { (void)o; assert(*l); *l = 0; }
static void VidSchpDereferencePacket(PVIDSCH_DMA_PACKET p) { (void)p; }
static void VidSchpReleaseOutstandingWorker(PVIDSCH_ENGINE e) { (void)e; }
static void VidSchpReleaseCall(PDXGKRNL_ADAPTER a) { (void)a; ++released; }
static void DXGKRNL_ERR(const char *format, ...) { (void)format; }
#define DxgkVidMmDumpContextImages(...) ((void)0)
#define DxgkGpuVaDumpBuffer(...) ((void)0)
#define VidSchpDumpCapturedBatchHead(...) ((void)0)
#define DxgkVidMmDumpApertureOps() ((void)0)
#define DxgkPagingDumpRecentOps() ((void)0)
#define DxgkGpuVaDumpTranslation(...) ((void)0)
#define DxgkGpuVaDumpProcessRanges(...) ((void)0)
#define DxgkGpuVaAuditMappings(...) ((void)0)
#define DxgkGpuVaVerifyProcessTables(...) ((void)0)
"""

cases = r"""
static DXGKRNL_ADAPTER adapter;
static VIDSCH_ENGINE engine;

static void Run(ULONG flags, NTSTATUS status, BOOLEAN aborts)
{
    memset(&engine, 0, sizeof(engine));
    engine.Adapter = &adapter;
    engine.LastFaultFlags = flags;
    engine.FaultDumpQueued = 1;
    current = &engine;
    engine_resets = adapter_requests = released = 0;
    engine_status = status;
    engine_aborts_paging = aborts;
    VidSchpFaultDumpWorker(&engine);
    assert(!engine.FaultDumpQueued && !engine.LastFaultFlags && released == 1);
}

int main(void)
{
    Run(DXGK_PAGE_FAULT_WRITE, STATUS_SUCCESS, FALSE);
    assert(!engine_resets && !adapter_requests);
    Run(DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED | DXGK_PAGE_FAULT_WRITE, STATUS_SUCCESS, FALSE);
    assert(!engine_resets && adapter_requests == 1);
    Run(DXGK_PAGE_FAULT_ENGINE_RESET_REQUIRED, STATUS_SUCCESS, FALSE);
    assert(engine_resets == 1 && !adapter_requests);
    Run(DXGK_PAGE_FAULT_ENGINE_RESET_REQUIRED, STATUS_SUCCESS, TRUE);
    assert(engine_resets == 1 && adapter_requests == 1);
    Run(DXGK_PAGE_FAULT_ENGINE_RESET_REQUIRED, STATUS_UNSUCCESSFUL, FALSE);
    assert(engine_resets == 1 && adapter_requests == 1);
    Run(DXGK_PAGE_FAULT_FATAL_HARDWARE_ERROR, STATUS_SUCCESS, FALSE);
    assert(!engine_resets && !adapter_requests);
    second_fault = DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED;
    Run(DXGK_PAGE_FAULT_WRITE, STATUS_SUCCESS, FALSE);
    assert(!engine_resets && adapter_requests == 1);
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "fault-reset-test"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-g",
                    "-x", "c", "-", "-o", str(exe)], input=fixture + worker + cases, text=True, check=True)
    subprocess.run([str(exe)], check=True)
print("vidsch fault reset: pass")
