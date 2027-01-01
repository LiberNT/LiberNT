/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A source that was hidden becomes visible with its first new frame on scanout, never before it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ucontext.h>
#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"
#include <hostrt.h>

VOID Step(VOID);
static VOID CopyMemory(PVOID Destination, const VOID *Source, SIZE_T Length);

/* Another processor can run before each access of the driver to the shared state, and in the middle of a copy */
#undef InterlockedExchange
#undef InterlockedExchange64
#undef InterlockedIncrement
#undef InterlockedIncrement64
#undef InterlockedDecrement
#undef InterlockedAnd
#undef InterlockedOr
#undef InterlockedCompareExchange
#undef InterlockedCompareExchange64
#undef RtlCopyMemory
#define InterlockedExchange(Target, Value) (Step(), _InterlockedExchange((Target), (Value)))
#define InterlockedExchange64(Target, Value) (Step(), _InterlockedExchange64((Target), (Value)))
#define InterlockedIncrement(Target) (Step(), _InterlockedIncrement((Target)))
#define InterlockedIncrement64(Target) (Step(), _InterlockedIncrement64((Target)))
#define InterlockedDecrement(Target) (Step(), _InterlockedDecrement((Target)))
#define InterlockedAnd(Target, Value) (Step(), _InterlockedAnd((Target), (Value)))
#define InterlockedOr(Target, Value) (Step(), _InterlockedOr((Target), (Value)))
#define InterlockedCompareExchange(Target, Value, Old) (Step(), _InterlockedCompareExchange((Target), (Value), (Old)))
#define InterlockedCompareExchange64(Target, Value, Old) (Step(), _InterlockedCompareExchange64((Target), (Value), (Old)))
#define RtlCopyMemory(Destination, Source, Length) CopyMemory((Destination), (Source), (Length))

#include "drivers/directx/dxgkrnl/vidpn.c"
#include "drivers/directx/dxgkrnl/display.c"
#include "drivers/directx/dxgkrnl/display_core.c"
#include "drivers/directx/dxgkrnl/adapter.c"
#define DxgkAllocateDmaBufferInSegmentSetWithPrivateData AllocateDmaBuffer
#define DxgkFreeDmaBuffer FreeDmaBuffer
static NTSTATUS AllocateDmaBuffer(PDXGKRNL_ADAPTER a, ULONG Size, ULONG SegmentSet, ULONG PrivateSize, PDXGKRNL_DMA_BUFFER *Buffer);
static VOID FreeDmaBuffer(PDXGKRNL_DMA_BUFFER Buffer);
#include "drivers/directx/dxgkrnl/present.c"
#include "drivers/directx/dxgkrnl/present_queue_core.c"

#define SOURCES 2
#define WIDTH 4
#define HEIGHT 2
#define GENERATION 3
#define OLD_BUFFER 0x1000
#define NEW_BUFFER 0x2000
#define NEWER_BUFFER 0x3000
#define SOURCE_VISIBLE 1

typedef enum _VSYNC_KIND { NamesNothing, NamesAddress, NamesPresent } VSYNC_KIND;
typedef enum _FRAME_KIND { LatchedFlip, LatchedPlane, QueuedCopy, ScreenCopy, FrameKinds } FRAME_KIND;

static const PCSTR FrameName[FrameKinds] =
{
    "a flip by source address", "a flip by overlay plane", "a copy of the present queue", "a copy to the firmware's screen"
};

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKP_COMPOSITOR_SOURCE_OWNER Compositor[SOURCES];
static DXGKVMM_ALLOCATION Buffers[4], Binding;
static DXGKRNL_DMA_BUFFER DmaBuffer;
static ULONG Dma[16], Shadow[WIDTH * HEIGHT], Screen[WIDTH * HEIGHT];
static PDXGKP_VIDPN Driven, Empty;
static KEVENT DwmEvent;

DPT_BANK g_DxgPresentTrace;

static PCSTR Case;
static ULONG Shows, Submissions, DmaBuffers;
static BOOLEAN Visible, RefusesCalls;
static NTSTATUS AddressStatus;
static ULONG64 ShownPresent, NextPresent;

/* The other processor runs on its own stack; it gives way where it would wait */
static ucontext_t MainProcessor, OtherProcessor;
static UCHAR OtherStack[1 << 20];
static VOID (*OtherWork)(VOID);
static BOOLEAN OnOther, OtherRuns;

static BOOLEAN TransactionHeld;
static int StepAt, Steps, TransactionAt, TransactionSteps;
static VOID (*AtStep)(VOID), (*AtTransaction)(VOID), (*AtCopy)(VOID), (*AtBinding)(VOID);

static VOID OtherMain(VOID)
{
    OtherWork();
    OtherRuns = FALSE;
}

static VOID ResumeOther(VOID)
{
    KIRQL Irql = KeGetCurrentIrql();

    HOST_CHECK(OtherRuns && !OnOther);
    if (!OtherRuns || OnOther)
        return;
    HostIrql = PASSIVE_LEVEL;
    OnOther = TRUE;
    swapcontext(&MainProcessor, &OtherProcessor);
    OnOther = FALSE;
    HostIrql = Irql;
}

static VOID GiveWay(VOID)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    swapcontext(&OtherProcessor, &MainProcessor);
}

static VOID RunOther(VOID (*Work)(VOID))
{
    if (OtherRuns)
        HostFail("the other processor is busy");
    OtherWork = Work;
    OtherRuns = TRUE;
    getcontext(&OtherProcessor);
    OtherProcessor.uc_stack.ss_sp = OtherStack;
    OtherProcessor.uc_stack.ss_size = sizeof(OtherStack);
    OtherProcessor.uc_link = &MainProcessor;
    makecontext(&OtherProcessor, OtherMain, 0);
    ResumeOther();
}

static VOID RunHook(VOID (**Hook)(VOID))
{
    VOID (*Routine)(VOID) = *Hook;

    *Hook = NULL;
    if (Routine != NULL)
        Routine();
}

VOID Step(VOID)
{
    if (AtStep != NULL && Steps++ == StepAt)
        RunHook(&AtStep);
}

static VOID CopyMemory(PVOID Destination, const VOID *Source, SIZE_T Length)
{
    RunHook(&AtCopy);
    memcpy(Destination, Source, Length);
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    while (Header->SignalState <= 0)
    {
        if (Timeout != NULL && Timeout->QuadPart == 0)
            return STATUS_TIMEOUT;
        if (!OnOther)
            HostFail("%s: wait on unsignalled object %p would block", Case, Object);
        GiveWay();
        if (Timeout != NULL && Header->SignalState <= 0)
            return STATUS_TIMEOUT;
    }
    if (Header->Type != NotificationEvent)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a)
{
    if (AtTransaction != NULL && TransactionSteps++ == TransactionAt)
        RunHook(&AtTransaction);
    while (TransactionHeld)
    {
        if (!OnOther)
            HostFail("%s: the transaction is taken twice", Case);
        GiveWay();
    }
    if (RefusesCalls)
        return FALSE;
    TransactionHeld = TRUE;
    return TRUE;
}

VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(TransactionHeld);
    TransactionHeld = FALSE;
}

BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { return TRUE; }
VOID DxgkpLoadSourceGamma(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, D3DKMDT_GAMMA_RAMP *Ramp) { }
UINT DxgkChildIntegratedDisplayOrientation(const ULONG *Uids, const UINT *Orientations, ULONG Count, ULONG Uid) { return 0; }
BOOLEAN DxgkSyncHasPeriodicFences(VOID) { return FALSE; }
BOOLEAN DxgkMonitoredInterruptCoreEvaluatesFences(DXGK_INTERRUPT_TYPE Type) { return FALSE; }
VOID DxgkSyncAdvancePeriodicFences(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { }
VOID VidSchNotifyInterrupt(PDXGKRNL_ADAPTER a, const DXGKARGCB_NOTIFY_INTERRUPT_DATA *Data) { }

NTSTATUS NTAPI ZwCreateEvent(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State)
{
    *Handle = &DwmEvent;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

static POBJECT_TYPE EventType;
POBJECT_TYPE *ExEventObjectType = &EventType;

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION Information)
{
    *Object = Handle;
    return STATUS_SUCCESS;
}

NTSTATUS DxgkVidMmEnsureAllocationApertureMapped(PDXGKVMM_ALLOCATION Allocation) { return STATUS_SUCCESS; }
VOID DxgkVidMmReleaseSubmissionResidencyPin(PDXGKVMM_ALLOCATION Allocation) { }
VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation) { }
VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION Allocation) { }
NTSTATUS DxgkVidMmDestroyPresentBinding(PDXGKRNL_DEVICE d, PDXGKVMM_ALLOCATION Allocation) { return STATUS_SUCCESS; }
ULONGLONG DxgkVidMmSnapshotTrackedSubmissions(PDXGKVMM_ALLOCATION Allocation) { return 0; }
NTSTATUS DxgkVidMmWaitForSubmissionSequence(PDXGKVMM_ALLOCATION Allocation, ULONGLONG Sequence, BOOLEAN DoNotWait) { return STATUS_SUCCESS; }

/* The buffers have their address as their handle */
LARGE_INTEGER DxgkVidMmGetAllocationPrimaryAddress(PDXGKVMM_ALLOCATION Allocation)
{
    LARGE_INTEGER Address;

    Address.QuadPart = (LONG64)(ULONG_PTR)Allocation->MiniportHandle;
    return Address;
}

NTSTATUS DxgkVidMmAcquireSubmissionResidencyPinEx(PDXGKVMM_ALLOCATION Allocation, PDXGKRNL_ADAPTER a, PDXGK_ALLOCATIONLIST List, BOOLEAN CpuDirty)
{
    return STATUS_SUCCESS;
}

NTSTATUS DxgkVidMmCreatePresentBinding(PDXGKRNL_DEVICE d, PDXGKVMM_ALLOCATION Allocation, BOOLEAN ReadOnly, BOOLEAN Persistent,
                                       PHANDLE Handle, PDXGKVMM_ALLOCATION *Reference)
{
    RunHook(&AtBinding);
    *Handle = &Binding;
    *Reference = &Binding;
    return STATUS_SUCCESS;
}

static NTSTATUS AllocateDmaBuffer(PDXGKRNL_ADAPTER a, ULONG Size, ULONG SegmentSet, ULONG PrivateSize, PDXGKRNL_DMA_BUFFER *Buffer)
{
    DmaBuffer.VirtualAddress = Dma;
    DmaBuffer.Capacity = sizeof(Dma);
    *Buffer = &DmaBuffer;
    DmaBuffers++;
    return STATUS_SUCCESS;
}

static VOID FreeDmaBuffer(PDXGKRNL_DMA_BUFFER Buffer) { DmaBuffers--; }

BOOLEAN DxgkMeasureDmaPrivateData(PVOID Data, ULONG Size, PVOID Next, ULONG NextSize, PULONG Used)
{
    *Used = 0;
    return TRUE;
}

NTSTATUS VidSchSubmitCommandTracked(PDXGKRNL_ADAPTER a, ULONG Node, ULONG Engine, PDXGKRNL_DMA_BUFFER Buffer, CONST VOID *PrivateData,
                                    ULONG PrivateDataSize, CONST DXGK_ALLOCATIONLIST *Allocations, ULONG AllocationCount,
                                    CONST D3DDDI_PATCHLOCATIONLIST *Patches, ULONG PatchCount, HANDLE DeviceHandle,
                                    HANDLE ContextHandle, LONG Priority, const DXGKRNL_TRACK_DMA_ARGS *Track, ULONG Flags,
                                    ULONG Source, ULONG *Fence)
{
    HOST_CHECK(Track->ProgramSourceScanoutOnRetire);
    *Fence = ++Submissions;
    DmaBuffers--;
    return STATUS_SUCCESS;
}

VOID DxgkPagingNoteBuffer(ULONG Type, ULONG Node, ULONG Bytes, const VOID *Data) { }
VOID DxgkDeviceCompletePresent(PDXGKRNL_DEVICE d, PDXGKRNL_DEVICE_WORK Work, NTSTATUS Status) { }
VOID DxgkDeviceWorkDestroy(PDXGKRNL_DEVICE_WORK Work) { }
VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { }
VOID DxgkDereferenceContext(PDXGKRNL_CONTEXT Context) { }

static NTSTATUS APIENTRY DriverVisibility(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SETVIDPNSOURCEVISIBILITY Args)
{
    HOST_CHECK(TransactionHeld);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(InterlockedCompareExchange(&Adapter.KmdActiveCalls, 0, 0) == 1);
    if (Args->VidPnSourceId != 0)
        return STATUS_SUCCESS;
    Shows += Args->Visible ? 1 : 0;
    Visible = Args->Visible;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DriverSetTimings(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_SETTIMINGSFROMVIDPN Args) { return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DriverSetAddress(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SETVIDPNSOURCEADDRESS Args) { return AddressStatus; }
static NTSTATUS APIENTRY DriverSubmit(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SUBMITCOMMAND Args) { return STATUS_SUCCESS; }

static NTSTATUS APIENTRY DriverSetPlanes(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 Args)
{
    HOST_CHECK(Args->PlaneCount == 1 && Args->ppPlanes[0]->PresentId != 0);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DriverPresent(IN_CONST_HANDLE Context, INOUT_PDXGKARG_PRESENT Args)
{
    Args->pDmaBuffer = (PUCHAR)Args->pDmaBuffer + 4;
    return STATUS_SUCCESS;
}

static PDXGKRNL_PRESENT_QUEUE Queue(ULONG Source)
{
    return &((PDXGKRNL_PRESENT_QUEUE)Adapter.PresentQueues)[Source];
}

static PDXGKP_VIDPN NewVidPn(ULONG Paths)
{
    PDXGKP_VIDPN v = DxgkpAllocateVidPn(&Adapter, 1);
    D3DKMDT_VIDPN_SOURCE_MODE *Source;
    D3DKMDT_VIDPN_TARGET_MODE *Target;

    v->NumSources = SOURCES;
    v->NumTargets = 1;
    v->NumPaths = Paths;
    v->SourceModeSets[0] = DxgkpAllocateSourceModeSet(v, 0);
    v->SourceModeSets[1] = DxgkpAllocateSourceModeSet(v, 1);
    v->TargetModeSets[0] = DxgkpAllocateTargetModeSet(v, 0);
    v->MonitorModeSets[0] = DxgkpAllocateMonitorModeSet(v, 0);
    Source = &v->SourceModeSets[0]->Modes[0];
    RtlZeroMemory(Source, sizeof(*Source));
    Source->Type = D3DKMDT_RMT_GRAPHICS;
    Source->Format.Graphics.PrimSurfSize.cx = Source->Format.Graphics.VisibleRegionSize.cx = WIDTH;
    Source->Format.Graphics.PrimSurfSize.cy = Source->Format.Graphics.VisibleRegionSize.cy = HEIGHT;
    Source->Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
    v->SourceModeSets[0]->NumModes = v->SourceModeSets[0]->NextModeId = 1;
    Target = &v->TargetModeSets[0]->Modes[0];
    RtlZeroMemory(Target, sizeof(*Target));
    Target->VideoSignalInfo.ActiveSize.cx = Target->VideoSignalInfo.TotalSize.cx = WIDTH;
    Target->VideoSignalInfo.ActiveSize.cy = Target->VideoSignalInfo.TotalSize.cy = HEIGHT;
    Target->VideoSignalInfo.VSyncFreq.Numerator = 60;
    Target->VideoSignalInfo.VSyncFreq.Denominator = 1;
    Target->Preference = D3DKMDT_MP_PREFERRED;
    v->TargetModeSets[0]->NumModes = v->TargetModeSets[0]->NextModeId = 1;
    v->Paths[0].ContentTransformation.Scaling = D3DKMDT_VPPS_IDENTITY;
    v->Paths[0].ContentTransformation.Rotation = D3DKMDT_VPPR_IDENTITY;
    return v;
}

/* What the callers of a commit do with its result */
static VOID Commit(PDXGKP_VIDPN v)
{
    DXGKP_DISPLAY_COMMIT_RESULT Result;
    NTSTATUS Status = DxgkpDisplayCommitVidPnCandidateWithTarget(&Adapter, (D3DKMDT_HVIDPN)v, NULL, &Result);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the commit returns 0x%08X", Case, Status);
    Adapter.CommittedWidth = Result.CommittedWidth;
    Adapter.CommittedHeight = Result.CommittedHeight;
    Adapter.VidPnCommitted = Result.VidPnCommitted;
    Adapter.HeadlessDesktop = Result.HeadlessDesktop;
    DxgkVidPnPublishVsyncTargetMap(&Adapter, Result.VidPnCommitted ? (D3DKMDT_HVIDPN)v : NULL);
}

static VOID Drive(VOID) { Commit(Driven); }

/* The last monitor leaves and comes back */
static VOID Return(VOID)
{
    Commit(Empty);
    HOST_CHECK_MSG(!Visible, "%s: a commit without a path leaves the source visible", Case);
    Commit(Driven);
}

static VOID Start(PCSTR Name, BOOLEAN Planes)
{
    ULONG i;

    Case = Name;
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    RtlZeroMemory(&Device, sizeof(Device));
    InitializeListHead(&Adapter.ChildListHead);
    Adapter.MiniportContext = &Miniport;
    Adapter.NumberOfVideoPresentSources = SOURCES;
    Adapter.PostDisplayWidth = WIDTH;
    Adapter.PostDisplayHeight = HEIGHT;
    Adapter.NodeCount = 1;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.SchedulingCaps.VSyncPowerSaveAware = 1;
    KeInitializeMutex(&Adapter.VidPnMutex, 0);
    KeInitializeMutex(&Adapter.VsyncControlMutex, 0);
    KeInitializeMutex(&Adapter.PresentLifecycleMutex, 0);
    KeInitializeEvent(&Adapter.PresentQueueCallsDrainedEvent, NotificationEvent, TRUE);
    Miniport.InitData.s.DxgkDdiSetTimingsFromVidPn = DriverSetTimings;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceVisibility = DriverVisibility;
    Miniport.InitData.s.DxgkDdiSubmitCommand = DriverSubmit;
    if (Planes)
        Miniport.InitData.s.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = DriverSetPlanes;
    else
        Miniport.InitData.s.DxgkDdiSetVidPnSourceAddress = DriverSetAddress;
    Device.Adapter = &Adapter;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Device.hMiniportDevice = &Device;
    DxgkpEnsureSourceOwnerMutex();
    InitializeListHead(&g_CompositorSourceOwnerList);
    for (i = 0; i < SOURCES; i++)
    {
        RtlZeroMemory(&Compositor[i], sizeof(Compositor[i]));
        Compositor[i].SourceId = i;
        Compositor[i].Generation = GENERATION;
        Compositor[i].Width = WIDTH;
        Compositor[i].Height = HEIGHT;
        InsertTailList(&g_CompositorSourceOwnerList, &Compositor[i].Entry);
    }
    AddressStatus = STATUS_SUCCESS;
    Visible = RefusesCalls = FALSE;
    Shows = 0;
    NextPresent = 100;
    HOST_CHECK(DxgkPresentInit(&Adapter) == STATUS_SUCCESS);
    Driven = NewVidPn(1);
    Empty = NewVidPn(0);
    Commit(Driven);
    HOST_CHECK_MSG(!Visible && Shows == 0, "%s: a source without a frame is visible", Case);
}

static VOID Finish(VOID)
{
    HOST_CHECK_MSG(!OtherRuns, "%s: the other processor still waits", Case);
    HOST_CHECK_MSG(!TransactionHeld, "%s: the transaction is still held", Case);
    HOST_CHECK_MSG(Adapter.KmdActiveCalls == 0, "%s: %d driver calls", Case, Adapter.KmdActiveCalls);
    HOST_CHECK_MSG(Adapter.PresentQueueActiveCalls == 0, "%s: %d references to the present queues", Case, Adapter.PresentQueueActiveCalls);
    HOST_CHECK_MSG(DmaBuffers == 0, "%s: %u DMA buffers", Case, DmaBuffers);
    HOST_CHECK_MSG(HostQueuedWorkItems() == 0, "%s: work is queued", Case);
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)Driven);
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)Empty);
    ExFreePoolWithTag(Adapter.PresentQueues, TAG_DXGK_PRESENT);
    OtherRuns = TransactionHeld = FALSE;
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%s: %u allocations, %u frees", Case, HostPoolAllocations, HostPoolFrees);
}

static VOID Hidden(PCSTR When, ULONG Before)
{
    HOST_CHECK_MSG(!Visible && Shows == Before, "%s: %s shows the source, %u times", Case, When, Shows - Before);
    HOST_CHECK_MSG(Adapter.DeferredVisibleSourceMask & SOURCE_VISIBLE, "%s: %s ends the wait for a frame", Case, When);
}

static VOID Shown(PCSTR When, ULONG Before)
{
    HOST_CHECK_MSG(Visible && Shows == Before + 1, "%s: %s shows the source %u times", Case, When, Shows - Before);
    HOST_CHECK_MSG(!(Adapter.DeferredVisibleSourceMask & SOURCE_VISIBLE), "%s: the source still waits after %s", Case, When);
}

static VOID Interrupt(VSYNC_KIND Names, ULONG Source, ULONG Layer, LONG64 Value, BOOLEAN Horizontal)
{
    DXGK_MULTIPLANE_OVERLAY_VSYNC_INFO2 Plane;
    DXGKARGCB_NOTIFY_INTERRUPT_DATA Data;
    KIRQL Irql;

    RtlZeroMemory(&Data, sizeof(Data));
    RtlZeroMemory(&Plane, sizeof(Plane));
    if (Names == NamesPresent)
    {
        Plane.LayerIndex = Layer;
        Plane.PresentId = Value;
        Data.InterruptType = DXGK_INTERRUPT_CRTC_VSYNC_WITH_MULTIPLANE_OVERLAY2;
        Data.CrtcVsyncWithMultiPlaneOverlay2.VidPnTargetId = Source;
        Data.CrtcVsyncWithMultiPlaneOverlay2.MultiPlaneOverlayVsyncInfoCount = 1;
        Data.CrtcVsyncWithMultiPlaneOverlay2.pMultiPlaneOverlayVsyncInfo = &Plane;
        Data.Flags.HsyncFlipCompletion = Horizontal;
    }
    else
    {
        Data.InterruptType = DXGK_INTERRUPT_CRTC_VSYNC;
        Data.CrtcVsync.VidPnTargetId = Source;
        Data.CrtcVsync.PhysicalAddress.QuadPart = Names == NamesAddress ? Value : 0;
    }
    KeRaiseIrql(HIGH_LEVEL, &Irql);
    DxgkCbNotifyInterrupt(&Adapter, &Data);
    KeLowerIrql(Irql);
}

/* The DPC and the worker of a v-sync */
static VOID Deliver(ULONG Source)
{
    KIRQL Irql;

    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    DxgkpNotifyVSync(&Adapter, Source);
    KeLowerIrql(Irql);
    HostRunWorkItems();
}

static VSYNC_KIND VSyncNames;

static VOID VSync(ULONG Source, LONG64 Address)
{
    Interrupt(VSyncNames, Source, 0, VSyncNames == NamesPresent ? (LONG64)ShownPresent : Address, FALSE);
    Deliver(Source);
}

static PDXGKVMM_ALLOCATION Buffer(LONG64 Address)
{
    PDXGKVMM_ALLOCATION Allocation = &Buffers[Address >> 12];

    Allocation->Adapter = &Adapter;
    Allocation->MiniportHandle = (HANDLE)(ULONG_PTR)Address;
    Allocation->SegmentId = 1;
    Allocation->Size = sizeof(Shadow);
    Allocation->CpuAddress = Address == NEW_BUFFER ? Screen : Shadow;
    return Allocation;
}

static VOID NewEntry(PDXGKRNL_PRESENT_ENTRY Entry, DXGKRNL_PRESENT_TYPE Type, ULONG Source, ULONG64 PresentId)
{
    RtlZeroMemory(Entry, sizeof(*Entry));
    Entry->PresentId = PresentId;
    Entry->Type = Type;
    Entry->VidPnSourceId = Source;
    Entry->CompositorGeneration = GENERATION;
    Entry->hSource = 1;
    Entry->SourceAllocation = Buffer(OLD_BUFFER);
    Entry->DstRect.right = Entry->SrcRect.right = WIDTH;
    Entry->DstRect.bottom = Entry->SrcRect.bottom = HEIGHT;
    Entry->Device = &Device;
}

static VOID QueueEntry(const DXGKRNL_PRESENT_ENTRY *Entry)
{
    PDXGKRNL_PRESENT_QUEUE q = Queue(Entry->VidPnSourceId);

    q->Entries[q->Tail] = *Entry;
    q->Tail = (q->Tail + 1) % DXGKRNL_PRESENT_QUEUE_DEPTH;
    q->Count++;
    HOST_CHECK_MSG(DxgkpProcessPresentQueue(&Adapter, Entry->VidPnSourceId, Entry->PresentId) == STATUS_SUCCESS, "%s: the present failed", Case);
}

static FRAME_KIND Kind;
static NTSTATUS FlipStatus;
static ULONG64 FlipPresent;

static VOID Flip(ULONG Source)
{
    DXGKRNL_PRESENT_ENTRY Entry;

    NewEntry(&Entry, DxgkPresentTypeFlip, Source, FlipPresent);
    Entry.SourceAllocation = Buffer(NEW_BUFFER);
    Entry.SourceAllocation->PrimaryVidPnSourceId = Source;
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_ONE;
    FlipStatus = DxgkpExecuteMmioFlip(&Adapter, Queue(Source), &Entry);
    DxgkpReleasePresentEntry(&Entry);
}

static VOID FlipFirst(VOID) { Flip(0); }
static VOID FlipSecond(VOID) { Flip(1); }

static VOID Copy(ULONG Source)
{
    DXGKRNL_PRESENT_ENTRY Entry;

    NewEntry(&Entry, DxgkPresentTypeBlt, Source, NextPresent++);
    Entry.hDestination = 2;
    Entry.DestinationAllocation = Buffer(NEW_BUFFER);
    QueueEntry(&Entry);
}

static VOID CopyToScreen(VOID)
{
    DXGKRNL_SHARED_SURFACE_SNAPSHOT Surface;
    RECT Rect = { 0, 0, WIDTH, HEIGHT };

    RtlZeroMemory(&Surface, sizeof(Surface));
    Surface.ShadowFb = Shadow;
    Surface.ShadowFbSize = sizeof(Shadow);
    Surface.ShadowFbPitch = WIDTH * sizeof(ULONG);
    Surface.PostDisplayVirtualAddress = Screen;
    Surface.PostDisplayMappingSize = sizeof(Screen);
    Surface.PostDisplayPitch = WIDTH * sizeof(ULONG);
    Surface.CommittedWidth = WIDTH;
    Surface.CommittedHeight = HEIGHT;
    HOST_CHECK(DxgkpBlitShadowToGop(&Adapter, &Surface, &Rect) == STATUS_SUCCESS);
}

static BOOLEAN IsFlip(VOID) { return Kind == LatchedFlip || Kind == LatchedPlane; }

/* A flip is armed and waits for its v-sync on the other processor */
static VOID ArmFlip(ULONG Source)
{
    FlipStatus = STATUS_PENDING;
    FlipPresent = NextPresent++;
    RunOther(Source ? FlipSecond : FlipFirst);
    HOST_CHECK_MSG(OtherRuns, "%s: the flip ends without a v-sync, 0x%08X", Case, FlipStatus);
}

static VOID LatchFlip(ULONG Source)
{
    Interrupt(Kind == LatchedPlane ? NamesPresent : NamesAddress, Source, 0, Kind == LatchedPlane ? (LONG64)FlipPresent : NEW_BUFFER, FALSE);
    Deliver(Source);
    if (OtherRuns)
        ResumeOther();
}

static VOID CompleteFlip(VOID)
{
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_SUCCESS, "%s: the flip ends with 0x%08X", Case, FlipStatus);
}

/* A whole frame on a source */
static VOID Frame(ULONG Source)
{
    if (IsFlip())
    {
        ArmFlip(Source);
        LatchFlip(Source);
        CompleteFlip();
    }
    else if (Kind == QueuedCopy)
    {
        Copy(Source);
    }
    else if (Source == 0)
    {
        CopyToScreen();
    }
}

static VOID FrameFirst(VOID) { Frame(0); }

static VOID StartKind(VOID)
{
    Start(FrameName[Kind], Kind == LatchedPlane);
}

static VOID FirstFrame(VOID)
{
    LONG Frames, Others;

    StartKind();
    Frame(1);
    Hidden("a frame of another source", 0);
    Others = DxgkPresentGetFrameCount(&Adapter, 1);
    Frame(0);
    Shown("the first frame", 0);
    Frames = DxgkPresentGetFrameCount(&Adapter, 0);
    Frame(0);
    Frame(1);
    Shown("every later frame", 0);
    HOST_CHECK_MSG(Frames == 1 && DxgkPresentGetFrameCount(&Adapter, 0) == 2, "%s: %d frames", Case, Frames);
    HOST_CHECK_MSG(Others == (Kind != ScreenCopy) && DxgkPresentGetFrameCount(&Adapter, 1) == 2 * Others, "%s: %d other frames", Case, Others);
    Drive();
    HOST_CHECK_MSG(Visible && Shows == 2, "%s: a commit of a source that shows frames makes it wait", Case);
    Finish();
}

/* However many frames it showed before, a source that returns waits for a new one */
static VOID ReturnedSource(VOID)
{
    ULONG Before;

    StartKind();
    Frame(0);
    Frame(0);
    Before = Shows;
    Return();
    Hidden("the return", Before);
    Drive();
    Hidden("another commit", Before);
    Frame(1);
    Hidden("a frame of another source", Before);
    Frame(0);
    Shown("the first new frame", Before);
    Return();
    Hidden("the second return", Before + 1);
    Frame(0);
    Shown("the first frame after the second return", Before + 1);
    Finish();
}

/* A frame that began before the source left does not show it after it returned */
static VOID FrameFromBefore(VOID)
{
    ULONG Before;

    StartKind();
    Frame(0);
    Before = Shows;
    if (IsFlip())
    {
        ArmFlip(0);
        Return();
        LatchFlip(0);
        CompleteFlip();
    }
    else
    {
        AtCopy = Return;
        Frame(0);
        HOST_CHECK(AtCopy == NULL);
    }
    Hidden("a frame from before the return", Before);
    Drive();
    Hidden("a commit after a frame from before the return", Before);
    Frame(0);
    Shown("the first new frame", Before);
    Finish();
}

/* A frame from before the source left ends after a new one: a commit still finds the new one */
static VOID OldFrameEndsLast(VOID)
{
    ULONG Before;

    StartKind();
    Frame(0);
    Return();
    Before = Shows;
    ArmFlip(0);
    Return();
    CopyToScreen();
    Shown("a new frame before the old one ends", Before);
    LatchFlip(0);
    CompleteFlip();
    Drive();
    HOST_CHECK_MSG(Visible && Shows == Before + 2, "%s: a commit forgets the new frame", Case);
    Finish();
}

/* A frame does not show a source that no path drives */
static VOID UndrivenSource(VOID)
{
    StartKind();
    Commit(Empty);
    Frame(0);
    HOST_CHECK_MSG(!Visible && Shows == 0, "%s: a source without a path becomes visible", Case);
    Drive();
    Frame(0);
    HOST_CHECK_MSG(Visible && Shows == 1, "%s: the source is shown %u times", Case, Shows);
    Finish();
}

/* The source leaves and returns before one of the transactions of its frame */
static VOID ReturnDuringFrame(VOID)
{
    BOOLEAN Reached = TRUE;
    ULONG Before;

    for (TransactionAt = 0; Reached; TransactionAt++)
    {
        StartKind();
        Before = Shows;
        TransactionSteps = 0;
        AtTransaction = Return;
        Frame(0);
        Reached = AtTransaction == NULL;
        AtTransaction = NULL;
        if (Reached)
        {
            Hidden("a frame whose source returned meanwhile", Before);
            Frame(0);
        }
        Shown("the next frame", Before);
        Finish();
    }
    HOST_CHECK_MSG(TransactionAt > 1 + IsFlip(), "%s: %d transactions", Case, TransactionAt - 1);
}

static VOID FlipReachesScreen(VOID) { LatchFlip(0); }
static VOID WholeFrame(VOID) { RunOther(FrameFirst); }

/* A frame that comes in before any access of a commit to the shared state shows the source exactly once */
static VOID FrameDuringCommit(BOOLEAN AfterReturn)
{
    BOOLEAN Reached = TRUE;
    ULONG Before;

    for (StepAt = 0; Reached; StepAt++)
    {
        StartKind();
        if (AfterReturn)
        {
            Frame(0);
            Commit(Empty);
        }
        Before = Shows;
        if (AfterReturn)
            Drive();
        if (IsFlip())
            ArmFlip(0);
        Steps = 0;
        AtStep = IsFlip() ? FlipReachesScreen : WholeFrame;
        Drive();
        Reached = AtStep == NULL;
        AtStep = NULL;
        if (Reached)
        {
            if (OtherRuns)
                ResumeOther();
            Shown("a frame during a commit", Before);
        }
        else if (IsFlip())
        {
            LatchFlip(0);
        }
        Finish();
    }
    HOST_CHECK_MSG(StepAt > 10, "%s: %d accesses", Case, StepAt - 1);
}

/* The driver refuses calls when the first frame is on the screen: the source becomes visible with the next one */
static VOID Refuse(VOID) { RefusesCalls = TRUE; }

static VOID RefusedFrame(VOID)
{
    StartKind();
    TransactionSteps = 0;
    TransactionAt = IsFlip();
    AtTransaction = Refuse;
    Frame(0);
    HOST_CHECK(AtTransaction == NULL);
    Hidden("a frame while the driver refuses calls", 0);
    RefusesCalls = FALSE;
    Frame(0);
    Shown("a frame after the driver refused calls", 0);
    Finish();
}

static VOID Submit(ULONG64 PresentId)
{
    DXGKRNL_PRESENT_ENTRY Entry;

    NewEntry(&Entry, DxgkPresentTypeFlip, 0, PresentId);
    QueueEntry(&Entry);
}

/* The GPU executed the flip: retirement programs its source */
static NTSTATUS Retire(ULONG64 PresentId, LONG64 Address)
{
    return DxgkpProgramSharedPrimaryScanout(&Adapter, Buffer(Address), 0, 1, PresentId, D3DDDI_FLIPINTERVAL_ONE, &Device, 0,
                                            GENERATION, TRUE);
}

typedef enum _FLIP_KIND { ByAddress, ByPlane, ByGpu } FLIP_KIND;

static VOID StartSubmitted(FLIP_KIND Flips, VSYNC_KIND Names)
{
    static CHAR Name[96];
    static const PCSTR FlipName[] = { "source address", "overlay plane", "GPU" };
    static const PCSTR Reports[] = { "nothing", "the buffer", "the present" };

    _snprintf(Name, sizeof(Name), "a submitted flip by %s, v-syncs name %s", FlipName[Flips], Reports[Names]);
    Start(Name, Flips == ByPlane);
    Miniport.InitData.s.DxgkDdiPresent = DriverPresent;
    Adapter.DriverCapsWddmVersion = DXGKDDI_WDDMv2_7;
    Adapter.FlipCaps.FlipOnVSyncMmIo = Flips != ByGpu;
    VSyncNames = Names;
}

static VOID Read(VOID)
{
    BOOLEAN Dropped;
    ULONG64 PresentId;

    HOST_CHECK(DxgkpRunPresentQueueHead(&Adapter, 0, &PresentId, &Dropped) == STATUS_NO_MORE_ENTRIES);
    HOST_CHECK(PresentId == 0 && !Dropped);
}

static VOID StillHidden(PCSTR When, ULONG Before)
{
    Read();
    Hidden(When, Before);
    Drive();
    Hidden(When, Before);
}

/* A submitted flip is on the screen once its source was programmed and a v-sync shows that */
static VOID SubmittedFlip(FLIP_KIND Flips, VSYNC_KIND Names)
{
    BOOLEAN Reported = Names == NamesAddress || (Names == NamesPresent && Flips == ByPlane);
    ULONG Before, i;

    StartSubmitted(Flips, Names);
    ShownPresent = 5;
    Submit(5);
    Hidden("a queued flip", 0);
    HOST_CHECK(Retire(5, OLD_BUFFER) == STATUS_SUCCESS);
    VSync(0, OLD_BUFFER);
    Shown("the first flip", 0);
    AtBinding = Return;
    Before = Shows;
    Submit(6);
    HOST_CHECK(AtBinding == NULL);
    Submit(7);
    StillHidden("a queued flip", Before);
    VSync(0, OLD_BUFFER);
    StillHidden("a v-sync before the flip", Before);
    HOST_CHECK(Retire(6, OLD_BUFFER) == STATUS_SUCCESS);
    StillHidden("the flip from before the return", Before);
    VSync(0, OLD_BUFFER);
    VSync(0, OLD_BUFFER);
    StillHidden("the v-sync of the flip from before the return", Before);
    Submit(8);
    VSync(0, OLD_BUFFER);
    StillHidden("a v-sync before the flip is programmed", Before);
    for (i = 0; i < 2 * DXGK_VSYNC_POWER_IDLE_PULSES; i++)
        VSync(0, OLD_BUFFER);
    HOST_CHECK_MSG(Adapter.VsyncPower.IdlePulses == 0, "%s: v-syncs may stop while a flip is followed", Case);
    if (Flips == ByAddress)
    {
        AddressStatus = STATUS_INVALID_PARAMETER;
        HOST_CHECK(Retire(7, NEW_BUFFER) == STATUS_INVALID_PARAMETER);
        AddressStatus = STATUS_SUCCESS;
        VSync(0, OLD_BUFFER);
        StillHidden("a flip that could not be programmed", Before);
        HOST_CHECK(Retire(8, NEW_BUFFER) == STATUS_SUCCESS);
    }
    else
    {
        HOST_CHECK(Retire(7, NEW_BUFFER) == STATUS_SUCCESS);
    }
    StillHidden("a programmed flip", Before);
    VSync(1, NEW_BUFFER);
    StillHidden("a v-sync of another source", Before);
    if (Reported)
    {
        VSync(0, OLD_BUFFER);
        StillHidden("a v-sync that reports the old buffer", Before);
        Interrupt(NamesPresent, 0, 1, 9, TRUE);
        Deliver(0);
        StillHidden("a horizontal sync of another plane", Before);
        Interrupt(NamesPresent, 0, 0, 5, TRUE);
        Deliver(0);
        StillHidden("a horizontal sync of the old present", Before);
    }
    ShownPresent = 7;
    Interrupt(Names, 0, 0, Names == NamesPresent ? 7 : NEW_BUFFER, FALSE);
    HOST_CHECK(Retire(9, NEWER_BUFFER) == STATUS_SUCCESS);
    Deliver(0);
    Shown("the v-sync of the flip", Before);
    for (i = 0; i < DXGK_VSYNC_POWER_IDLE_PULSES - 1; i++)
        VSync(0, NEWER_BUFFER);
    Shown("later v-syncs", Before);
    HOST_CHECK_MSG(Adapter.VsyncPower.IdlePulses != 0, "%s: a flip is followed after it was shown", Case);
    Finish();
}

/* A source whose flip never reached the screen waits for the first flip submitted after it returned */
static VOID FlipsAroundReturn(VOID)
{
    StartSubmitted(ByAddress, NamesNothing);
    Submit(6);
    Return();
    Submit(7);
    HOST_CHECK(Retire(6, OLD_BUFFER) == STATUS_SUCCESS);
    VSync(0, OLD_BUFFER);
    StillHidden("a flip from before the return", 0);
    HOST_CHECK(Retire(7, NEW_BUFFER) == STATUS_SUCCESS);
    StillHidden("a programmed flip", 0);
    VSync(0, NEW_BUFFER);
    Shown("the v-sync of the new flip", 0);
    Finish();
}

/* V-syncs that stopped while nothing waited for one start again for a submitted flip */
static VOID StoppedVSyncs(VOID)
{
    StartSubmitted(ByAddress, NamesNothing);
    Adapter.PresentTimerParked = TRUE;
    Adapter.VsyncPower.Saved = 1;
    Submit(6);
    HOST_CHECK(Adapter.VsyncPower.Saved == 0 && !Adapter.PresentTimerParked);
    Finish();
}

/* The driver refuses calls when a copy is on the screen: the source becomes visible with the next flip */
static VOID RefusedCopy(VOID)
{
    StartSubmitted(ByAddress, NamesNothing);
    RefusesCalls = TRUE;
    CopyToScreen();
    Hidden("a copy while the driver refuses calls", 0);
    RefusesCalls = FALSE;
    Submit(6);
    Shown("a flip after the refused copy", 0);
    Finish();
}

/* The driver refuses calls at the v-sync that shows the flip */
static VOID RefusedSubmittedFlip(BOOLEAN NextFlip)
{
    StartSubmitted(ByAddress, NamesNothing);
    Submit(6);
    HOST_CHECK(Retire(6, NEW_BUFFER) == STATUS_SUCCESS);
    RefusesCalls = TRUE;
    VSync(0, NEW_BUFFER);
    Hidden("a v-sync while the driver refuses calls", 0);
    RefusesCalls = FALSE;
    if (NextFlip)
        Submit(7);
    else
        VSync(0, NEW_BUFFER);
    Shown(NextFlip ? "a flip after the driver refused calls" : "a v-sync after the driver refused calls", 0);
    VSync(0, NEW_BUFFER);
    Shown("later v-syncs", 0);
    Finish();
}

/* A reset gives up the flips it finds */
static VOID ResetDuringFlip(BOOLEAN Programmed)
{
    StartSubmitted(ByAddress, NamesNothing);
    Submit(6);
    if (Programmed)
        HOST_CHECK(Retire(6, NEW_BUFFER) == STATUS_SUCCESS);
    Adapter.VBlankResetActive = 1;
    DxgkPresentRetireScanout(&Adapter);
    Adapter.VBlankResetActive = 0;
    VSync(0, NEW_BUFFER);
    VSync(0, NEW_BUFFER);
    Hidden("a flip from before a reset", 0);
    HOST_CHECK_MSG(Adapter.VsyncPower.IdlePulses != 0, "%s: a flip from before a reset is followed", Case);
    Submit(7);
    HOST_CHECK(Retire(7, NEW_BUFFER) == STATUS_SUCCESS);
    Hidden("a programmed flip after a reset", 0);
    VSync(0, NEW_BUFFER);
    Shown("the first flip after a reset", 0);
    Finish();
}

static VOID OldAddress(VOID) { Interrupt(NamesAddress, 0, 0, OLD_BUFFER, FALSE); }
static VOID OldPresent(VOID) { Interrupt(NamesPresent, 0, 0, 5, FALSE); }
static VOID OldBoth(VOID) { OldPresent(); OldAddress(); }
static VOID ReadElsewhere(VOID) { RunOther(Read); }

/* No mix of two v-syncs that both report the old buffer shows a submitted flip */
static VOID MixedReports(VOID (*Earlier)(VOID), VOID (*Runs)(VOID), VOID (*Meanwhile)(VOID))
{
    BOOLEAN Reached = TRUE;

    for (StepAt = 0; Reached; StepAt++)
    {
        StartSubmitted(ByPlane, NamesPresent);
        Case = "a submitted flip between two reports";
        Submit(7);
        HOST_CHECK(Retire(7, NEW_BUFFER) == STATUS_SUCCESS);
        Earlier();
        Steps = 0;
        AtStep = Meanwhile;
        Runs();
        Reached = AtStep == NULL;
        AtStep = NULL;
        Read();
        HOST_CHECK_MSG(!Visible, "%s: the old buffer is shown before access %d", Case, StepAt);
        Interrupt(NamesPresent, 0, 0, 7, FALSE);
        Read();
        HOST_CHECK_MSG(Visible && Shows == 1, "%s: the flip is shown %u times before access %d", Case, Shows, StepAt);
        Finish();
    }
    HOST_CHECK_MSG(StepAt > 5, "%s: %d accesses", Case, StepAt - 1);
}

/* The same for the wait of a flip that the present queue programs itself */
static VOID MixedReportsOfWait(VOID (*Earlier)(VOID), VOID (*Later)(VOID))
{
    BOOLEAN Reached = TRUE;

    for (StepAt = 0; Reached; StepAt++)
    {
        Kind = LatchedPlane;
        Start("a waiting flip between two reports", TRUE);
        ArmFlip(0);
        Earlier();
        ResumeOther();
        Steps = 0;
        AtStep = ResumeOther;
        Later();
        Reached = AtStep == NULL;
        AtStep = NULL;
        HOST_CHECK_MSG(OtherRuns && !Visible, "%s: the flip ends with the old buffer before access %d", Case, StepAt);
        if (OtherRuns)
            LatchFlip(0);
        CompleteFlip();
        Shown("the v-sync of the flip", 0);
        Finish();
    }
    HOST_CHECK_MSG(StepAt > 5, "%s: %d accesses", Case, StepAt - 1);
}

int main(void)
{
    FLIP_KIND Flips;
    VSYNC_KIND Names;

    for (Kind = 0; Kind < FrameKinds; Kind++)
    {
        FirstFrame();
        ReturnedSource();
        FrameFromBefore();
        ReturnDuringFrame();
        FrameDuringCommit(FALSE);
        FrameDuringCommit(TRUE);
        RefusedFrame();
        if (IsFlip())
            OldFrameEndsLast();
        else
            UndrivenSource();
    }
    for (Flips = ByAddress; Flips <= ByGpu; Flips++)
    {
        for (Names = NamesNothing; Names <= NamesPresent; Names++)
            SubmittedFlip(Flips, Names);
    }
    FlipsAroundReturn();
    StoppedVSyncs();
    RefusedCopy();
    RefusedSubmittedFlip(TRUE);
    RefusedSubmittedFlip(FALSE);
    ResetDuringFlip(FALSE);
    ResetDuringFlip(TRUE);
    MixedReports(OldAddress, OldPresent, ReadElsewhere);
    MixedReports(OldPresent, OldAddress, ReadElsewhere);
    MixedReports(OldAddress, Read, OldPresent);
    MixedReports(OldPresent, Read, OldAddress);
    MixedReports(OldPresent, Read, OldBoth);
    MixedReportsOfWait(OldAddress, OldPresent);
    MixedReportsOfWait(OldPresent, OldAddress);
    return HOST_CHECK_DONE();
}
