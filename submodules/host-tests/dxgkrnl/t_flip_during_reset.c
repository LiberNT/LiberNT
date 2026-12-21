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

/* The other processor runs on its own stack; it gives way where it would wait */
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

/* The reset of another program's engine ends after the given number of waits, unless the adapter goes away */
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

/* The buffers have their address as their handle */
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
VOID DxgkDeviceCompletePresent(PDXGKRNL_DEVICE d, PDXGKRNL_DEVICE_WORK Work, NTSTATUS Status) { }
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
    return STATUS_SUCCESS;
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

/* The driver reports the v-sync that latched the new buffer */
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
    Entry.CompositorGeneration = GENERATION;
    Entry.hSource = 1;
    Entry.SourceAllocation = NewBuffer();
    Entry.DstRect.right = Entry.SrcRect.right = WIDTH;
    Entry.DstRect.bottom = Entry.SrcRect.bottom = HEIGHT;
    Entry.Device = &Device;
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_ONE;
    Entry.MmioFlipBinding = &Binding;
    BindingsCreated = 1;
    FlipStatus = DxgkpExecuteMmioFlip(&Adapter, Queue(0), &Entry);
    HOST_CHECK_MSG(Entry.MmioFlipBinding == NULL, "%s: the flip ends with its binding still queued", Case);
    DxgkpReleasePresentEntry(&Entry);
}

/* The flip waits for the resets, then is programmed once and shown */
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

/* Where waiting cannot help, the flip fails as before without programming the source */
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

/* The presenting thread builds its flip across resets of another program's engine */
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

/* Where waiting cannot help, the build fails as before without calling the driver */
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

int main(void)
{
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
