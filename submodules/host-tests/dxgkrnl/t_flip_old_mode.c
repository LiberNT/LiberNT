/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A compositor's flip for the mode before a mode set stays from the driver, and a lost flip ends with its claim
 * COPYRIGHT:   Copyright 2026 LiberNT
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
#define WINDOW 0x100
#define NEW_BUFFER 0x2000

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKVMM_ALLOCATION Buffers[4], Binding;
static DXGKRNL_DMA_BUFFER DmaBuffer;
static ULONG Dma[16];
static PDXGKP_VIDPN Driven[4];
static ULONG DrivenCount;
static KEVENT DwmEvent;

DPT_BANK g_DxgPresentTrace;

static PCSTR Case;
static ULONG DmaBuffers, Addresses, Presents, BindingsCreated, BindingsDestroyed;
static LONG Pins, PinsTaken;
static BOOLEAN TransactionHeld;
static VOID (*AtTransaction)(VOID);
static RXGK_SETCOMPOSITORSOURCEOWNER_PACKET Claimed;
static ULONGLONG LastGeneration;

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
    RunHook(&AtTransaction);
    HOST_CHECK_MSG(!TransactionHeld, "%s: the transaction is taken twice", Case);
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

BOOLEAN DxgkWaitOutKmdReset(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d) { return FALSE; }
BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { return TRUE; }
VOID DxgkpLoadSourceGamma(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, D3DKMDT_GAMMA_RAMP *Ramp) { }
UINT DxgkChildIntegratedDisplayOrientation(const ULONG *Uids, const UINT *Orientations, ULONG Count, ULONG Uid) { return 0; }
VOID DxgkRequestCompositionRefresh(VOID) { }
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

static PDXGKP_VIDPN NewVidPn(ULONG Width, ULONG Height)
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
    Source->Format.Graphics.PrimSurfSize.cx = Source->Format.Graphics.VisibleRegionSize.cx = Width;
    Source->Format.Graphics.PrimSurfSize.cy = Source->Format.Graphics.VisibleRegionSize.cy = Height;
    Source->Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
    v->SourceModeSets[0]->NumModes = v->SourceModeSets[0]->NextModeId = 1;
    Target = &v->TargetModeSets[0]->Modes[0];
    RtlZeroMemory(Target, sizeof(*Target));
    Target->VideoSignalInfo.ActiveSize.cx = Target->VideoSignalInfo.TotalSize.cx = Width;
    Target->VideoSignalInfo.ActiveSize.cy = Target->VideoSignalInfo.TotalSize.cy = Height;
    Target->VideoSignalInfo.VSyncFreq.Numerator = 60;
    Target->VideoSignalInfo.VSyncFreq.Denominator = 1;
    Target->Preference = D3DKMDT_MP_PREFERRED;
    v->TargetModeSets[0]->NumModes = v->TargetModeSets[0]->NextModeId = 1;
    v->Paths[0].ContentTransformation.Scaling = D3DKMDT_VPPS_IDENTITY;
    v->Paths[0].ContentTransformation.Rotation = D3DKMDT_VPPR_IDENTITY;
    return v;
}

static VOID Commit(ULONG Width, ULONG Height)
{
    DXGKP_DISPLAY_COMMIT_RESULT Result;
    PDXGKP_VIDPN v = NewVidPn(Width, Height);
    NTSTATUS Status;

    if (DrivenCount == RTL_NUMBER_OF(Driven))
        HostFail("%s: too many mode sets", Case);
    Driven[DrivenCount++] = v;
    Status = DxgkpDisplayCommitVidPnCandidateWithTarget(&Adapter, (D3DKMDT_HVIDPN)v, NULL, &Result);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the commit returns 0x%08X", Case, Status);
    Adapter.CommittedWidth = Result.CommittedWidth;
    Adapter.CommittedHeight = Result.CommittedHeight;
    Adapter.VidPnCommitted = Result.VidPnCommitted;
    Adapter.HeadlessDesktop = Result.HeadlessDesktop;
    DxgkVidPnPublishVsyncTargetMap(&Adapter, Result.VidPnCommitted ? (D3DKMDT_HVIDPN)v : NULL);
}

ULONG DxgkReferenceStartedAdapters(PDXGKRNL_ADAPTER *Adapters, ULONG Capacity)
{
    Adapters[0] = &Adapter;
    return 1;
}

VOID DxgkDereferenceAdapter(PDXGKRNL_ADAPTER a) { }
HANDLE NTAPI PsGetProcessId(PEPROCESS Process) { return (HANDLE)(ULONG_PTR)4; }
NTSTATUS NTAPI PsGetProcessExitStatus(PEPROCESS Process) { return STATUS_PENDING; }

static VOID SetOwner(ULONG Action)
{
    NTSTATUS Status;

    Claimed.Action = Action;
    Status = DxgkpSetCompositorSourceOwner(&Claimed);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: action %u on the source returns 0x%08X", Case, Action, Status);
}

static VOID Release(VOID)
{
    Claimed.Width = Claimed.Height = 0;
    SetOwner(RXGK_COMPOSITOR_SOURCE_RELEASE);
}

static VOID Claim(ULONG Width, ULONG Height)
{
    RtlZeroMemory(&Claimed, sizeof(Claimed));
    Claimed.Size = sizeof(Claimed);
    Claimed.Version = RXGK_WDDM_PACKET_VERSION_1;
    Claimed.VidPnSourceId = 0;
    Claimed.ProcessId = (ULONGLONG)(ULONG_PTR)PsGetProcessId(PsGetCurrentProcess());
    Claimed.Window = WINDOW;
    Claimed.Generation = ++LastGeneration;
    Claimed.Width = Width;
    Claimed.Height = Height;
    SetOwner(RXGK_COMPOSITOR_SOURCE_CLAIM);
}

static VOID Start(PCSTR Name)
{
    Case = Name;
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    RtlZeroMemory(&Device, sizeof(Device));
    InitializeListHead(&Adapter.ChildListHead);
    Adapter.MiniportContext = &Miniport;
    Adapter.NumberOfVideoPresentSources = SOURCES;
    Adapter.SharedPrimaryVidPnSourceId = 1;
    Adapter.PostDisplayWidth = 4;
    Adapter.PostDisplayHeight = 2;
    Adapter.NodeCount = 1;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.SchedulingCaps.VSyncPowerSaveAware = 1;
    KeInitializeMutex(&Adapter.VidPnMutex, 0);
    KeInitializeMutex(&Adapter.VsyncControlMutex, 0);
    KeInitializeMutex(&Adapter.PresentLifecycleMutex, 0);
    KeInitializeMutex(&Adapter.CddPresentMutex, 0);
    KeInitializeEvent(&Adapter.PresentQueueCallsDrainedEvent, NotificationEvent, TRUE);
    Miniport.InitData.s.DxgkDdiSetTimingsFromVidPn = DriverSetTimings;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceVisibility = DriverVisibility;
    Miniport.InitData.s.DxgkDdiSubmitCommand = DriverSubmit;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceAddress = DriverSetAddress;
    Miniport.InitData.s.DxgkDdiPresent = DriverPresent;
    Device.Adapter = &Adapter;
    Device.OwnerProcess = PsGetCurrentProcess();
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Device.hMiniportDevice = &Device;
    DxgkpEnsureSourceOwnerMutex();
    InitializeListHead(&g_CompositorSourceOwnerList);
    Addresses = Presents = BindingsCreated = BindingsDestroyed = DrivenCount = 0;
    Pins = PinsTaken = 0;
    AtTransaction = NULL;
    HOST_CHECK(DxgkPresentInit(&Adapter) == STATUS_SUCCESS);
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

static NTSTATUS FlipStatus;
static DXGKRNL_PRESENT_ENTRY Entry;

static VOID Flip(VOID)
{
    RtlZeroMemory(&Entry, sizeof(Entry));
    Entry.PresentId = 7;
    Entry.Type = DxgkPresentTypeFlip;
    Entry.VidPnSourceId = 0;
    Entry.Window = WINDOW;
    Entry.CompositorGeneration = LastGeneration;
    Entry.hSource = 1;
    Entry.SourceAllocation = NewBuffer();
    Entry.Device = &Device;
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_ONE;
    Entry.MmioFlipBinding = &Binding;
    BindingsCreated++;
    FlipStatus = DxgkpExecuteMmioFlip(&Adapter, Queue(0), &Entry);
    DxgkpReleasePresentEntry(&Entry);
}

static VOID FlipIsLost(VOID)
{
    ULONG Before = Addresses;

    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(Addresses - Before == 1 && OtherRuns, "%s: the lost flip ends with 0x%08X", Case, FlipStatus);
    HostSetInterruptTime(KeQueryInterruptTime() + DXGK_MMIO_FLIP_TIMEOUT_100NS);
    if (OtherRuns)
        ResumeOther();
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: the lost flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Queue(0)->MmioFault.Status == STATUS_IO_TIMEOUT, "%s: the lost flip leaves the queue open", Case);
    VSync();
}

static VOID FlipIsRefused(VOID)
{
    ULONG Before = Addresses;

    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: the refused flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Addresses == Before, "%s: the refused flip reaches the driver", Case);
}

static VOID FlipIs(BOOLEAN Shown)
{
    ULONG Before = Addresses;

    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(AtTransaction == NULL, "%s: the flip never took the transaction", Case);
    HOST_CHECK_MSG(Addresses - Before == Shown, "%s: the driver gets %u flips, expected %u", Case, Addresses - Before, Shown);
    HOST_CHECK_MSG(OtherRuns == Shown, "%s: the flip %s", Case, OtherRuns ? "waits for the driver" : "ends at once");
    if (OtherRuns)
    {
        VSync();
        if (OtherRuns)
            ResumeOther();
    }
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == (Shown ? STATUS_SUCCESS : STATUS_GRAPHICS_PRESENT_OCCLUDED),
                   "%s: the flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(NT_SUCCESS(Queue(0)->MmioFault.Status), "%s: the queue is closed with 0x%08X", Case, Queue(0)->MmioFault.Status);
    HOST_CHECK_MSG(Queue(0)->MmioPendingAllocation == NULL, "%s: a flip is still pending", Case);
}

static VOID Finish(BOOLEAN OnScreen)
{
    ULONG i;

    HOST_CHECK_MSG(!OtherRuns, "%s: the flip still waits", Case);
    HOST_CHECK_MSG(!TransactionHeld, "%s: the transaction is still held", Case);
    HOST_CHECK_MSG((Queue(0)->MmioCurrentAllocation != NULL) == OnScreen, "%s: the screen shows %p", Case, Queue(0)->MmioCurrentAllocation);
    HOST_CHECK_MSG((Pins != 0) == OnScreen, "%s: %d buffers stay pinned", Case, Pins);
    HOST_CHECK_MSG(BindingsDestroyed == BindingsCreated, "%s: %u bindings created, %u destroyed", Case, BindingsCreated, BindingsDestroyed);
    HOST_CHECK_MSG(Adapter.KmdActiveCalls == 0, "%s: %d driver calls", Case, Adapter.KmdActiveCalls);
    HOST_CHECK_MSG(Adapter.PresentQueueActiveCalls == 0, "%s: %d references to the present queues", Case, Adapter.PresentQueueActiveCalls);
    Release();
    for (i = 0; i < DrivenCount; i++)
        DxgkVidPnDestroy((D3DKMDT_HVIDPN)Driven[i]);
    ExFreePoolWithTag(Adapter.PresentQueues, TAG_DXGK_PRESENT);
    OtherRuns = TransactionHeld = FALSE;
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%s: %u allocations, %u frees", Case, HostPoolAllocations, HostPoolFrees);
}

static VOID ToSmallerMode(VOID) { Commit(6, 4); }

int main(void)
{
    ULONG i;

    Start("a flip in the mode of the claim");
    Commit(8, 4);
    Claim(8, 4);
    FlipIs(TRUE);
    Finish(TRUE);

    Start("a flip after a smaller mode");
    Commit(8, 4);
    Claim(8, 4);
    Commit(6, 4);
    FlipIs(FALSE);
    Finish(FALSE);

    Start("a flip after a mode of the same width");
    Commit(8, 4);
    Claim(8, 4);
    Commit(8, 6);
    FlipIs(FALSE);
    Finish(FALSE);

    Start("a mode set as the flip is about to be programmed");
    Commit(8, 4);
    Claim(8, 4);
    AtTransaction = ToSmallerMode;
    FlipIs(FALSE);
    Finish(FALSE);

    Start("a new claim after the mode set");
    Commit(8, 4);
    Claim(8, 4);
    FlipIs(TRUE);
    Commit(6, 4);
    FlipIs(FALSE);
    Release();
    Claim(6, 4);
    FlipIs(TRUE);
    Finish(TRUE);

    Start("a mode set that keeps the mode");
    Commit(8, 4);
    Claim(8, 4);
    Commit(8, 4);
    FlipIs(TRUE);
    Finish(TRUE);

    Start("a mode set and back");
    Commit(8, 4);
    Claim(8, 4);
    Commit(6, 4);
    Commit(8, 4);
    FlipIs(TRUE);
    Finish(TRUE);

    Start("a claim before the first mode set");
    Claim(8, 4);
    Commit(8, 4);
    FlipIs(TRUE);
    Finish(TRUE);

    Start("a claim for the size of the next mode");
    Commit(8, 4);
    Claim(6, 4);
    FlipIs(TRUE);
    Commit(6, 4);
    FlipIs(TRUE);
    Commit(8, 6);
    FlipIs(FALSE);
    Finish(TRUE);

    Start("a flip after a lost one");
    Commit(8, 4);
    Claim(8, 4);
    FlipIs(TRUE);
    FlipIsLost();
    FlipIsRefused();
    HOST_CHECK_MSG(Pins == 2, "%s: %d buffers are pinned, expected the shown and the lost one", Case, Pins);
    Release();
    Claim(8, 4);
    FlipIs(TRUE);
    HOST_CHECK_MSG(Pins == 1, "%s: %d buffers are pinned once a flip is shown", Case, Pins);
    Finish(TRUE);

    Start("claims that lose every flip");
    Commit(8, 4);
    for (i = 0; i <= DXGKP_MMIO_RECLAIM_LIMIT; i++)
    {
        Claim(8, 4);
        FlipIsLost();
        Release();
    }
    Claim(8, 4);
    FlipIsRefused();
    HOST_CHECK_MSG(Pins == DXGKP_MMIO_RECLAIM_LIMIT + 1, "%s: %d buffers are pinned", Case, Pins);
    Commit(8, 4);
    FlipIs(TRUE);
    HOST_CHECK_MSG(Pins == 1, "%s: %d buffers are pinned once a flip is shown", Case, Pins);
    Finish(TRUE);
    return HOST_CHECK_DONE();
}
