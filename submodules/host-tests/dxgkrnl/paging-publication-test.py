#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise paging admission, final patch, cache publication and rollback
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import os
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = args.root / 'drivers/directx/dxgkrnl'
vidsch = (source / 'vidsch.c').read_text()
adapter = (source / 'adapter.c').read_text()


def function(text, name):
    return re.search(r'(?ms)^(?:static )?(?:NTSTATUS|VOID)\n(?:NTAPI\n)?' + name + r'\(.*?^\}\n', text)[0]


submit = function(vidsch, 'VidSchSubmitCommandTrackedMeasured')
admission = submit[submit.index('    Trace = DptBegin(&g_DxgPresentTrace, DPT_KERNEL_SCHED_ADMIT);'):]
policy = re.search(r'(?ms)^FORCEINLINE\nBOOLEAN\nVidSchPolicyPatchBeforeAdmission\(.*?^\}\n',
                   open(os.path.join(args.root, 'drivers/directx/dxgkrnl/vidsch_policy_core.h')).read())[0]
flush = ''.join(function(adapter, name) for name in
                ('DxgkPrepareDmaBufferFlush', 'DxgkFlushDmaBufferForSubmission') if name in adapter)
patch = function(vidsch, 'VidSchpPatchAdmittedPacket')
fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
typedef unsigned char BOOLEAN, *PUCHAR;
typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef struct { unsigned char *VirtualAddress; ULONG Capacity, SubmissionStartOffset, SubmissionEndOffset, BackingKind; } BUFFER, *PDXGKRNL_DMA_BUFFER;
typedef struct { void *MiniportDeviceContext; } ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { void *pDmaBuffer; ULONG SubmissionFenceId; } DXGKARG_PATCH;
typedef struct { BUFFER *DmaBuffer; ULONG SubmissionFenceId; int FencePending, AdmissionStatus, refs; } PACKET, *PVIDSCH_DMA_PACKET;
typedef void *PMDL, *PVOID;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define _Out_
#define _Outptr_result_maybenull_
#define NTAPI
#define PAGED_CODE()
#define ASSERT assert
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER (-1)
#define STATUS_INVALID_DEVICE_STATE (-2)
#define STATUS_INSUFFICIENT_RESOURCES (-3)
#define STATUS_DELETE_PENDING (-4)
#define STATUS_DEVICE_BUSY (-5)
#define DxgkDmaBackingContiguousMemory 1
#define DxgkDmaBackingVidMm 2
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() 0
#define ReadAcquire(p) (*(p))
#define WriteRelease(p,v) (*(p) = (v))
#define DXGK_CB_FULL(a,n) Patch
#define KeBugCheckEx(...) abort()
#define KeMemoryBarrier() ((void)0)
#define MmBuildMdlForNonPagedPool(m) assert(m)
#define DptBegin(...) 0
#define DptEnd(...) ((void)0)
#define ExReleaseFastMutex(m) (--mutex)
#define VidSchpReleaseSubmissionOrder(a) (--order)
#define DxgkReturnAdoptedTrackedDmaBufferDeviceWork(r) (++returned)
#define DxgkContextOrderAbortPacket(...) abort()
#define ExReleaseRundownProtection(...) abort()
#define VidSchpDereferencePacket(p) do { --(p)->refs; assert((p)->refs >= 0); } while (0)
#define DxgkDereferenceContext(c) abort()
#define VidSchpReleaseCall(a) ((void)0)
#define DxgkContextOrderKickContext(c) abort()
#define DxgkStampTrackedDmaBufferReferences(a,r) (stamp = (r)->SubmissionFenceId)
#define DxgkEnterSchedulerClass(a) do { ++depth; assert(!mutex && !order && depth == 1); } while (0)
#define DxgkLeaveSchedulerClass(a) do { --depth; assert(depth == 0); } while (0)
#define DxgkReleaseKmdCall(a) do { --calls; assert(calls == 0); } while (0)
#define VidSchpAcquireKmdCallPastMonitorPower(a) Acquire()
#define DxgkAcquireKmdCall(a) Acquire()
#define VidSchpAdmitPacket(a,p,f,out) Admit(p,out)
#define VidSchpKickEngine(e,p) Kick(Packet)
#define ReleaseSlot(h,o) Release()
static int mutex, order, depth, calls, descriptors, patches, admissions, kicks, returned, released, flushes;
static ULONG stamp, slot, clean, bytes[4];
static int fail_mdl, fail_call, fail_admit, failures;
static PACKET packet;
static BOOLEAN Acquire(void) { if (fail_call) return FALSE; ++calls; return TRUE; }
static PMDL IoAllocateMdl(void *p, ULONG size, int a, int b, void *irp)
{
    assert(p == &bytes[1] && size == 8);
    if (fail_mdl) return NULL;
    ++descriptors;
    return p;
}
static void IoFreeMdl(PMDL m) { --descriptors; assert(m && descriptors == 0); }
static void KeFlushIoBuffers(PMDL m, int read, int dma)
{
    assert(m == &bytes[1] && !read && dma && packet.FencePending && descriptors == 1);
    ++flushes;
    clean = bytes[1];
}
static NTSTATUS Patch(void *device, DXGKARG_PATCH *args)
{
    assert(calls == 1 && depth == 1 && packet.FencePending && stamp == slot);
    assert(args->SubmissionFenceId == slot && args->pDmaBuffer == bytes);
    bytes[1] = slot;
    ++patches;
    return STATUS_SUCCESS;
}
static NTSTATUS Admit(PACKET *p, ULONG *out)
{
    assert(p->FencePending && mutex && order);
    ++admissions;
    *out = slot;
    return fail_admit ? STATUS_DEVICE_BUSY : STATUS_SUCCESS;
}
static void Kick(PACKET *p)
{
    assert(!p->FencePending && !mutex && !order && !calls && !descriptors && p->refs == 1);
    ++kicks;
}
static void Release(void) { ++released; }
#define FORCEINLINE static inline
''' + policy + flush + patch + r'''
static NTSTATUS Submit(ADAPTER *Adapter, PACKET *Packet, BUFFER *DmaBuffer, ULONG *OutFenceId)
{
    struct { void (*Release)(void); } provider = {Release}, *Sched = &provider;
    PACKET tracker = {0}, *Reservation = &tracker;
    DXGKARG_PATCH PatchArgs = {bytes, 20};
    BOOLEAN OrderedPacket = FALSE, AssignFence = TRUE, Paging = TRUE, Patched = TRUE;
    void *OrderedContext = NULL, *KickContext = NULL;
    int Trace;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG AdmittedFenceId, FenceId = 20;
    PMDL PagingMdl = NULL;
    BOOLEAN PatchCall = FALSE;
''' + admission + r'''
static void Test(ULONG fence, int mdl, int call, int reject, NTSTATUS expected)
{
    ADAPTER adapter = {0};
    BUFFER buffer = {(PUCHAR)bytes, sizeof(bytes), 4, 12, DxgkDmaBackingContiguousMemory};
    ULONG out = 0;
    packet = (PACKET){&buffer, 20, 1, 0, 2};
    mutex = order = 1;
    flushes = clean = stamp = admissions = kicks = patches = returned = released = 0;
    bytes[1] = 20;
    slot = fence;
    fail_mdl = mdl;
    fail_call = call;
    fail_admit = reject;
    NTSTATUS result = Submit(&adapter, &packet, &buffer, &out);
    assert(!mutex && !order && !depth && !calls && !descriptors);
    if (result != expected || (expected != STATUS_SUCCESS && (out || kicks || stamp || admissions != reject)))
    {
        printf("FAIL mdl=%d call=%d reject=%d status=%d admissions=%d fence=%u kicks=%d\n",
               mdl, call, reject, result, admissions, out, kicks);
        ++failures;
        return;
    }
    if (expected == STATUS_SUCCESS)
    {
        assert(admissions == 1 && kicks == 1 && !returned && !released);
        assert(stamp == slot && out == slot && clean == slot && patches == 1);
        assert(flushes == 1);
    }
    else
        assert(!flushes && !patches && !packet.refs && !packet.DmaBuffer && returned == 1 && released == 1);
}
static void TestRange(ULONG start, ULONG end, ULONG backing, int fail, NTSTATUS expected, int expectedFlushes)
{
    BUFFER buffer = {(PUCHAR)bytes, sizeof(bytes), start, end, backing};
    NTSTATUS status;

    fail_mdl = fail;
    flushes = 0;
    packet.FencePending = TRUE;
    status = DxgkFlushDmaBufferForSubmission(&buffer);
    assert(status == expected);
    assert(descriptors == 0);
    assert(flushes == expectedFlushes);
}

int main(void)
{
    TestRange(4, 12, DxgkDmaBackingVidMm, 0, STATUS_SUCCESS, 1);
    TestRange(4, 12, DxgkDmaBackingContiguousMemory, 1, STATUS_INSUFFICIENT_RESOURCES, 0);
    TestRange(16, 16, DxgkDmaBackingVidMm, 0, STATUS_SUCCESS, 0);
    TestRange(12, 4, DxgkDmaBackingVidMm, 0, STATUS_INVALID_PARAMETER, 0);
    TestRange(4, 17, DxgkDmaBackingVidMm, 0, STATUS_INVALID_PARAMETER, 0);
    TestRange(4, 12, 0, 0, STATUS_INVALID_PARAMETER, 0);
    Test(10, 1, 0, 0, STATUS_INSUFFICIENT_RESOURCES);
    Test(10, 0, 1, 0, STATUS_DELETE_PENDING);
    Test(10, 0, 0, 1, STATUS_DEVICE_BUSY);
    Test(10, 0, 0, 0, STATUS_SUCCESS);
    Test(20, 0, 0, 0, STATUS_SUCCESS);
    if (failures) return 1;
    puts("PASS paging publication and rollback");
    return 0;
}
'''
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)
