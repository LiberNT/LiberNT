/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A flip refused while another program's engine is reset waits for the reset and is then shown
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ucontext.h>
#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"
#include <hostrt.h>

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
#define NEW_BUFFER 0x2000

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKP_COMPOSITOR_SOURCE_OWNER Compositor[SOURCES];
static DXGKVMM_ALLOCATION Buffers[4], Binding;
static DXGKRNL_DMA_BUFFER DmaBuffer;
static ULONG Dma[16];
static PDXGKP_VIDPN Driven;
static KEVENT DwmEvent;

DPT_BANK g_DxgPresentTrace;

static PCSTR Case;
static ULONG DmaBuffers, Addresses, Presents, Waits, ResetsLeft, BindingsCreated, BindingsDestroyed;
static LONG Pins, PinsTaken;
static BOOLEAN RefusesCalls, WaitResult, TransactionHeld;
static VOID (*AtRefusal)(VOID);

static ucontext_t MainProcessor, OtherProcessor;
static UCHAR OtherStack[1 << 20];
static VOID (*OtherWork)(VOID);
static BOOLEAN OnOther, OtherRuns;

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
    if (Header->Type == MutantObject)
        ((PKMUTANT)Object)->OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK_MSG(!TransactionHeld, "%s: the transaction is taken twice", Case);
    if (RefusesCalls)
    {
        RunHook(&AtRefusal);
        return FALSE;
    }
    TransactionHeld = TRUE;
    return TRUE;
}

VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(TransactionHeld);
    TransactionHeld = FALSE;
}

static PDXGKRNL_PRESENT_QUEUE Queue(ULONG Source)
{
    return &((PDXGKRNL_PRESENT_QUEUE)Adapter.PresentQueues)[Source];
}

BOOLEAN DxgkWaitOutKmdReset(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d)
{
    HOST_CHECK_MSG(a == &Adapter && d == &Device, "%s: the wait is for another adapter or device", Case);
    HOST_CHECK_MSG(Adapter.KmdCallsBlocked != 0, "%s: the flip waits for a reset that is not running", Case);
    HOST_CHECK_MSG(!TransactionHeld, "%s: the flip waits with the transaction held", Case);
    HOST_CHECK_MSG(Pins == 0, "%s: the flip waits with %d buffers pinned", Case, Pins);
    HOST_CHECK_MSG(Queue(0)->MmioPresentMutex.Header.SignalState > 0, "%s: the flip waits with its queue locked", Case);
    HOST_CHECK_MSG(Adapter.KmdActiveCalls == 0, "%s: the flip waits inside %d driver calls", Case, Adapter.KmdActiveCalls);
    Waits++;
    if (!WaitResult)
        return FALSE;
    if (ResetsLeft != 0 && --ResetsLeft == 0)
    {
        Adapter.KmdCallsBlocked = 0;
        RefusesCalls = FALSE;
    }
    return TRUE;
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
VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation) { }
VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION Allocation) { }
ULONGLONG DxgkVidMmSnapshotTrackedSubmissions(PDXGKVMM_ALLOCATION Allocation) { return 0; }
NTSTATUS DxgkVidMmWaitForSubmissionSequence(PDXGKVMM_ALLOCATION Allocation, ULONGLONG Sequence, BOOLEAN DoNotWait) { return STATUS_SUCCESS; }

NTSTATUS DxgkVidMmDestroyPresentBinding(PDXGKRNL_DEVICE d, PDXGKVMM_ALLOCATION Allocation)
{
    HOST_CHECK_MSG(Allocation == &Binding, "%s: another binding is destroyed", Case);
    BindingsDestroyed++;
    return STATUS_SUCCESS;
}

LARGE_INTEGER DxgkVidMmGetAllocationPrimaryAddress(PDXGKVMM_ALLOCATION Allocation)
{
    LARGE_INTEGER Address;

    Address.QuadPart = (LONG64)(ULONG_PTR)Allocation->MiniportHandle;
    return Address;
}

NTSTATUS DxgkVidMmAcquireSubmissionResidencyPinEx(PDXGKVMM_ALLOCATION Allocation, PDXGKRNL_ADAPTER a, PDXGK_ALLOCATIONLIST List, BOOLEAN CpuDirty)
{
    Pins++;
    PinsTaken++;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmReleaseSubmissionResidencyPin(PDXGKVMM_ALLOCATION Allocation)
{
    HOST_CHECK(Pins > 0);
    Pins--;
}

NTSTATUS DxgkVidMmCreatePresentBinding(PDXGKRNL_DEVICE d, PDXGKVMM_ALLOCATION Allocation, BOOLEAN ReadOnly, BOOLEAN Persistent,
                                       PHANDLE Handle, PDXGKVMM_ALLOCATION *Reference)
{
    HOST_CHECK_MSG(BindingsCreated == BindingsDestroyed, "%s: a second binding is created while one is alive", Case);
    BindingsCreated++;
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

VOID DxgkPagingNoteBuffer(ULONG Type, ULONG Node, ULONG Bytes, const VOID *Data) { }
static ULONG Faults, Refreshes;
VOID DxgkRequestCompositionRefresh(VOID) { Refreshes++; }
VOID DxgkDeviceCompletePresent(PDXGKRNL_DEVICE d, PDXGKRNL_DEVICE_WORK Work, NTSTATUS Status)
{
    if (!NT_SUCCESS(Status) && Status != STATUS_GRAPHICS_PRESENT_OCCLUDED)
        Faults++;
}

static NTSTATUS AddressStatus;
static ULONG64 FlipGeneration = GENERATION;
VOID DxgkDeviceWorkDestroy(PDXGKRNL_DEVICE_WORK Work) { }
VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { }
VOID DxgkDereferenceContext(PDXGKRNL_CONTEXT Context) { }

static NTSTATUS APIENTRY DriverVisibility(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SETVIDPNSOURCEVISIBILITY Args) { return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DriverSetTimings(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_SETTIMINGSFROMVIDPN Args) { return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DriverSubmit(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SUBMITCOMMAND Args) { return STATUS_SUCCESS; }

static NTSTATUS APIENTRY DriverSetAddress(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SETVIDPNSOURCEADDRESS Args)
{
    HOST_CHECK_MSG(TransactionHeld, "%s: the source is programmed outside the transaction", Case);
    HOST_CHECK_MSG(Args->PrimaryAddress.QuadPart == NEW_BUFFER, "%s: the source is programmed with another buffer", Case);
    Addresses++;
    return AddressStatus;
}

static NTSTATUS APIENTRY DriverPresent(IN_CONST_HANDLE Context, INOUT_PDXGKARG_PRESENT Args)
{
    HOST_CHECK_MSG(TransactionHeld, "%s: the flip is built outside the transaction", Case);
    HOST_CHECK_MSG(Context == &Device, "%s: the flip is built for another device", Case);
    HOST_CHECK_MSG(Args->pAllocationList[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation == &Binding, "%s: the flip is built without its binding", Case);
    Presents++;
    return STATUS_SUCCESS;
}

static PDXGKP_VIDPN NewVidPn(VOID)
{
    PDXGKP_VIDPN v = DxgkpAllocateVidPn(&Adapter, 1);
    D3DKMDT_VIDPN_SOURCE_MODE *Source;
    D3DKMDT_VIDPN_TARGET_MODE *Target;

    v->NumSources = SOURCES;
    v->NumTargets = 1;
    v->NumPaths = 1;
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

static VOID Start(PCSTR Name)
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
    Adapter.MiniportCallbacksValid = 1;
    Adapter.SchedulingCaps.VSyncPowerSaveAware = 1;
    KeInitializeMutex(&Adapter.VidPnMutex, 0);
    KeInitializeMutex(&Adapter.VsyncControlMutex, 0);
    KeInitializeMutex(&Adapter.PresentLifecycleMutex, 0);
    KeInitializeEvent(&Adapter.PresentQueueCallsDrainedEvent, NotificationEvent, TRUE);
    Miniport.InitData.s.DxgkDdiSetTimingsFromVidPn = DriverSetTimings;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceVisibility = DriverVisibility;
    Miniport.InitData.s.DxgkDdiSubmitCommand = DriverSubmit;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceAddress = DriverSetAddress;
    Miniport.InitData.s.DxgkDdiPresent = DriverPresent;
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
    RefusesCalls = FALSE;
    WaitResult = TRUE;
    Addresses = Presents = Waits = ResetsLeft = BindingsCreated = BindingsDestroyed = 0;
    Pins = PinsTaken = 0;
    AtRefusal = NULL;
    HOST_CHECK(DxgkPresentInit(&Adapter) == STATUS_SUCCESS);
    Driven = NewVidPn();
    Commit(Driven);
}

static VOID Finish(LONG ScanoutPins)
{
    HOST_CHECK_MSG(!OtherRuns, "%s: the other processor still waits", Case);
    HOST_CHECK_MSG(!TransactionHeld, "%s: the transaction is still held", Case);
    HOST_CHECK_MSG(Pins == ScanoutPins, "%s: %d buffers stay pinned", Case, Pins);
    HOST_CHECK_MSG(BindingsDestroyed == BindingsCreated, "%s: %u bindings created, %u destroyed", Case, BindingsCreated, BindingsDestroyed);
    HOST_CHECK_MSG(Adapter.KmdActiveCalls == 0, "%s: %d driver calls", Case, Adapter.KmdActiveCalls);
    HOST_CHECK_MSG(Adapter.PresentQueueActiveCalls == 0, "%s: %d references to the present queues", Case, Adapter.PresentQueueActiveCalls);
    HOST_CHECK_MSG(DmaBuffers == 0, "%s: %u DMA buffers", Case, DmaBuffers);
    HOST_CHECK_MSG(HostQueuedWorkItems() == 0, "%s: work is queued", Case);
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)Driven);
    ExFreePoolWithTag(Adapter.PresentQueues, TAG_DXGK_PRESENT);
    OtherRuns = TransactionHeld = FALSE;
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%s: %u allocations, %u frees", Case, HostPoolAllocations, HostPoolFrees);
}

static VOID VSync(VOID)
{
    DXGKARGCB_NOTIFY_INTERRUPT_DATA Data;
    KIRQL Irql;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.InterruptType = DXGK_INTERRUPT_CRTC_VSYNC;
    Data.CrtcVsync.VidPnTargetId = 0;
    Data.CrtcVsync.PhysicalAddress.QuadPart = NEW_BUFFER;
    KeRaiseIrql(HIGH_LEVEL, &Irql);
    DxgkCbNotifyInterrupt(&Adapter, &Data);
    KeLowerIrql(Irql);
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    DxgkpNotifyVSync(&Adapter, 0);
    KeLowerIrql(Irql);
    HostRunWorkItems();
}

static PDXGKVMM_ALLOCATION NewBuffer(VOID)
{
    PDXGKVMM_ALLOCATION Allocation = &Buffers[NEW_BUFFER >> 12];

    Allocation->Adapter = &Adapter;
    Allocation->MiniportHandle = (HANDLE)(ULONG_PTR)NEW_BUFFER;
    Allocation->SegmentId = 1;
    Allocation->PrimaryVidPnSourceId = 0;
    return Allocation;
}

static VOID ResetEnds(VOID);
static NTSTATUS FlipStatus;
static DXGKRNL_PRESENT_ENTRY Entry;

static VOID Flip(VOID)
{
    RtlZeroMemory(&Entry, sizeof(Entry));
    Entry.PresentId = 7;
    Entry.Type = DxgkPresentTypeFlip;
    Entry.VidPnSourceId = 0;
    Entry.CompositorGeneration = FlipGeneration;
    Entry.hSource = 1;
    Entry.SourceAllocation = NewBuffer();
    Entry.DstRect.right = Entry.SrcRect.right = WIDTH;
    Entry.DstRect.bottom = Entry.SrcRect.bottom = HEIGHT;
    Entry.Device = &Device;
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_ONE;
    Entry.MmioFlipBinding = &Binding;
    BindingsCreated++;
    FlipStatus = DxgkpExecuteMmioFlip(&Adapter, Queue(0), &Entry);
    HOST_CHECK_MSG(Entry.MmioFlipBinding == NULL, "%s: the flip ends with its binding still queued", Case);
    DxgkpReleasePresentEntry(&Entry);
}

static VOID ResetsEnd(PCSTR Name, ULONG Resets)
{
    Start(Name);
    Adapter.KmdCallsBlocked = 1;
    RefusesCalls = TRUE;
    ResetsLeft = Resets;
    if (Resets == 0)
        AtRefusal = ResetEnds;
    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(OtherRuns, "%s: the flip ends with 0x%08X instead of waiting for the reset", Case, FlipStatus);
    HOST_CHECK_MSG(Waits == Resets, "%s: the flip waits %u times for %u resets", Case, Waits, Resets);
    HOST_CHECK_MSG(Addresses == 1, "%s: the source is programmed %u times", Case, Addresses);
    HOST_CHECK_MSG(PinsTaken == 2, "%s: the flip pins its buffer %d times", Case, PinsTaken);
    if (OtherRuns)
    {
        VSync();
        if (OtherRuns)
            ResumeOther();
    }
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_SUCCESS, "%s: the flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Queue(0)->MmioCurrentAllocation == NewBuffer(), "%s: the new buffer is not on screen", Case);
    Finish(1);
}

static VOID WholeAdapterReset(VOID) { Adapter.VBlankResetActive = 1; }

static VOID ResetEnds(VOID)
{
    Adapter.KmdCallsBlocked = 0;
    RefusesCalls = FALSE;
}
static VOID QueuesStop(VOID) { Adapter.PresentQueueStopping = 1; }

static VOID Fails(PCSTR Name, BOOLEAN Blocked, VOID (*Meanwhile)(VOID), BOOLEAN AdapterGoes, ULONG ExpectedWaits)
{
    Start(Name);
    Adapter.KmdCallsBlocked = Blocked;
    RefusesCalls = TRUE;
    AtRefusal = Meanwhile;
    WaitResult = !AdapterGoes;
    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_DELETE_PENDING, "%s: the flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Waits == ExpectedWaits, "%s: the flip waits %u times", Case, Waits);
    HOST_CHECK_MSG(Addresses == 0, "%s: the source is programmed %u times", Case, Addresses);
    HOST_CHECK_MSG(Queue(0)->MmioCurrentAllocation == NULL, "%s: a buffer is on screen", Case);
    Adapter.VBlankResetActive = 0;
    Adapter.PresentQueueStopping = 0;
    Adapter.KmdCallsBlocked = 0;
    RefusesCalls = FALSE;
    Finish(0);
}

static VOID Build(VOID)
{
    RtlZeroMemory(&Entry, sizeof(Entry));
    Entry.Type = DxgkPresentTypeFlip;
    Entry.VidPnSourceId = 0;
    Entry.CompositorGeneration = GENERATION;
    Entry.hSource = 1;
    Entry.SourceAllocation = NewBuffer();
    Entry.DstRect.right = Entry.SrcRect.right = WIDTH;
    Entry.DstRect.bottom = Entry.SrcRect.bottom = HEIGHT;
    Entry.Device = &Device;
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_ONE;
    FlipStatus = DxgkpBuildMmioFlip(&Adapter, &Entry);
    HOST_CHECK_MSG(Pins == 0, "%s: the build leaves %d buffers pinned", Case, Pins);
    HOST_CHECK_MSG(BindingsCreated - BindingsDestroyed <= 1, "%s: %u bindings alive after the build",
                   Case, BindingsCreated - BindingsDestroyed);
    DxgkpReleasePresentEntry(&Entry);
}

static VOID BuildAcrossResets(PCSTR Name, ULONG Resets)
{
    Start(Name);
    Adapter.KmdCallsBlocked = 1;
    RefusesCalls = TRUE;
    ResetsLeft = Resets;
    if (Resets == 0)
        AtRefusal = ResetEnds;
    FlipStatus = STATUS_PENDING;
    RunOther(Build);
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_SUCCESS, "%s: the build ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Waits == Resets, "%s: the build waits %u times for %u resets", Case, Waits, Resets);
    HOST_CHECK_MSG(Presents == 1, "%s: the driver builds the flip %u times", Case, Presents);
    HOST_CHECK_MSG(PinsTaken == 2, "%s: the build pins its buffer %d times", Case, PinsTaken);
    Finish(0);
}

static VOID BuildFails(PCSTR Name, BOOLEAN Blocked, VOID (*Meanwhile)(VOID), BOOLEAN AdapterGoes, ULONG ExpectedWaits)
{
    Start(Name);
    Adapter.KmdCallsBlocked = Blocked;
    RefusesCalls = TRUE;
    AtRefusal = Meanwhile;
    WaitResult = !AdapterGoes;
    FlipStatus = STATUS_PENDING;
    RunOther(Build);
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_DELETE_PENDING, "%s: the build ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Waits == ExpectedWaits, "%s: the build waits %u times", Case, Waits);
    HOST_CHECK_MSG(Presents == 0, "%s: the driver builds the flip %u times", Case, Presents);
    Adapter.VBlankResetActive = 0;
    Adapter.PresentQueueStopping = 0;
    Adapter.KmdCallsBlocked = 0;
    RefusesCalls = FALSE;
    Finish(0);
}

static VOID TakeScreen(VOID)
{
    static DXGKP_SOURCE_OWNER_ADAPTER_STATE Owned;

    RtlZeroMemory(&Owned, sizeof(Owned));
    Owned.Adapter = &Adapter;
    Owned.Owners[0].OwnerDevice = &Device;
    Owned.Owners[0].OwnerType = D3DKMT_VIDPNSOURCEOWNER_EXCLUSIVE;
    InitializeListHead(&g_SourceOwnerAdapterList);
    InsertTailList(&g_SourceOwnerAdapterList, &Owned.Entry);
}

static VOID NeverShown(PCSTR Name, ULONG64 Generation)
{
    Start(Name);
    FlipGeneration = Generation;
    if (Generation == 0)
        TakeScreen();
    Faults = Refreshes = 0;
    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(OtherRuns, "%s: the flip ends with 0x%08X before the display could take it", Case, FlipStatus);
    HOST_CHECK_MSG(Addresses == 1, "%s: the source is programmed %u times", Case, Addresses);
    HOST_CHECK_MSG(!DxgkPresentCopiesFlips(&Adapter, 0), "%s: flips are copied before one is refused", Case);
    HostSetInterruptTime(HostGetInterruptTime() + DXGK_MMIO_FLIP_TIMEOUT_100NS);
    if (OtherRuns)
        ResumeOther();
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: the flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Faults == 0, "%s: the device is lost", Case);
    HOST_CHECK_MSG(DxgkPresentCopiesFlips(&Adapter, 0), "%s: later flips are not copied", Case);
    HOST_CHECK_MSG(Refreshes != 0, "%s: the desktop is not asked for a new frame", Case);
    HOST_CHECK_MSG(!DxgkPresentCopiesFlips(&Adapter, 1), "%s: the flips of another source are copied", Case);

    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: the flip queued behind it ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Faults == 0, "%s: the flip queued behind it loses the device", Case);
    HOST_CHECK_MSG(Addresses == 1, "%s: the flip queued behind it is programmed", Case);
    FlipGeneration = GENERATION;
    InitializeListHead(&g_SourceOwnerAdapterList);
    Finish(1);
}

static VOID DriverFails(PCSTR Name)
{
    Start(Name);
    FlipGeneration = 0;
    TakeScreen();
    Faults = 0;
    AddressStatus = STATUS_INVALID_PARAMETER;
    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_INVALID_PARAMETER, "%s: the flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Faults == 1, "%s: %u device faults", Case, Faults);
    HOST_CHECK_MSG(!DxgkPresentCopiesFlips(&Adapter, 0), "%s: later flips are copied", Case);
    AddressStatus = STATUS_SUCCESS;
    FlipGeneration = GENERATION;
    InitializeListHead(&g_SourceOwnerAdapterList);
    Finish(1);
}

static VOID VsyncFlipIsNotPromoted(VOID)
{
    static DXGKP_MMIO_MPO3_CALL Call;
    DXGKRNL_PRESENT_OVERLAY Plane;
    PHYSICAL_ADDRESS Address;
    RECT Rect = {0, 0, WIDTH, HEIGHT};

    Case = "an overlay flip at v-sync";
    Address.QuadPart = NEW_BUFFER;
    DxgkMpoPrimaryPlane(&Rect, &Rect, &Plane);
    DxgkpMmioMpo3Plane(&Call, 0, &Plane, NewBuffer(), Address, NULL, 1, TRUE, FALSE);
    HOST_CHECK_MSG(Call.Planes[0].InputFlags.FlipOnNextVSync && !Call.Planes[0].InputFlags.FlipImmediate, "%s: flags 0x%X", Case, Call.Planes[0].InputFlags.Value);
    HOST_CHECK_MSG(Call.Planes[0].MaxImmediateFlipLine == MAXULONG, "%s: may be promoted up to line %u", Case, Call.Planes[0].MaxImmediateFlipLine);
}

static ULONG VsyncFlips, ImmediateFlips;
static BOOLEAN ShowsImmediate;
static ULONG64 ShownPresentId;

static NTSTATUS APIENTRY DriverCheckOverlays(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_CHECKMULTIPLANEOVERLAYSUPPORT3 Args) { return STATUS_SUCCESS; }

static NTSTATUS APIENTRY DriverSetPlanes(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 Args)
{
    const DXGK_MULTIPLANE_OVERLAY_PLANE3 *Plane = Args->ppPlanes[0];

    HOST_CHECK_MSG(TransactionHeld, "%s: the planes are programmed outside the transaction", Case);
    HOST_CHECK_MSG(Args->PlaneCount == 1 && Plane->PresentId == 7, "%s: %u planes, present %llu", Case, Args->PlaneCount, (unsigned long long)Plane->PresentId);
    HOST_CHECK_MSG(Plane->InputFlags.FlipImmediate != Plane->InputFlags.FlipOnNextVSync, "%s: flags 0x%X", Case, Plane->InputFlags.Value);
    HOST_CHECK_MSG(Plane->ppContextData[0]->SegmentAddress.QuadPart == NEW_BUFFER, "%s: another buffer is flipped to", Case);
    if (Plane->InputFlags.FlipImmediate)
    {
        ImmediateFlips++;
        if (ShowsImmediate)
            ShownPresentId = Plane->PresentId;
    }
    else
    {
        VsyncFlips++;
    }
    return STATUS_SUCCESS;
}

static VOID PlaneVSync(VOID)
{
    DXGKARGCB_NOTIFY_INTERRUPT_DATA Data;
    DXGK_MULTIPLANE_OVERLAY_VSYNC_INFO2 Info;
    KIRQL Irql;

    RtlZeroMemory(&Info, sizeof(Info));
    Info.PresentId = ShownPresentId;
    RtlZeroMemory(&Data, sizeof(Data));
    Data.InterruptType = DXGK_INTERRUPT_CRTC_VSYNC_WITH_MULTIPLANE_OVERLAY2;
    Data.CrtcVsyncWithMultiPlaneOverlay2.MultiPlaneOverlayVsyncInfoCount = 1;
    Data.CrtcVsyncWithMultiPlaneOverlay2.pMultiPlaneOverlayVsyncInfo = &Info;
    KeRaiseIrql(HIGH_LEVEL, &Irql);
    DxgkCbNotifyInterrupt(&Adapter, &Data);
    KeLowerIrql(Irql);
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    DxgkpNotifyVSync(&Adapter, 0);
    KeLowerIrql(Irql);
    HostRunWorkItems();
    if (OtherRuns)
        ResumeOther();
}

static VOID StartPlanes(PCSTR Name, BOOLEAN Immediate, BOOLEAN CanFlipImmediately)
{
    Start(Name);
    Miniport.InitData.s.DxgkDdiSetVidPnSourceAddress = NULL;
    Miniport.InitData.s.DxgkDdiCheckMultiPlaneOverlaySupport3 = DriverCheckOverlays;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = DriverSetPlanes;
    Adapter.FlipCaps.FlipOnVSyncMmIo = 1;
    Adapter.FlipCaps.FlipImmediateMmIo = CanFlipImmediately;
    ShowsImmediate = Immediate;
    ShownPresentId = 0;
    VsyncFlips = ImmediateFlips = Faults = 0;
    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(OtherRuns && VsyncFlips == 1 && ImmediateFlips == 0, "%s: %u v-synced and %u immediate flips at first", Case, VsyncFlips, ImmediateFlips);
    PlaneVSync();
    HOST_CHECK_MSG(OtherRuns && VsyncFlips == 1 && ImmediateFlips == 0, "%s: a flip that may still be shown is made again", Case);
}

static VOID VsyncFlipExpires(VOID)
{
    HostSetInterruptTime(HostGetInterruptTime() + DXGK_MMIO_FLIP_TIMEOUT_100NS);
    if (OtherRuns)
        ResumeOther();
}

static VOID OnlyImmediateFlipsShow(VOID)
{
    StartPlanes("a display that shows immediate flips only", TRUE, TRUE);
    VsyncFlipExpires();
    HOST_CHECK_MSG(OtherRuns && ImmediateFlips == 0, "%s: the flip is not made again at a v-sync", Case);
    PlaneVSync();
    HOST_CHECK_MSG(ImmediateFlips == 1, "%s: the flip is made immediately %u times", Case, ImmediateFlips);
    PlaneVSync();
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_SUCCESS, "%s: the flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Faults == 0, "%s: the device is lost", Case);
    HOST_CHECK_MSG(!DxgkPresentCopiesFlips(&Adapter, 0), "%s: later flips are copied", Case);
    HOST_CHECK_MSG(Queue(0)->MmioCurrentAllocation == NewBuffer(), "%s: the buffer is not on screen", Case);

    ShownPresentId = 0;
    HostSetInterruptTime(HostGetInterruptTime() + 5 * 10000);
    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(OtherRuns && ImmediateFlips == 1, "%s: the next flip is made in the middle of a frame", Case);
    PlaneVSync();
    HOST_CHECK_MSG(VsyncFlips == 1 && ImmediateFlips == 2, "%s: %u v-synced and %u immediate flips after the next one", Case, VsyncFlips, ImmediateFlips);
    PlaneVSync();
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_SUCCESS, "%s: the next flip ends with 0x%08X", Case, FlipStatus);

    ShownPresentId = 0;
    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(ImmediateFlips == 3, "%s: a flip that is ready as the frame starts waits for another one", Case);
    PlaneVSync();
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_SUCCESS, "%s: the third flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Faults == 0 && VsyncFlips == 1, "%s: %u faults, %u v-synced flips", Case, Faults, VsyncFlips);
    Finish(1);
}

static VOID NoFlipShows(PCSTR Name, BOOLEAN CanFlipImmediately, BOOLEAN ModeChanges)
{
    StartPlanes(Name, FALSE, CanFlipImmediately);
    VsyncFlipExpires();
    if (ModeChanges)
        InterlockedIncrement64(&Adapter.ScanoutModeSetGeneration[0]);
    if (OtherRuns)
        PlaneVSync();
    HOST_CHECK_MSG(ImmediateFlips == (CanFlipImmediately && !ModeChanges ? 1 : 0), "%s: %u immediate flips", Case, ImmediateFlips);
    if (OtherRuns)
        VsyncFlipExpires();
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: the flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(DxgkPresentCopiesFlips(&Adapter, 0), "%s: later flips are not copied", Case);
    HOST_CHECK_MSG(Faults == 0, "%s: the device is lost", Case);
    Finish(1);
}

int main(void)
{
    OnlyImmediateFlipsShow();
    NoFlipShows("a display that shows no flip", TRUE, FALSE);
    NoFlipShows("a driver without immediate flips", FALSE, FALSE);
    NoFlipShows("a mode change under a flip that is not shown", TRUE, TRUE);
    VsyncFlipIsNotPromoted();
    NeverShown("a compositor flip the display never shows", GENERATION);
    NeverShown("an application flip the display never shows", 0);
    DriverFails("an application flip the driver rejects");
    ResetsEnd("one reset of another program's engine", 1);
    ResetsEnd("a reset that outlasts one wait", 2);
    ResetsEnd("a reset that ends as the flip is refused", 0);
    Fails("a refusal without a reset", FALSE, NULL, FALSE, 0);
    Fails("a reset of the whole adapter", TRUE, WholeAdapterReset, FALSE, 0);
    Fails("present queues that stop", TRUE, QueuesStop, FALSE, 0);
    Fails("an adapter that goes away during the reset", TRUE, NULL, TRUE, 1);
    BuildAcrossResets("a flip built during one reset", 1);
    BuildAcrossResets("a flip built during a reset that outlasts one wait", 2);
    BuildAcrossResets("a flip built as the reset ends", 0);
    BuildFails("a flip built during a refusal without a reset", FALSE, NULL, FALSE, 0);
    BuildFails("a flip built during a reset of the whole adapter", TRUE, WholeAdapterReset, FALSE, 0);
    BuildFails("a flip built while the present queues stop", TRUE, QueuesStop, FALSE, 0);
    BuildFails("a flip built while the adapter goes away", TRUE, NULL, TRUE, 1);
    return HOST_CHECK_DONE();
}
