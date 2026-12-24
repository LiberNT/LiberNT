# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check scanout ownership through a failed flip, retry and display mode change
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
directory = args.root / 'drivers/directx/dxgkrnl'
source = (directory / 'present.c').read_text()
display = (directory / 'display.c').read_text()
adapter = (directory / 'adapter.c').read_text()
interrupt = adapter.index('    if (NotifyInterruptData->InterruptType == DXGK_INTERRUPT_CRTC_VSYNC_WITH_MULTIPLANE_OVERLAY2)')
interrupt_end = adapter.index('\n    }', interrupt) + 6


def function(name, source=source):
    start = source.index('\n' + name + '(\n')
    return source[source.rindex('\n', 0, start - 1):source.index('\n}', start) + 2] + '\n'


fixture = r"""
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
typedef int32_t LONG, NTSTATUS, BOOLEAN;
typedef uint32_t UINT,ULONG,D3DDDI_VIDEO_PRESENT_SOURCE_ID;
typedef int64_t LONG64,*PLONG64;
typedef uint64_t ULONG64,ULONGLONG;
typedef void VOID;
typedef struct { LONG64 QuadPart; } LARGE_INTEGER,PHYSICAL_ADDRESS;
#define _In_
#define _Inout_
#define _In_opt_
#define _Out_
#define TRUE 1
#define FALSE 0
#define ASSERT assert
#define NT_SUCCESS(s) ((s)>=0)
#define RTL_NUMBER_OF(a) (sizeof(a)/sizeof(*(a)))
#define RtlZeroMemory(p,n) memset(p,0,n)
#define RtlCopyMemory memcpy
#define DXGKRNL_WARN(...)
#define DXGKRNL_INFO(...)
#define DxgkRequestCompositionRefresh() ((void)0)
#define DxgkFlipCoreRefused(s) ((s)==STATUS_IO_TIMEOUT)
#define DxgkVsyncPowerDemand(a) ((void)0)
#define DXGK_MMIO_FLIP_TIMEOUT_100NS 10
#define DXGK_MMIO_LINK_CONFIG_GRACE_100NS 20
#define KeWaitForSingleObject(a,b,c,d,t) (assert((t)->QuadPart<0 && !"unexpected wait"),0)
#define RXGK_PRESENT_MAX_OVERLAYS 2
#define PAGED_CODE() ((void)0)
#define KeGetCurrentThread() ((void*)1)
enum { STATUS_SUCCESS=0,STATUS_IO_TIMEOUT=-1,STATUS_RETRY=-2,STATUS_DEVICE_REMOVED=-3,
       STATUS_INSUFFICIENT_RESOURCES=-4,STATUS_INVALID_DEVICE_STATE=-5,D3DKMT_DEVICEEXECUTION_ACTIVE=0 };
static LONG InterlockedCompareExchange(volatile LONG *p,LONG n,LONG old)
{ LONG v=*p; if (v==old) *p=n; return v; }
static LONG64 InterlockedCompareExchange64(volatile LONG64 *p,LONG64 n,LONG64 old)
{ LONG64 v=*p; if (v==old) *p=n; return v; }
static LONG InterlockedOr(volatile LONG *p,LONG n) { LONG v=*p; *p|=n; return v; }
typedef struct allocation { int pins,refs; } ALLOC,*PDXGKVMM_ALLOCATION;
typedef struct { PDXGKVMM_ALLOCATION Allocation; UINT LayerIndex; } DXGKRNL_PRESENT_OVERLAY;
typedef struct { int Process; } DXGKRNL_SCANOUT_OWNER;
#define DxgkpReleaseScanoutOwner(o) ((o)->Process=0)
#define DxgkVidMmReleaseSubmissionResidencyPin(a) do { assert((a)->pins>0); (a)->pins--; } while(0)
#define DxgkVidMmDereferenceAllocation(a) do { assert((a)->refs>0); (a)->refs--; } while(0)
typedef struct link { struct link *Flink, *Blink; } LIST_ENTRY,*PLIST_ENTRY;
#define IsListEmpty(l) ((l)->Flink==(l))
#define InitializeListHead(l) ((l)->Flink=(l)->Blink=(l))
#define InsertTailList(l,e) do { (e)->Blink=(l)->Blink;(e)->Flink=(l);(l)->Blink->Flink=(e);(l)->Blink=(e); } while(0)
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY l)
{ PLIST_ENTRY p=l->Flink; l->Flink=p->Flink; p->Flink->Blink=l; return p; }
#define CONTAINING_RECORD(p,t,f) ((t *)((char *)(p)-__builtin_offsetof(t,f)))
static int oom,blocks;
#define ExAllocatePoolWithTag(p,n,t) (oom?NULL:(++blocks,malloc(n)))
#define ExFreePoolWithTag(p,t) (free(p),--blocks)
typedef struct adapter {
    struct queue *PresentQueues;
    ULONG PresentQueueCount;
    LONG PresentQueueStopping,PresentQueueActiveCalls,VBlankResetActive,LinkConfiguringSources,ScanoutModeChangePending;
    LONG64 VBlankResetGeneration,FlipSourceState[32],VsyncScanoutSequence[32],VsyncScanoutAddress[32],VsyncScanoutPresentId[32],ScanoutModeSetGeneration[32],ScanoutSourceSize[32];
    struct sample { LONG64 Address,PresentId; LONG ReportsAddress,ReportsPresentId; } VsyncSamples[32][2];
    LONG VsyncReportsAddress[32],VsyncReportsPresentId[32];
    LONG VsyncPending,MpoPostPresentPending,MpoPostPresentLayers[32];
    LONG MpoPostPresentTarget[32],MpoPostPresentAdapterMask[32];
    LONG64 MpoPostPresentId[32][2];
} GPU,*PDXGKRNL_ADAPTER;
typedef struct sample DXGKP_VSYNC_SAMPLE,*PDXGKP_VSYNC_SAMPLE;
typedef struct { NTSTATUS Status; LONG64 ModeSetGeneration; } DXGK_FLIP_FAULT_CORE,*PDXGK_FLIP_FAULT_CORE;
typedef struct queue {
    GPU *Adapter;
    ULONG VidPnSourceId;
    LONG VSyncWorkQueued,MmioVSyncEvent;
    LONG64 MmioLastFlipSequence,MmioFailureMode;
    NTSTATUS MmioFailureStatus;
    ULONG MmioPendingHandle;
    DXGKRNL_SCANOUT_OWNER MmioPendingOwner;
    PDXGKVMM_ALLOCATION MmioPendingAllocation,MmioCurrentAllocation;
    DXGKRNL_PRESENT_OVERLAY MmioPendingOverlays[2],MmioCurrentOverlays[2];
    LIST_ENTRY HeldScanouts,MmioUnconfirmedList;
    DXGK_FLIP_FAULT_CORE MmioFault;
    ULONG64 MmioFaultClaim;
    struct { void *OwnerThread; } MmioPresentMutex;
} QUEUE,*PDXGKRNL_PRESENT_QUEUE;
typedef struct device { LONG Destroying, ExecutionState; } DEV;
typedef struct { DEV *Device,*Context; } ENTRY,*PDXGKRNL_PRESENT_ENTRY;
static GPU gpu;
static int ticks,complete;
static ULONGLONG KeQueryInterruptTime(void)
{
    if (!ticks++) return 0;
    if (complete) gpu.VsyncScanoutSequence[0]=3;
    return 10;
}
"""
fixture += r"""
#define DXGK_INTERRUPT_CRTC_VSYNC_WITH_MULTIPLANE_OVERLAY2 1
#define DXGKP_MPO_MAX_LAYERS 2
#define DxgkVidPnVsyncSourceFromTarget(a,t) (t)
#define InterlockedExchange64(p,v) (*(p)=(v))
#define InterlockedExchange(p,v) (*(p)=(v))
#define InterlockedIncrement64(p) (++*(p))
typedef struct { UINT LayerIndex; ULONG64 PresentId; struct { BOOLEAN PostPresentNeeded; } Flags; } DXGK_MULTIPLANE_OVERLAY_VSYNC_INFO2;
typedef struct {
    UINT InterruptType;
    struct { BOOLEAN HsyncFlipCompletion; } Flags;
    struct {
        UINT VidPnTargetId,MultiPlaneOverlayVsyncInfoCount,PhysicalAdapterMask;
        DXGK_MULTIPLANE_OVERLAY_VSYNC_INFO2 *pMultiPlaneOverlayVsyncInfo;
    } CrtcVsyncWithMultiPlaneOverlay2;
} NOTIFICATION;
""" + (function('DxgkpPublishVsyncSample', adapter) if 'DxgkpPublishVsyncSample(' in adapter else '') + r"""
static void notify(GPU *Adapter,NOTIFICATION *NotifyInterruptData)
{
""" + adapter[interrupt:interrupt_end] + r"""
}
static int active;
#define DxgkpAcquirePresentQueues(a) (++active)
#define DxgkpReleasePresentQueues(a) (--active)
#define KeSetEvent(e,b,w) (*(e)=1)
#define ExInitializeWorkItem(...) abort()
#define ExQueueWorkItem(...) abort()
typedef struct { QUEUE *Queue; } *PDXGKRNL_VSYNC_WORK;
""" + function('DxgkpNotifyMpoPostPresent')
fixture += function('DxgkFlipCoreWaitStatus', (directory / 'present_queue_core.c').read_text())
if 'DxgkpReadVsyncSample(' in source:
    fixture += function('DxgkpReadVsyncSample')
fixture += function('DxgkpWaitForMmioScanout') + function('DxgkpReleaseScanoutAllocation')
if 'DXGKP_HELD_SCANOUT' in source:
    fixture += source[source.index('typedef struct _DXGKP_HELD_SCANOUT'):source.index('BOOLEAN\nDxgkPresentHasScanoutPins(')]
    for name in ('DxgkpReleaseHeldScanouts','DxgkpPrepareFlipQueue','DxgkpRecordFlipFailure',
                 'DxgkPresentModeCommitted','DxgkpFlipMode'):
        fixture += function(name)
if 'DXGKP_UNCONFIRMED_FLIP' in source:
    core = (directory / 'present_queue_core.c').read_text()
    fixture += source[source.index('typedef struct _DXGKP_UNCONFIRMED_FLIP'):source.index('*PDXGKP_UNCONFIRMED_FLIP;')] + '*PDXGKP_UNCONFIRMED_FLIP;\n'
    fixture += '#define _Out_writes_all_(n)\n'
    fixture += re.search(r'(?m)^#define DXGKP_MMIO_RECLAIM_LIMIT .*\n', source)[0]
    fixture += function('DxgkFlipCoreRecordFault', core) + function('DxgkFlipCoreFaultSuperseded', core)
    for name in ('DxgkpReleaseUnconfirmedFlipList', 'DxgkpReleaseUnconfirmedFlips', 'DxgkpNewClaimEndsFault', 'DxgkpReopenMmioQueue',
                 'DxgkpRecordFlipFailure', 'DxgkPresentModeCommitted', 'DxgkpFlipMode'):
        fixture += function(name)
    fixture += r"""
static ULONG64 claim=1;
static void record(QUEUE *q,NTSTATUS Status,LONG64 mode)
{
    PDXGKVMM_ALLOCATION released; DXGKRNL_PRESENT_OVERLAY overlays[2]; int i;
    (void)mode;
    DxgkpRecordFlipFailure(q,Status,gpu.ScanoutModeSetGeneration[q->VidPnSourceId],claim,&released,overlays);
    DxgkpReleaseScanoutAllocation(released);
    for (i=0;i<2;++i) DxgkpReleaseScanoutAllocation(overlays[i].Allocation);
}
#define DxgkpRecordFlipFailure record
#define DxgkpPrepareFlipQueue(q,m) DxgkpReopenMmioQueue(&gpu,q,claim)
#define DxgkpReleaseHeldScanouts DxgkpReleaseUnconfirmedFlips
#define FAILURE(q) ((q).MmioFault.Status)
"""
else:
    fixture += '#define FAILURE(q) ((q).MmioFailureStatus)\n'
fixture += r"""
static void report(GPU *Adapter,int byAddress,LONG64 address,int byId,LONG64 id)
{
    int i;
    Adapter->VsyncReportsAddress[0]=byAddress;Adapter->VsyncScanoutAddress[0]=address;
    Adapter->VsyncReportsPresentId[0]=byId;Adapter->VsyncScanoutPresentId[0]=id;
    for (i=0;i<2;++i) Adapter->VsyncSamples[0][i]=(struct sample){address,id,byAddress,byId};
}
"""
fixture += function('DxgkPresentHasScanoutPins') + function('DxgkPresentGetScanoutPinCount')
fixture += function('DxgkPresentCopiesFlips') + function('DxgkpCopyFlips')
start = display.index('    if (!ForceDodPresentOnlyPath && !TopologyEmpty)', display.index("The new mode's primary"))
finish = display.index('\n    }', start) + 6
if 'ScanoutModeSetGeneration[SourceId]' in display:
    start = display.rindex('    if (!ForceDodPresentOnlyPath && !TopologyEmpty)', 0, display.index('ScanoutModeSetGeneration[SourceId]'))
fixture += r"""
typedef struct { ULONG VidPnSourceId; } Path;
typedef struct { ULONG NumPaths; Path Paths[3]; } Topology;
static unsigned applied;
#define DxgkVidPnGetCompositorGeneration(a,s) 0
#define DxgkpPinnedScanoutSize(v,s) 0
#define DxgkPresentApplyPendingModeChange(a,s) (++applied)
static void publish(GPU *Adapter, Topology *VidPn, BOOLEAN ForceDodPresentOnlyPath)
{
    BOOLEAN TopologyEmpty = !VidPn->NumPaths;
    ULONG i;
""" + display[start:finish] + r"""
}
static void commit(GPU *Adapter,ULONG SourceId)
{
    Topology single={1,{{SourceId}}};
    publish(Adapter,&single,FALSE);
}
"""
if 'DxgkpPrepareFlipQueue(' not in source and 'DxgkpReopenMmioQueue(' not in source:
    fixture += r"""
#define DxgkpFlipMode(a,i) 0
#define DxgkpReleaseHeldScanouts(q) ((void)0)
#define DxgkpPrepareFlipQueue(q,m) ((q)->MmioFailureStatus)
#define DxgkpCopyFlips(a,i,s,m) DxgkpCopyFlips(a,i,s)
static void DxgkpRecordFlipFailure(QUEUE *Queue,NTSTATUS Status,LONG64 mode)
{
"""
    start = source.index('        if (Status != STATUS_RETRY)\n            Queue->MmioFailureStatus')
    fixture += source[start:source.index('        CompletionStatus =', start)] + '}\n'
if 'DxgkpRetiredPlanes(' in source:
    fixture += function('DxgkpRetiredPlanes')
else:
    start = source.index('    for (OverlayIndex = 0;', source.index('DxgkMpoPrimaryPlane(&Entry->SrcRect, &Entry->DstRect, &BasePlane);'))
    fixture += """
static UINT DxgkpRetiredPlanes(QUEUE *Queue, UINT Count, const DXGKRNL_PRESENT_OVERLAY **Retired)
{
    UINT OverlayIndex, Other, RetiredCount=0;
"""
    fixture += source[start:source.index('    /* An output in HDR',start)].replace('Entry->OverlayCount','Count').replace('= OverlayIndex;', '= &Queue->MmioCurrentOverlays[OverlayIndex];')
    fixture += '    return RetiredCount;\n}\n'
fixture += r"""
#define CHECK(e) do { if (!(e)) {printf("FAIL %s\n",#e); failures++;} } while(0)
int main(void)
{
    int failures=0;
    ALLOC primary={1,1},overlay={1,1},next={1,1},second={1,1},third={1,1};
    const DXGKRNL_PRESENT_OVERLAY *retired[2];
    DEV device={0}; ENTRY e={.Device=&device}; LONG64 observed=0;
    QUEUE q={.Adapter=&gpu,.MmioPresentMutex={.OwnerThread=(void*)1}};
    Topology cloned={3,{{1},{1},{2}}},empty={0};
    gpu.ScanoutModeChangePending=2;
    publish(&gpu,&cloned,TRUE);
    publish(&gpu,&empty,FALSE);
    CHECK(!applied && !DxgkpFlipMode(&gpu,1));
    publish(&gpu,&cloned,FALSE);
    CHECK(DxgkpFlipMode(&gpu,1)==2 && DxgkpFlipMode(&gpu,2)==2 && DxgkpFlipMode(&gpu,0)==0);
    CHECK(applied==1);
    gpu.ScanoutModeChangePending=0;
    gpu.PresentQueues=&q;gpu.PresentQueueCount=1;
    InitializeListHead(&q.HeldScanouts);InitializeListHead(&q.MmioUnconfirmedList);
    complete=1;
    CHECK(DxgkpWaitForMmioScanout(&q,&e,0,TRUE,3,1,(PHYSICAL_ADDRESS){8},0,NULL,&observed)==0 && observed==3);
    ticks=0;report(&gpu,1,7,0,0);
    CHECK(DxgkpWaitForMmioScanout(&q,&e,0,TRUE,3,1,(PHYSICAL_ADDRESS){8},0,NULL,&observed)==STATUS_IO_TIMEOUT);
    LONG64 armId=128;
    complete=0;
    report(&gpu,0,7,0,0);
    DXGK_MULTIPLANE_OVERLAY_VSYNC_INFO2 info={.LayerIndex=0,.PresentId=129};
    NOTIFICATION event={.InterruptType=DXGK_INTERRUPT_CRTC_VSYNC_WITH_MULTIPLANE_OVERLAY2,
                        .Flags={1},.CrtcVsyncWithMultiPlaneOverlay2={0,1,1,&info}};
    q.VSyncWorkQueued=1;
    notify(&gpu,&event);
    CHECK(gpu.MpoPostPresentPending==1 && !gpu.VsyncPending && gpu.VsyncScanoutSequence[0]==3);
    DxgkpNotifyMpoPostPresent(&gpu,0);
    CHECK(q.MmioVSyncEvent && !active && !gpu.MpoPostPresentLayers[0]);
    gpu.MpoPostPresentPending=0;
    info.LayerIndex=1;
    notify(&gpu,&event);
    CHECK(!gpu.MpoPostPresentPending && !gpu.VsyncPending);
    info.LayerIndex=0;
    notify(&gpu,&event);
    gpu.VsyncScanoutSequence[0]=6242;
    ticks=0;
    CHECK(DxgkpWaitForMmioScanout(&q,&e,0,TRUE,6243,1,(PHYSICAL_ADDRESS){0x44f0000},129,&armId,&observed)==0 && observed==6242);
    gpu.VsyncScanoutSequence[0]=6283;
    report(&gpu,0,7,0,128);
    ticks=0;
    CHECK(DxgkpWaitForMmioScanout(&q,&e,0,TRUE,6243,1,(PHYSICAL_ADDRESS){0x44f0000},129,&armId,&observed)==STATUS_IO_TIMEOUT);
    report(&gpu,0,7,1,130);
    ticks=0;
    CHECK(DxgkpWaitForMmioScanout(&q,&e,0,TRUE,6243,1,(PHYSICAL_ADDRESS){0x44f0000},129,&armId,&observed)==0 && observed==6283);
    ticks=0;
    armId=130;
    CHECK(DxgkpWaitForMmioScanout(&q,&e,0,TRUE,6243,1,(PHYSICAL_ADDRESS){0x44f0000},129,&armId,&observed)==STATUS_IO_TIMEOUT);
    ticks=0;
    CHECK(DxgkpWaitForMmioScanout(&q,&e,0,TRUE,6284,1,(PHYSICAL_ADDRESS){0x44f0000},129,NULL,&observed)==STATUS_IO_TIMEOUT);
    armId=128;
    ticks=0;
    report(&gpu,0,7,0,130);
    CHECK(DxgkpWaitForMmioScanout(&q,&e,0,TRUE,6243,1,(PHYSICAL_ADDRESS){0x44f0000},129,&armId,&observed)==0);
    gpu.VBlankResetActive=1;
    ticks=0;
    CHECK(DxgkpWaitForMmioScanout(&q,&e,0,TRUE,6243,1,(PHYSICAL_ADDRESS){0x44f0000},129,&armId,&observed)==STATUS_DEVICE_REMOVED);
    gpu.VBlankResetActive=0;
    q.MmioPendingAllocation=&primary;q.MmioPendingHandle=44;
    q.MmioPendingOverlays[1]=(DXGKRNL_PRESENT_OVERLAY){&overlay,2};q.MmioPendingOwner.Process=1;
    gpu.PresentQueueStopping=1;
    CHECK(DxgkPresentGetScanoutPinCount(&gpu,&overlay)==1);
    LONG64 mode=DxgkpFlipMode(&gpu,0);
    DxgkpRecordFlipFailure(&q,STATUS_IO_TIMEOUT,mode);
    DxgkpCopyFlips(&gpu,0,STATUS_IO_TIMEOUT,mode);
    commit(&gpu,1);
    CHECK(DxgkPresentCopiesFlips(&gpu,0));
    CHECK(DxgkpPrepareFlipQueue(&q,mode)==STATUS_IO_TIMEOUT && q.MmioPendingAllocation==&primary);
    commit(&gpu,0);
    DxgkpCopyFlips(&gpu,0,STATUS_IO_TIMEOUT,mode);
    CHECK(!DxgkPresentCopiesFlips(&gpu,0));
    if (failures) return 1;
    mode=DxgkpFlipMode(&gpu,0);
    oom=1;
    CHECK(DxgkpPrepareFlipQueue(&q,mode)==STATUS_INSUFFICIENT_RESOURCES && q.MmioPendingHandle==44);
    oom=0;
    CHECK(!DxgkpPrepareFlipQueue(&q,mode));
    CHECK(!q.MmioPendingAllocation && !q.MmioPendingHandle && !q.MmioPendingOwner.Process);
    CHECK(primary.pins && overlay.pins && DxgkPresentHasScanoutPins(&gpu));
    CHECK(DxgkPresentGetScanoutPinCount(&gpu,&primary)==1 && DxgkPresentGetScanoutPinCount(&gpu,&overlay)==1);
    CHECK(!DxgkpPrepareFlipQueue(&q,mode));
    CHECK(DxgkpRetiredPlanes(&q,0,retired)==1 && retired[0]->Allocation==&overlay);
    q.MmioPendingAllocation=&second;
    q.MmioPendingOverlays[0]=(DXGKRNL_PRESENT_OVERLAY){&third,1};
    DxgkpRecordFlipFailure(&q,STATUS_IO_TIMEOUT,mode);
    CHECK(DxgkpPrepareFlipQueue(&q,mode)==STATUS_IO_TIMEOUT);
    claim++;
    CHECK(!DxgkpPrepareFlipQueue(&q,mode));
    CHECK(DxgkpRetiredPlanes(&q,0,retired)==2 && retired[0]->LayerIndex!=retired[1]->LayerIndex);
    q.MmioCurrentOverlays[0]=(DXGKRNL_PRESENT_OVERLAY){&next,1};
    q.MmioPendingOverlays[0]=(DXGKRNL_PRESENT_OVERLAY){&next,2};
    CHECK(DxgkpRetiredPlanes(&q,1,retired)==1 && retired[0]->LayerIndex==1);
    q.MmioCurrentOverlays[0].Allocation=NULL;
    q.MmioPendingOverlays[0].Allocation=NULL;
    q.MmioPendingAllocation=&next;
    DxgkpRecordFlipFailure(&q,STATUS_RETRY,mode);
    CHECK(!q.MmioPendingAllocation && !next.pins && !next.refs && !FAILURE(q));
    CHECK(primary.pins && overlay.pins);
    DxgkpReleaseHeldScanouts(&q);
    CHECK(!primary.pins && !primary.refs && !overlay.pins && !overlay.refs && !blocks);
    CHECK(!second.pins && !second.refs && !third.pins && !third.refs);
    DxgkpReleaseHeldScanouts(&q);
    CHECK(!DxgkPresentHasScanoutPins(&gpu));
    return failures!=0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / 'recovery'
    subprocess.run([args.cc, '-std=c11', '-x', 'c', '-', '-o', binary], input=fixture, text=True, check=True)
    raise SystemExit(subprocess.run([binary]).returncode)
