# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check allocation retirement, submission and access at the wait deadline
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
source = (args.root / 'drivers/directx/dxgkrnl/vidmm.c').read_text()
fixture = r"""
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#define _In_
#define _In_opt_
#define CONST const
#define PAGED_CODE() ((void)0)
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s)>=0)
#define min(a,b) ((a)<(b)?(a):(b))
#define RtlCopyMemory memcpy
#define DXGK_MAX_TRACKED_NODES 2
#define DXGKRNL_WARN(...) ((void)0)
#define ASSERT assert
typedef uint64_t ULONGLONG;
typedef uint32_t ULONG;
typedef int32_t NTSTATUS,LONG,BOOLEAN,KIRQL;
typedef struct { int64_t QuadPart; } LARGE_INTEGER;
enum { STATUS_SUCCESS=0, STATUS_DEVICE_REMOVED=-1,STATUS_IO_TIMEOUT=-2,STATUS_INVALID_PARAMETER=-3,
       STATUS_INVALID_DEVICE_STATE=-4,STATUS_GRAPHICS_ALLOCATION_BUSY=-5 };
typedef struct { ULONG SubmittedFenceId[2]; LONG SubmittedEpoch; } DXGKVMM_RETIRE_SNAPSHOT;
typedef struct {
    ULONG NodeLastSubmittedFenceId[2],NodeLastTerminalFenceId[2],NodeLastCompletedFenceId[2];
    LONG SubmittedFenceIdentityEpoch,SubmitDmaStopping,MiniportDeviceStopped,SubmitDmaLock;
} DXGKRNL_ADAPTER,*PDXGKRNL_ADAPTER;
typedef struct link { struct link *Flink; } LIST_ENTRY;
typedef struct { LIST_ENTRY Entry; ULONGLONG Sequence; } SUBMISSION,*PDXGKVMM_TRACKED_SUBMISSION;
typedef struct allocation {
    struct allocation *BackingAllocation;
    PDXGKRNL_ADAPTER Adapter;
    ULONG LastRefFenceId[2],LastWriteFenceId[2];
    LONG LastRefEpoch,TrackedSubmissionLock,TrackedSubmissionsChangedEvent;
    LIST_ENTRY TrackedSubmissions;
    ULONGLONG TrackedSubmissionSequence,TrackedSubmissionFailureSequence;
    NTSTATUS TrackedSubmissionFailure;
} ALLOCATION,*PDXGKVMM_ALLOCATION;
#define IsListEmpty(l) ((l)->Flink==(l))
#define CONTAINING_RECORD(p,t,f) ((SUBMISSION *)(p))
#define KeAcquireSpinLock(l,i) do { assert(!*(l)); *(l)=1; *(i)=0; } while(0)
#define KeReleaseSpinLock(l,i) do { assert(*(l)==1 && !(i)); *(l)=0; } while(0)
#define InterlockedCompareExchange(p,x,c) (*(p))
#define KeClearEvent(e) (*(e)=0)
#define DxgkRetireCompletedDmaBuffers(a) do { if (trigger==4) trigger=samples+1; } while(0)
#define KeDelayExecutionThread(m,b,t) assert((t)->QuadPart<0 && !"unexpected delay")
#define KeWaitForSingleObject(e,r,m,b,t) assert((t)->QuadPart<0 && !"unexpected wait")
static DXGKRNL_ADAPTER gpu;
static ALLOCATION alloc;
static SUBMISSION packet;
static int samples,action,trigger;
static ULONGLONG KeQueryInterruptTime(void)
{
    assert(!gpu.SubmitDmaLock && !alloc.TrackedSubmissionLock);
    if (++samples==trigger) {
        if (action==1) gpu.NodeLastCompletedFenceId[1]=gpu.NodeLastTerminalFenceId[1]=100;
        if (action==2) alloc.TrackedSubmissions.Flink=&alloc.TrackedSubmissions;
        if (action==3) gpu.SubmitDmaStopping=1;
        if (action==4) {alloc.TrackedSubmissionFailureSequence=3;alloc.TrackedSubmissionFailure=-7;}
    }
    return samples>=trigger ? UINT64_C(100000000) : 0;
}
"""
fixture += '\n'.join(re.findall(r'^#define DXGKP_VIDMM_(?:LOCK_REFERENCE|DESTROY_SUBMITTED_WORK)_TIMEOUT_MS .*$', source, re.M)) + '\n'
for name in ('DxgkpVidMmWaitForAllocationReferences', 'DxgkVidMmSnapshotTrackedSubmissions',
             'DxgkVidMmWaitForSubmissionSequence', 'DxgkVidMmWaitForTrackedSubmissionsEx'):
    fixture += re.search(r'(?ms)^(?:static )?(?:NTSTATUS|ULONGLONG)\n' + name + r'\([^;]*?^\{.*?^\}', source)[0] + '\n'
fixture += r"""
#define CHECK(x) do { if (!(x)) {printf("FAIL %s\n",#x); ++failures;} } while (0)
static void setup(int a,int at)
{
    samples=0;action=a;trigger=at;
    gpu=(DXGKRNL_ADAPTER){.NodeLastSubmittedFenceId={0,100},.NodeLastCompletedFenceId={102,99},
        .NodeLastTerminalFenceId={102,99},.SubmittedFenceIdentityEpoch=4};
    alloc=(ALLOCATION){.Adapter=&gpu,.LastRefEpoch=4,.LastRefFenceId={0,100},.LastWriteFenceId={0,99},
        .TrackedSubmissionSequence=3};
    alloc.TrackedSubmissions.Flink=&alloc.TrackedSubmissions;
}
int main(void)
{
    int failures=0;
    ALLOCATION alias={.BackingAllocation=&alloc};
    packet.Sequence=3;
    setup(1,2);
    CHECK(!DxgkpVidMmWaitForAllocationReferences(&gpu,&alias,100,NULL));
    setup(0,2);
    CHECK(DxgkpVidMmWaitForAllocationReferences(&gpu,&alias,100,NULL)==STATUS_IO_TIMEOUT);
    setup(3,2);
    CHECK(DxgkpVidMmWaitForAllocationReferences(&gpu,&alias,100,NULL)==STATUS_DEVICE_REMOVED);
    setup(2,2); alloc.TrackedSubmissions.Flink=&packet.Entry;
    CHECK(!DxgkVidMmWaitForSubmissionSequence(&alias,3,FALSE));
    setup(4,2); alloc.TrackedSubmissions.Flink=&packet.Entry;
    CHECK(DxgkVidMmWaitForSubmissionSequence(&alias,3,FALSE)==-7);
    setup(0,2); alloc.TrackedSubmissions.Flink=&packet.Entry;
    CHECK(DxgkVidMmWaitForSubmissionSequence(&alias,3,FALSE)==STATUS_GRAPHICS_ALLOCATION_BUSY);
    CHECK(!DxgkVidMmWaitForSubmissionSequence(&alias,2,TRUE));
    setup(1,4);
    CHECK(!DxgkVidMmWaitForTrackedSubmissionsEx(&alias,FALSE,FALSE));
    setup(3,4);
    CHECK(DxgkVidMmWaitForTrackedSubmissionsEx(&alias,FALSE,FALSE)==STATUS_DEVICE_REMOVED);
    setup(0,4);
    CHECK(DxgkVidMmWaitForTrackedSubmissionsEx(&alias,FALSE,FALSE)==STATUS_GRAPHICS_ALLOCATION_BUSY);
    CHECK(!DxgkVidMmWaitForTrackedSubmissionsEx(&alias,TRUE,TRUE));
    CHECK(!alloc.TrackedSubmissionLock && !gpu.SubmitDmaLock);
    return failures!=0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / 'deadline'
    subprocess.run([args.cc, '-std=c11', '-x', 'c', '-', '-o', binary], input=fixture, text=True, check=True)
    raise SystemExit(subprocess.run([binary]).returncode)
