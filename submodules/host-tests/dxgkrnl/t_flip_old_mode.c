/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A compositor's flip for the mode before a mode set stays from the driver, and a lost flip ends with its claim
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ucontext.h>
#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"
#include <hostrt.h>
#include "drivers/directx/dxgkrnl/fliprequest.h"

static UCHAR Desktop;
static PEPROCESS Caller = (PEPROCESS)&Desktop;
#undef PsGetCurrentProcess
#define PsGetCurrentProcess() Caller
static LONG CountRelease(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait);
#define KeSetEvent CountRelease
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
#include "drivers/directx/dxgkrnl/submit_reservation_core.c"
#undef KeSetEvent

#define SOURCES 2
static ULONG Shown;
#define WINDOW 0x100
#define NEW_BUFFER 0x2000
static ULONG Expected = NEW_BUFFER;
static NTSTATUS AddressStatus;

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKVMM_ALLOCATION Buffers[5], Binding;
static DXGKRNL_DMA_BUFFER DmaBuffer;
static ULONG Dma[16];
static PDXGKP_VIDPN Driven[8];
static ULONG DrivenCount;
static KEVENT DwmEvent;

DPT_BANK g_DxgPresentTrace;
ULONG DxgkDisableIndependentFlip;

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

static BOOLEAN ReleaseAtStop;
static VOID Release(VOID);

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

    if (ReleaseAtStop && Object == &Adapter.AdapterMutex && Adapter.State == DxgkAdapterStateStopping)
    {
        ReleaseAtStop = FALSE;
        Release();
    }
    if (Object == &Adapter.KmdExclusiveMutex)
    {
        HOST_CHECK(!OnOther);
        Header->SignalState--;
        return STATUS_SUCCESS;
    }
    if (Object == &Adapter.PresentQueueCallsDrainedEvent && Header->SignalState <= 0 && OtherRuns && !OnOther)
        ResumeOther();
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
    ObReferenceObject(Handle);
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
static DXGKRNL_DEVICE App;
static NTSTATUS AppPresent;
VOID DxgkDeviceCompletePresent(PDXGKRNL_DEVICE d, PDXGKRNL_DEVICE_WORK Work, NTSTATUS Status)
{
    if (d == &App)
        AppPresent = Status;
    if (AddressStatus == STATUS_RETRY)
        HOST_CHECK(Status == STATUS_GRAPHICS_PRESENT_OCCLUDED);
}
VOID DxgkDeviceWorkDestroy(PDXGKRNL_DEVICE_WORK Work) { }
VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { }
VOID DxgkDereferenceContext(PDXGKRNL_CONTEXT Context) { }

static NTSTATUS APIENTRY DriverVisibility(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SETVIDPNSOURCEVISIBILITY Args) { return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DriverSetTimings(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_SETTIMINGSFROMVIDPN Args) { return STATUS_SUCCESS; }
static NTSTATUS APIENTRY DriverSubmit(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SUBMITCOMMAND Args) { return STATUS_SUCCESS; }

static NTSTATUS APIENTRY DriverSetAddress(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SETVIDPNSOURCEADDRESS Args)
{
    HOST_CHECK_MSG(TransactionHeld, "%s: the source is programmed outside the transaction", Case);
    HOST_CHECK_MSG(Args->PrimaryAddress.QuadPart == Expected, "%s: the source is programmed with another buffer", Case);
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
    v->Paths[0].VidPnSourceId = Shown;
    Source = &v->SourceModeSets[Shown]->Modes[0];
    RtlZeroMemory(Source, sizeof(*Source));
    Source->Type = D3DKMDT_RMT_GRAPHICS;
    Source->Format.Graphics.PrimSurfSize.cx = Source->Format.Graphics.VisibleRegionSize.cx = Width;
    Source->Format.Graphics.PrimSurfSize.cy = Source->Format.Graphics.VisibleRegionSize.cy = Height;
    Source->Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
    v->SourceModeSets[Shown]->NumModes = v->SourceModeSets[Shown]->NextModeId = 1;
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
    if (Adapter.State != DxgkAdapterStateStarted)
        return 0;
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
    Claimed.VidPnSourceId = Shown;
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
    Adapter.SharedPrimaryVidPnSourceId = !Shown;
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
    Data.CrtcVsync.PhysicalAddress.QuadPart = Expected;
    KeRaiseIrql(HIGH_LEVEL, &Irql);
    DxgkCbNotifyInterrupt(&Adapter, &Data);
    KeLowerIrql(Irql);
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    DxgkpNotifyVSync(&Adapter, Shown);
    KeLowerIrql(Irql);
    HostRunWorkItems();
}

static PDXGKVMM_ALLOCATION NewBuffer(VOID)
{
    PDXGKVMM_ALLOCATION Allocation = &Buffers[NEW_BUFFER >> 12];

    Allocation->Adapter = &Adapter;
    Allocation->MiniportHandle = (HANDLE)(ULONG_PTR)NEW_BUFFER;
    Allocation->SegmentId = 1;
    Allocation->PrimaryVidPnSourceId = Shown;
    return Allocation;
}

static NTSTATUS FlipStatus;
static DXGKRNL_PRESENT_ENTRY Entry;

static VOID Flip(VOID)
{
    RtlZeroMemory(&Entry, sizeof(Entry));
    Entry.PresentId = 7;
    Entry.Type = DxgkPresentTypeFlip;
    Entry.VidPnSourceId = Shown;
    Entry.Window = WINDOW;
    Entry.CompositorGeneration = LastGeneration;
    Entry.hSource = 1;
    Entry.SourceAllocation = NewBuffer();
    Entry.Device = &Device;
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_ONE;
    Entry.MmioFlipBinding = &Binding;
    BindingsCreated++;
    FlipStatus = DxgkpExecuteMmioFlip(&Adapter, Queue(Shown), &Entry);
    DxgkpReleasePresentEntry(&Entry);
}

/* The driver takes the flip and no v-sync ever shows it */
static VOID FlipIsLost(VOID)
{
    ULONG Before = Addresses;

    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(Addresses - Before == 1 && OtherRuns, "%s: the lost flip ends with 0x%08X", Case, FlipStatus);
    HostSetInterruptTime(KeQueryInterruptTime() + DXGK_MMIO_FLIP_TIMEOUT_100NS);
    if (OtherRuns)
        ResumeOther();
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_IO_TIMEOUT, "%s: the lost flip ends with 0x%08X", Case, FlipStatus);
    HOST_CHECK_MSG(Queue(Shown)->MmioFault.Status == STATUS_IO_TIMEOUT, "%s: the lost flip leaves the queue open", Case);
}

static VOID FlipIsRefused(VOID)
{
    ULONG Before = Addresses;

    FlipStatus = STATUS_PENDING;
    RunOther(Flip);
    HOST_CHECK_MSG(!OtherRuns && FlipStatus == STATUS_IO_TIMEOUT, "%s: the refused flip ends with 0x%08X", Case, FlipStatus);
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
    HOST_CHECK_MSG(NT_SUCCESS(Queue(Shown)->MmioFault.Status), "%s: the queue is closed with 0x%08X", Case, Queue(Shown)->MmioFault.Status);
    HOST_CHECK_MSG(Queue(Shown)->MmioPendingAllocation == NULL, "%s: a flip is still pending", Case);
}

static VOID Finish(BOOLEAN OnScreen)
{
    ULONG i;

    HOST_CHECK_MSG(!OtherRuns, "%s: the flip still waits", Case);
    HOST_CHECK_MSG(!TransactionHeld, "%s: the transaction is still held", Case);
    HOST_CHECK_MSG((Queue(Shown)->MmioCurrentAllocation != NULL) == OnScreen, "%s: the screen shows %p", Case, Queue(Shown)->MmioCurrentAllocation);
    HOST_CHECK_MSG((Pins != 0) == OnScreen, "%s: %d buffers stay pinned", Case, Pins);
    HOST_CHECK_MSG(BindingsDestroyed == BindingsCreated, "%s: %u bindings created, %u destroyed", Case, BindingsCreated, BindingsDestroyed);
    HOST_CHECK_MSG(Adapter.KmdActiveCalls == 0, "%s: %d driver calls", Case, Adapter.KmdActiveCalls);
    HOST_CHECK_MSG(Adapter.PresentQueueActiveCalls == 0, "%s: %d references to the present queues", Case, Adapter.PresentQueueActiveCalls);
    Release();
    for (i = 0; i < DrivenCount; i++)
        DxgkVidPnDestroy((D3DKMDT_HVIDPN)Driven[i]);
    for (i = 0; i < SOURCES; ++i)
        if (Queue(i)->DwmVBlankEvent)
            ObDereferenceObject(Queue(i)->DwmVBlankEvent);
    ExFreePoolWithTag(Adapter.PresentQueues, TAG_DXGK_PRESENT);
    OtherRuns = TransactionHeld = FALSE;
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%s: %u allocations, %u frees", Case, HostPoolAllocations, HostPoolFrees);
}

static VOID ToSmallerMode(VOID) { Commit(6, 4); }

static RXGK_FLIP_REQUEST Request;
static DXGKVMM_RESOURCE Resource, Second, Third;
static KEVENT Wake, Released, Alternate, Spare;
static PKEVENT const Readers[] = {&Released, &Alternate, &Spare};
static DXGKVMM_ALLOCATION *const Primaries[] = {&Buffers[1], &Buffers[3], &Buffers[4]};
static ULONG Releases[3];

static LONG CountRelease(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    for (ULONG i = 0; i < RTL_NUMBER_OF(Readers); ++i)
        if (Event == Readers[i])
            ++Releases[i];
    return KeSetEvent(Event, Increment, Wait);
}

static NTSTATUS Control(ULONG Action)
{
    Request.Action = Action;
    return DxgkpFlipControl(&Request);
}

static VOID Withdraw(VOID)
{
    HOST_CHECK(Control(RXGK_FLIP_WITHDRAW) == STATUS_SUCCESS);
    HOST_CHECK(KeReadStateEvent(&Wake));
}

static VOID ApplicationFlip(VOID)
{
    FlipStatus = DxgkpExecuteMmioFlip(&Adapter, Queue(Shown), &Entry);
    DxgkpReleasePresentEntry(&Entry);
}

static VOID WorkerFlip(VOID)
{
    HOST_CHECK(DxgkpAcquirePresentQueues(&Adapter));
    ApplicationFlip();
    DxgkpReleasePresentQueues(&Adapter);
}

static BOOLEAN Admit(VOID)
{
    D3DKMT_PRESENT Present = {0};
    BOOLEAN Result;
    RtlZeroMemory(&Entry, sizeof(Entry));
    Request.Frame.Released = (ULONG_PTR)Readers[Request.Frame.Slot];
    if (DxgkpBuildIndependentPresent(&Request, &Present) != STATUS_SUCCESS)
        return FALSE;
    Entry.Type = DxgkPresentTypeFlip;
    Entry.VidPnSourceId = Present.VidPnSourceId;
    Entry.Window = WINDOW + 1;
    Entry.Device = &App;
    Entry.hSource = Present.hSource;
    Entry.SourceAllocation = Primaries[Request.Frame.Slot];
    Entry.FlipInterval = Present.FlipInterval;
    Entry.PresentId = Request.Update;
    Entry.SrcRect.right = Entry.DstRect.right = 8;
    Entry.SrcRect.bottom = Entry.DstRect.bottom = 4;
    Caller = App.OwnerProcess;
    Result = DxgkpFlipAdmit(&Adapter, &Entry, &Request);
    Caller = Device.OwnerProcess;
    return Result;
}

static VOID QueueApplication(VOID)
{
    ++Request.Update;
    HOST_CHECK(Admit());
    Entry.FlipReleased = Readers[Request.Frame.Slot];
    KeInitializeEvent(Entry.FlipReleased, NotificationEvent, FALSE);
    ObReferenceObject(Entry.FlipReleased);
    Entry.MmioFlipBinding = &Binding;
    ++BindingsCreated;
}

static VOID ExpectApplication(BOOLEAN Success)
{
    ULONG Before = Addresses;

    PKEVENT Current = Entry.FlipReleased;
    Expected = (ULONG)(ULONG_PTR)Entry.SourceAllocation->MiniportHandle;
    RunOther(ApplicationFlip);
    HOST_CHECK(OtherRuns == Success);
    if (OtherRuns)
    {
        HOST_CHECK(Pins == 2);
        HOST_CHECK(!KeReadStateEvent(Current));
        VSync();
        ResumeOther();
    }
    HOST_CHECK(!OtherRuns);
    HOST_CHECK(NT_SUCCESS(FlipStatus) == Success);
    HOST_CHECK(Addresses == Before + (Success || AddressStatus == STATUS_RETRY));
    HOST_CHECK(KeReadStateEvent(Current) == !Success);
    Expected = NEW_BUFFER;
}

static ULONG Checks3, Sets3;
static BOOL Supported3;
static NTSTATUS CheckStatus;
static VOID (*AtCheck)(VOID);
static BOOLEAN DisableDuringSet;
static DXGK_MULTIPLANE_OVERLAY_ATTRIBUTES3 Checked;
static DXGK_MULTIPLANE_OVERLAY_POST_COMPOSITION Mapping;
static HANDLE CheckedAllocation;
/* The window's flip never shows: the compositor gets the screen back under the same claim, and the window keeps its device */
static VOID LostWindowFlip(VOID)
{
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    Expected = (ULONG)(ULONG_PTR)Entry.SourceAllocation->MiniportHandle;
    AppPresent = STATUS_PENDING;
    RunOther(ApplicationFlip);
    HOST_CHECK(OtherRuns);
    HostSetInterruptTime(KeQueryInterruptTime() + DXGK_MMIO_FLIP_TIMEOUT_100NS);
    if (OtherRuns)
        ResumeOther();
    HOST_CHECK(!OtherRuns);
    HOST_CHECK_MSG(FlipStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "the lost window flip ends with 0x%08X", FlipStatus);
    HOST_CHECK_MSG(AppPresent == STATUS_GRAPHICS_PRESENT_OCCLUDED, "the window's device gets 0x%08X", AppPresent);
    HOST_CHECK(!KeReadStateEvent(&Released));
    HOST_CHECK(!NT_SUCCESS(Control(RXGK_FLIP_CHECK)));
    Expected = NEW_BUFFER;
    FlipIs(TRUE);
    HOST_CHECK(KeReadStateEvent(&Released) && Pins == 1);
    ++Request.Revision;
    HOST_CHECK(!NT_SUCCESS(Control(RXGK_FLIP_GRANT)));
    FlipIs(TRUE);
    HOST_CHECK(!NT_SUCCESS(Control(RXGK_FLIP_GRANT)));
    Release();
    Claim(8, 4);
    Request.Generation = LastGeneration;
}

/* The window's flip waits for its second refresh and none comes: the window keeps its device */
static VOID UnshownIntervalFlip(VOID)
{
    ULONG Before = Addresses;

    FlipIs(TRUE);
    Before = Addresses;
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    Request.Frame.Interval = 2;
    QueueApplication();
    Request.Frame.Interval = 1;
    AppPresent = STATUS_PENDING;
    RunOther(ApplicationFlip);
    HOST_CHECK(OtherRuns && Addresses == Before);
    HostSetInterruptTime(KeQueryInterruptTime() + DXGK_MMIO_FLIP_TIMEOUT_100NS);
    if (OtherRuns)
        ResumeOther();
    HOST_CHECK(!OtherRuns && Addresses == Before);
    HOST_CHECK_MSG(FlipStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "a window flip without a refresh ends with 0x%08X", FlipStatus);
    Withdraw();
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    Withdraw();
    FlipIs(TRUE);
}

/* The driver takes the question and then fails the flip: the window does not ask again under this claim */
static VOID FailedWindowFlip(VOID)
{
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    Expected = (ULONG)(ULONG_PTR)Entry.SourceAllocation->MiniportHandle;
    AddressStatus = STATUS_INVALID_PARAMETER;
    RunOther(ApplicationFlip);
    AddressStatus = STATUS_SUCCESS;
    HOST_CHECK(!OtherRuns);
    HOST_CHECK_MSG(FlipStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "the failed window flip ends with 0x%08X", FlipStatus);
    Expected = NEW_BUFFER;
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK_MSG(!NT_SUCCESS(Control(RXGK_FLIP_GRANT)), "source %u: a window whose flip the driver failed is granted again", Shown);
    Release();
    Claim(8, 4);
    Request.Generation = LastGeneration;
}

/* A mode set overtakes the window's flip: that says nothing about the next one */
static VOID OvertakenWindowFlip(VOID)
{
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    Expected = (ULONG)(ULONG_PTR)Entry.SourceAllocation->MiniportHandle;
    RunOther(ApplicationFlip);
    HOST_CHECK(OtherRuns);
    Commit(8, 4);
    HostSetInterruptTime(KeQueryInterruptTime() + DXGK_MMIO_FLIP_TIMEOUT_100NS);
    if (OtherRuns)
        ResumeOther();
    HOST_CHECK(!OtherRuns);
    HOST_CHECK_MSG(!NT_SUCCESS(FlipStatus), "the overtaken window flip ends with 0x%08X", FlipStatus);
    Expected = NEW_BUFFER;
    FlipIs(TRUE);
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK_MSG(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS, "source %u: a mode set ends direct display for good", Shown);
    Withdraw();
    FlipIs(TRUE);
    Release();
    Claim(8, 4);
    Request.Generation = LastGeneration;
}

static NTSTATUS APIENTRY
CheckPlane(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_CHECKMULTIPLANEOVERLAYSUPPORT3 Args)
{
    RECT Full = {0, 0, 8, 4};
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(Args->PlaneCount == 1 && Args->ppPlanes && Args->ppPlanes[0]);
    HOST_CHECK(Args->PostCompositionCount == 1 && Args->ppPostComposition && Args->ppPostComposition[0]);
    if (Args->PlaneCount != 1 || !Args->ppPlanes || !Args->ppPlanes[0] ||
        Args->PostCompositionCount != 1 || !Args->ppPostComposition || !Args->ppPostComposition[0])
        return STATUS_INVALID_PARAMETER;
    const DXGK_MULTIPLANE_OVERLAY_PLANE_WITH_SOURCE2 *Plane = Args->ppPlanes[0];
    HOST_CHECK(Plane->VidPnSourceId == Shown && !Plane->LayerIndex);
    HOST_CHECK(Args->ppPostComposition[0]->VidPnSourceId == Shown);
    Mapping = Args->ppPostComposition[0]->PostComposition;
    HOST_CHECK(!Mapping.Flags.Value && Mapping.Rotation == D3DDDI_ROTATION_IDENTITY);
    HOST_CHECK(RtlEqualMemory(&Full, &Mapping.SrcRect, sizeof(Full)));
    HOST_CHECK(RtlEqualMemory(&Full, &Mapping.DstRect, sizeof(Full)));
    Checked = Plane->PlaneAttributes;
    HOST_CHECK(Checked.ColorSpaceType == D3DDDI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    HOST_CHECK(!Checked.Flags.Value && !Checked.Blend.AlphaBlend && !Checked.SDRWhiteLevel);
    HOST_CHECK(Checked.Rotation == D3DDDI_ROTATION_IDENTITY);
    HOST_CHECK(RtlEqualMemory(&Full, &Checked.SrcRect, sizeof(Full)));
    HOST_CHECK(RtlEqualMemory(&Full, &Checked.DstRect, sizeof(Full)));
    HOST_CHECK(RtlEqualMemory(&Full, &Checked.ClipRect, sizeof(Full)));
    CheckedAllocation = Plane->hAllocation;
    HOST_CHECK(CheckedAllocation == (HANDLE)(ULONG_PTR)Expected);
    ++Checks3;
    RunHook(&AtCheck);
    Args->Supported = Supported3;
    return CheckStatus;
}

static NTSTATUS APIENTRY
SetPlane(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 Args)
{
    HOST_CHECK(TransactionHeld && Args->VidPnSourceId == Shown && Args->PlaneCount == 1);
    if (Args->PlaneCount != 1 || !Args->ppPlanes || !Args->ppPlanes[0]) return STATUS_INVALID_PARAMETER;
    const DXGK_MULTIPLANE_OVERLAY_PLANE3 *Plane = Args->ppPlanes[0];
    HOST_CHECK(!Plane->LayerIndex && Plane->InputFlags.Enabled && Plane->InputFlags.FlipOnNextVSync);
    if (Plane->ContextCount != 1 || !Plane->ppContextData || !Plane->ppContextData[0]) return STATUS_INVALID_PARAMETER;
    HOST_CHECK(Plane->ppContextData[0]->SegmentAddress.QuadPart == Expected);
    if (Expected != NEW_BUFFER)
    {
        HOST_CHECK(CheckedAllocation && CheckedAllocation == Plane->ppContextData[0]->hAllocation);
        HOST_CHECK(RtlEqualMemory(&Checked, &Plane->PlaneAttributes, sizeof(Checked)));
        HOST_CHECK(Args->pPostComposition && RtlEqualMemory(&Mapping, Args->pPostComposition, sizeof(Mapping)));
        CheckedAllocation = NULL;
        if (DisableDuringSet)
            InterlockedOr(&Adapter.MpoDisabledSources, 1 << Shown);
    }
    ++Addresses;
    ++Sets3;
    return AddressStatus;
}

static VOID PrepareGrant(VOID)
{
    RtlZeroMemory(&App, sizeof(App));
    RtlZeroMemory(&Request, sizeof(Request));
    RtlZeroMemory(Releases, sizeof(Releases));
    Start("nominated shared primary");
    Commit(8, 4);
    Device.Handle = 5;
    Adapter.FlipCaps.FlipIndependent = 1;
    Adapter.FlipCaps.FlipOnVSyncMmIo = 1;
    Claim(8, 4);
    App.Adapter = &Adapter;
    App.OwnerProcess = (PEPROCESS)&App;
    App.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    App.Handle = 8;
    App.hMiniportDevice = &App;
    Resource.GlobalShareHandle = 51;
    Buffers[1].Device = &App;
    Buffers[1].Resource = &Resource;
    Buffers[1].Adapter = &Adapter;
    Buffers[1].MiniportHandle = (HANDLE)(ULONG_PTR)0x1000;
    Buffers[1].SegmentId = 1;
    Buffers[1].PrimaryVidPnSourceId = Shown;
    Second.GlobalShareHandle = 52;
    Buffers[3] = Buffers[1];
    Buffers[3].Resource = &Second;
    Buffers[3].MiniportHandle = (HANDLE)(ULONG_PTR)0x3000;
    Third.GlobalShareHandle = 53;
    Buffers[4] = Buffers[1];
    Buffers[4].Resource = &Third;
    Buffers[4].MiniportHandle = (HANDLE)(ULONG_PTR)0x4000;
    KeInitializeEvent(&Wake, NotificationEvent, FALSE);
    Request.Source = Shown;
    Request.Generation = LastGeneration;
    Request.Window = WINDOW + 1;
    Request.Revision = 42;
    Request.Process = (ULONG_PTR)App.OwnerProcess;
    Request.Wake = (ULONG_PTR)&Wake;
    Request.Update = 1;
    Request.Frame.Set.Device = App.Handle;
    Request.Frame.Set.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Request.Frame.Interval = 1;
    Request.Frame.Set.Count = 3;
    Request.Frame.Set.Allocations[0] = 9;
    Request.Frame.Set.Allocations[1] = 10;
    Request.Frame.Set.Allocations[2] = 11;
    Request.Frame.Set.Shares[0] = 51;
    Request.Frame.Set.Shares[1] = 52;
    Request.Frame.Set.Shares[2] = 53;
    HOST_CHECK(!NT_SUCCESS(Control(RXGK_FLIP_GRANT)));
    FlipIs(TRUE);
}

static VOID UsePlanes(BOOLEAN Use)
{
    Adapter.SupportMultiPlaneOverlay = Use;
    Adapter.MaxOverlayPlanes = Use;
    Miniport.InitData.s.DxgkDdiCheckMultiPlaneOverlaySupport3 = Use ? CheckPlane : NULL;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = Use ? SetPlane : NULL;
    Supported3 = Use;
    CheckStatus = STATUS_SUCCESS;
}

static VOID ExpectNoGrant(VOID)
{
    NTSTATUS Status = Control(RXGK_FLIP_GRANT);
    HOST_CHECK(Status == STATUS_GRAPHICS_PRESENT_OCCLUDED);
    if (NT_SUCCESS(Status))
    {
        Withdraw();
        FlipIs(TRUE);
        ++Request.Revision;
    }
}

static VOID TestPlanes(VOID)
{
    const ULONG Formats[] = {DWM_DX_FORMAT_R8G8B8A8_UNORM, DWM_DX_FORMAT_R10G10B10A2_UNORM};
    LONG Latches = 0;

    PrepareGrant();
    Request.Frame.Set.Format = Formats[0];
    ExpectNoGrant();
    Adapter.SupportMultiPlaneOverlay = TRUE;
    Adapter.MaxOverlayPlanes = 3;
    ExpectNoGrant();
    Miniport.InitData.s.DxgkDdiCheckMultiPlaneOverlaySupport3 = CheckPlane;
    ExpectNoGrant();
    Miniport.InitData.s.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = SetPlane;
    Adapter.MaxOverlayPlanes = 0;
    ExpectNoGrant();
    Adapter.MaxOverlayPlanes = 3;
    InterlockedOr(&Adapter.MpoDisabledSources, 1 << Shown);
    ExpectNoGrant();
    FlipIs(TRUE);
    InterlockedOr(&Adapter.MpoDisabledSources, 1 << !Shown);
    Request.Frame.Set.Format = DWM_DX_FORMAT_R16G16B16A16_FLOAT;
    ExpectNoGrant();
    for (ULONG i = 0; i < RTL_NUMBER_OF(Formats); ++i)
    {
        ULONG Before = Checks3, Calls = Sets3;
        Request.Frame.Set.Format = Formats[i];
        HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
        Request.Frame.Set.Format = Formats[!i];
        ++Request.Update;
        HOST_CHECK(!Admit());
        Request.Frame.Set.Format = Formats[i];
        Request.Frame.Slot = 0;
        Supported3 = TRUE;
        QueueApplication();
        ExpectApplication(TRUE);
        ++Latches;
        HOST_CHECK(Checks3 == Before + 1 && Sets3 == Calls + 1);
        HOST_CHECK(Pins == 1 && Queue(Shown)->MmioCurrentAllocation == Primaries[0]);
        Request.Frame.Slot = 1;
        Supported3 = FALSE;
        QueueApplication();
        ExpectApplication(FALSE);
        HOST_CHECK(Checks3 == Before + 2 && Sets3 == Calls + 1);
        HOST_CHECK(Pins == 1 && Queue(Shown)->MmioCurrentAllocation == Primaries[0]);
        HOST_CHECK(!KeReadStateEvent(&Released) && KeReadStateEvent(&Alternate));
        HOST_CHECK(App.PresentStatsCount[Shown] == Latches && !Queue(Shown)->MmioPendingAllocation);
        Withdraw();
        FlipIs(TRUE);
        HOST_CHECK(KeReadStateEvent(&Released) && Sets3 == Calls + 2);
        ++Request.Revision;
    }
    enum { Revoke, Refuse, DisabledSource, NoMemory, PartialFrame, FailureCount };
    for (ULONG Failure = 0; Failure < FailureCount; ++Failure)
    {
        ULONG Before = Checks3;
        HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
        QueueApplication();
        Supported3 = TRUE;
        if (Failure == Revoke) AtCheck = Withdraw;
        if (Failure == Refuse) CheckStatus = STATUS_NOT_SUPPORTED;
        if (Failure == DisabledSource) InterlockedOr(&Adapter.MpoDisabledSources, 1 << Shown);
        if (Failure == NoMemory) HostPoolFailAfter = 0;
        if (Failure == PartialFrame) --Entry.SrcRect.right;
        ExpectApplication(FALSE);
        HOST_CHECK(HostPoolFailAfter == -1);
        HostPoolFailAfter = -1;
        HOST_CHECK(Checks3 == Before + (Failure == Revoke || Failure == Refuse));
        HOST_CHECK(App.PresentStatsCount[Shown] == Latches && Pins == 1);
        HOST_CHECK(NT_SUCCESS(Control(RXGK_FLIP_CHECK)) == (Failure != Revoke && Failure != DisabledSource));
        if (Failure != Revoke || AtCheck) Withdraw();
        AtCheck = NULL;
        CheckStatus = STATUS_SUCCESS;
        FlipIs(TRUE);
        ++Request.Revision;
    }
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    DisableDuringSet = TRUE;
    QueueApplication();
    ExpectApplication(TRUE);
    DisableDuringSet = FALSE;
    LONG Disabled = InterlockedCompareExchange(&Adapter.MpoDisabledSources, 0, 0);
    HOST_CHECK(Disabled == (1 << Shown | 1 << !Shown));
    HOST_CHECK(Control(RXGK_FLIP_CHECK) == STATUS_GRAPHICS_PRESENT_OCCLUDED);
    ++Request.Update;
    Request.Frame.Slot = 0;
    HOST_CHECK(!Admit());
    Withdraw();
    FlipIs(TRUE);
    Disabled = InterlockedCompareExchange(&Adapter.MpoDisabledSources, 0, 0);
    HOST_CHECK(Disabled == 1 << !Shown);
    InterlockedExchange(&Adapter.MpoDisabledSources, 0);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    Commit(6, 4);
    ExpectApplication(FALSE);
    HOST_CHECK_MSG(FlipStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "a window flip for the old mode ends with 0x%08X", FlipStatus);
    Commit(8, 4);
    Adapter.SupportMultiPlaneOverlay = FALSE;
    Adapter.MaxOverlayPlanes = 0;
    Miniport.InitData.s.DxgkDdiCheckMultiPlaneOverlaySupport3 = NULL;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = NULL;
    FlipIs(TRUE);
    HOST_CHECK(App.PresentStatsCount[Shown] == Latches + 1);
    HOST_CHECK(Releases[0] == 3 && Releases[1] == 3 + FailureCount && !Releases[2]);
    DxgkPresentBeginReset(&Adapter);
    DxgkPresentRetireScanout(&Adapter);
    Finish(FALSE);
    HOST_CHECK(!HostObjectReferences);
}

/* The question before the first flip of a grant: a driver that refuses ends it, one that is short of memory does not */
static VOID DriverQuestionTest(VOID)
{
    const NTSTATUS Transient[] = {STATUS_INSUFFICIENT_RESOURCES, STATUS_DELETE_PENDING, STATUS_GRAPHICS_ADAPTER_WAS_RESET};
    const ULONG Before = Expected;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID Made;

    HOST_CHECK(Admit());
    Entry.SrcRect.right = Entry.DstRect.right = 8;
    Entry.SrcRect.bottom = Entry.DstRect.bottom = 4;
    Made = Entry.SourceAllocation->PrimaryVidPnSourceId;
    Entry.SourceAllocation->PrimaryVidPnSourceId = Shown;
    HOST_CHECK(DxgkpCheckWindowFlip(&Adapter, &Entry) == STATUS_SUCCESS);
    Entry.SourceAllocation->PrimaryVidPnSourceId = !Shown;
    HOST_CHECK(DxgkpCheckWindowFlip(&Adapter, &Entry) == STATUS_NOT_SUPPORTED);
    Adapter.SupportMultiPlaneOverlay = TRUE;
    Adapter.MaxOverlayPlanes = 1;
    Miniport.InitData.s.DxgkDdiCheckMultiPlaneOverlaySupport3 = CheckPlane;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = SetPlane;
    Expected = (ULONG)(ULONG_PTR)Entry.SourceAllocation->MiniportHandle;
    Supported3 = TRUE;
    HOST_CHECK(DxgkpCheckWindowFlip(&Adapter, &Entry) == STATUS_SUCCESS);
    CheckStatus = STATUS_INVALID_PARAMETER;
    HOST_CHECK(DxgkpCheckWindowFlip(&Adapter, &Entry) == STATUS_NOT_SUPPORTED);
    for (ULONG i = 0; i < RTL_NUMBER_OF(Transient); ++i)
    {
        CheckStatus = Transient[i];
        HOST_CHECK(DxgkpCheckWindowFlip(&Adapter, &Entry) == Transient[i]);
    }
    CheckStatus = STATUS_SUCCESS;
    Supported3 = FALSE;
    HOST_CHECK(DxgkpCheckWindowFlip(&Adapter, &Entry) == STATUS_NOT_SUPPORTED);
    InterlockedOr(&Adapter.MpoDisabledSources, 1 << Shown);
    HOST_CHECK(DxgkpCheckWindowFlip(&Adapter, &Entry) == STATUS_GRAPHICS_PRESENT_OCCLUDED);
    InterlockedExchange(&Adapter.MpoDisabledSources, 0);
    CheckedAllocation = NULL;
    Expected = Before;
    Entry.SourceAllocation->PrimaryVidPnSourceId = Made;
    Miniport.InitData.s.DxgkDdiCheckMultiPlaneOverlaySupport3 = NULL;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = NULL;
    Adapter.SupportMultiPlaneOverlay = FALSE;
    Adapter.MaxOverlayPlanes = 0;
    HOST_CHECK(!DxgkpFlipAccepted(&Adapter, &Request, FALSE));
    HOST_CHECK(DxgkpFlipAccepted(&Adapter, &Request, TRUE));
    HOST_CHECK(DxgkpFlipAccepted(&Adapter, &Request, FALSE));
    ++Request.Revision;
    HOST_CHECK(!DxgkpFlipAccepted(&Adapter, &Request, TRUE));
    --Request.Revision;
}

static VOID GrantTest(VOID)
{
    BOOLEAN Program;
    NTSTATUS Status;
    DXGKRNL_PRESENT_ENTRY Older;
    DXGKP_SOURCE_OWNER_ADAPTER_STATE Exclusive = {0};

    PrepareGrant();
    Miniport.IsBasicRenderAdapter = TRUE;
    HOST_CHECK(!NT_SUCCESS(Control(RXGK_FLIP_GRANT)));
    Miniport.IsBasicRenderAdapter = FALSE;
    DxgkDisableIndependentFlip = 1;
    HOST_CHECK(!DxgkpFlipCapable(&Adapter));
    DxgkDisableIndependentFlip = 0;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    HOST_CHECK(!Admit());
    Request.Update++;
    Request.Revision--;
    HOST_CHECK(!Admit());
    Request.Revision++;
    Request.Frame.Set.Shares[0]++;
    HOST_CHECK(!Admit());
    Request.Frame.Set.Shares[0]--;
    HOST_CHECK(!Entry.FlipTicket && !Entry.FlipReleased);
    HOST_CHECK(!App.PresentStatsCount[Shown] && Pins == 1);
    App.Handle++;
    HOST_CHECK(!Admit());
    App.Handle--;
    DriverQuestionTest();
    ++Request.Update;
    HOST_CHECK(Admit());
    Older = Entry;
    Status = DxgkVidPnAcquireScanoutLease(&Adapter, &App, Shown, WINDOW + 1, LastGeneration, &Entry, &Program);
    HOST_CHECK(Status == STATUS_SUCCESS && Program);
    if (Program)
        DxgkVidPnReleaseScanoutLease();
    Status = DxgkVidPnAcquireScanoutLease(&Adapter, &Device, Shown, Entry.Window, LastGeneration, &Entry, &Program);
    HOST_CHECK(!NT_SUCCESS(Status) && !Program);
    if (Program)
        DxgkVidPnReleaseScanoutLease();
    Status = DxgkVidPnAcquireScanoutLease(&Adapter, &App, Shown, WINDOW, LastGeneration, &Entry, &Program);
    HOST_CHECK(!NT_SUCCESS(Status) && !Program);
    if (Program)
        DxgkVidPnReleaseScanoutLease();
    Entry.Window++;
    Status = DxgkVidPnAcquireScanoutLease(&Adapter, &App, Shown, Entry.Window, LastGeneration, &Entry, &Program);
    HOST_CHECK(!NT_SUCCESS(Status) && !Program);
    Status = DxgkVidPnAcquireScanoutLease(&Adapter, &Device, Shown, WINDOW, LastGeneration, NULL, &Program);
    HOST_CHECK(!NT_SUCCESS(Status) && !Program);
    Exclusive.Adapter = &Adapter;
    Exclusive.Owners[Shown].OwnerDevice = &Device;
    Exclusive.Owners[Shown].OwnerType = D3DKMT_VIDPNSOURCEOWNER_EXCLUSIVE;
    InsertTailList(&g_SourceOwnerAdapterList, &Exclusive.Entry);
    Request.Update++;
    HOST_CHECK(!Admit());
    RemoveEntryList(&Exclusive.Entry);
    QueueApplication();
    Status = DxgkVidPnAcquireScanoutLease(&Adapter, &App, Shown, Older.Window, LastGeneration, &Older, &Program);
    HOST_CHECK(!NT_SUCCESS(Status) && !Program);
    AtTransaction = Withdraw;
    ExpectApplication(FALSE);
    HOST_CHECK(Pins == 1);
    HOST_CHECK(!NT_SUCCESS(Control(RXGK_FLIP_GRANT)));
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    ExpectApplication(TRUE);
    HOST_CHECK(Pins == 1 && Queue(Shown)->MmioCurrentAllocation == &Buffers[1]);
    HOST_CHECK(App.PresentStatsCount[Shown] == 1);
    HOST_CHECK(App.PresentStatsRefresh[Shown] == Queue(Shown)->VBlankCount);
    HOST_CHECK(App.PresentStatsQpc[Shown] == Queue(Shown)->LastVBlankQpc);
    Request.Frame.Slot = 1;
    Request.Frame.Interval = 0;
    QueueApplication();
    ExpectApplication(TRUE);
    HOST_CHECK(App.PresentStatsCount[Shown] == 2);
    HOST_CHECK(KeReadStateEvent(&Released));
    HOST_CHECK(Pins == 1 && Queue(Shown)->MmioCurrentAllocation == &Buffers[3]);
    Request.Frame.Slot = 2;
    QueueApplication();
    Expected = 0x4000;
    RunOther(ApplicationFlip);
    HOST_CHECK(OtherRuns && Pins == 2);
    HOST_CHECK(!KeReadStateEvent(&Alternate) && !KeReadStateEvent(&Spare));
    HOST_CHECK(App.PresentStatsCount[Shown] == 2);
    HOST_CHECK(Pins == 2 && !Releases[1] && !Releases[2]);
    Withdraw();
    HOST_CHECK(Pins == 2 && !Releases[1] && !Releases[2]);
    VSync();
    if (OtherRuns) ResumeOther();
    HOST_CHECK(!OtherRuns && FlipStatus == STATUS_SUCCESS);
    HOST_CHECK(App.PresentStatsCount[Shown] == 3);
    HOST_CHECK(Pins == 1 && Queue(Shown)->MmioCurrentAllocation == &Buffers[4]);
    HOST_CHECK(KeReadStateEvent(&Alternate) && Releases[1] == 1);
    HOST_CHECK(!KeReadStateEvent(&Spare) && !Releases[2]);
    Expected = NEW_BUFFER;
    FlipIs(TRUE);
    HOST_CHECK(KeReadStateEvent(&Spare) && Releases[2] == 1);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    Request.Frame.Slot = 0;
    QueueApplication();
    ExpectApplication(TRUE);
    HOST_CHECK(KeReadStateEvent(&Alternate));
    HOST_CHECK(Pins == 1 && Queue(Shown)->MmioCurrentAllocation == &Buffers[1]);
    Withdraw();
    HOST_CHECK(!KeReadStateEvent(&Released));
    FlipIs(TRUE);
    HOST_CHECK(KeReadStateEvent(&Released) && Pins == 1);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    DxgkVidPnCleanupDeviceOwners(&App);
    ExpectApplication(FALSE);
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    Commit(6, 4);
    ExpectApplication(FALSE);
    Commit(8, 4);
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    Release();
    Claim(8, 4);
    ExpectApplication(FALSE);
    Request.Generation = LastGeneration;
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    AddressStatus = STATUS_RETRY;
    ExpectApplication(FALSE);
    HOST_CHECK(FlipStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED);
    AddressStatus = STATUS_SUCCESS;
    HOST_CHECK(!Queue(Shown)->MmioPendingAllocation && Pins == 1);
    HOST_CHECK(!NT_SUCCESS(Control(RXGK_FLIP_CHECK)));
    for (ULONG Planes = 0; Planes < 2; ++Planes)
    {
        ULONG Before = Sets3;

        UsePlanes(Planes != 0);
        UnshownIntervalFlip();
        LostWindowFlip();
        FailedWindowFlip();
        OvertakenWindowFlip();
        HOST_CHECK((Sets3 != Before) == (Planes != 0));
    }
    UsePlanes(FALSE);
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    Expected = 0x1000;
    RunOther(ApplicationFlip);
    HOST_CHECK(OtherRuns && Pins == 2 && !KeReadStateEvent(&Released));
    DxgkPresentBeginReset(&Adapter);
    HOST_CHECK(!NT_SUCCESS(Control(RXGK_FLIP_CHECK)));
    if (OtherRuns)
        ResumeOther();
    HOST_CHECK(!OtherRuns && !NT_SUCCESS(FlipStatus));
    HOST_CHECK(!KeReadStateEvent(&Released) && Pins == 2);
    Expected = NEW_BUFFER;
    DxgkPresentRetireScanout(&Adapter);
    HOST_CHECK(KeReadStateEvent(&Released));
    DxgkPresentRetireScanout(&Adapter);
    HOST_CHECK(!Pins && !Queue(Shown)->MmioCurrentAllocation);
    HOST_CHECK(App.PresentStatsCount[Shown] == 4);
    HOST_CHECK(Releases[1] == 1 && Releases[2] == 1);
    Finish(FALSE);
    HOST_CHECK_MSG(!HostObjectReferences, "leaked references %d", HostObjectReferences);
}

static VOID GrantAgain(VOID)
{
    Claim(8, 4);
    Request.Generation = LastGeneration;
    FlipIs(TRUE);
    ++Request.Revision;
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
}

/* No later flip shows up on a source the compositor gave up: its last picture goes back to the application */
static VOID SourceGivenUpTest(VOID)
{
    PrepareGrant();
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    ExpectApplication(TRUE);
    Withdraw();
    HOST_CHECK(!KeReadStateEvent(&Released) && !Releases[0]);
    Release();
    HOST_CHECK(KeReadStateEvent(&Released) && Releases[0] == 1);
    HOST_CHECK(Pins == 1 && Queue(Shown)->MmioCurrentAllocation == &Buffers[1]);
    GrantAgain();
    HOST_CHECK(Pins == 1 && Releases[0] == 1);

    for (ULONG Compositor = 0; Compositor < 2; ++Compositor)
    {
        QueueApplication();
        Expected = 0x1000;
        RunOther(ApplicationFlip);
        HOST_CHECK(OtherRuns);
        HostSetInterruptTime(KeQueryInterruptTime() + DXGK_MMIO_FLIP_TIMEOUT_100NS);
        if (OtherRuns)
            ResumeOther();
        HOST_CHECK(!OtherRuns);
        Expected = NEW_BUFFER;
        if (Compositor)
            FlipIsLost();
        HOST_CHECK(!KeReadStateEvent(&Released) && Releases[0] == 1 + Compositor);
        Release();
        HOST_CHECK(KeReadStateEvent(&Released) && Releases[0] == 2 + Compositor);
        GrantAgain();
        HOST_CHECK(Pins == 1 && Releases[0] == 2 + Compositor);
    }
    Finish(TRUE);
    HOST_CHECK_MSG(!HostObjectReferences, "leaked references %d", HostObjectReferences);
}

VOID DxgkBlockInterruptCallbacks(PDXGKRNL_ADAPTER a) { a->InterruptCallbacksBlocked = 1; }
VOID DxgkUnblockInterruptCallbacks(PDXGKRNL_ADAPTER a) { a->InterruptCallbacksBlocked = 0; }
VOID DxgkVidMmKickDeferredDestroyBatches(PDXGKRNL_ADAPTER a) { }
NTSTATUS DxgkVidMmPrepareForIdle(PDXGKRNL_ADAPTER a) { return STATUS_SUCCESS; }
VOID DxgkVidMmQuiesceAdapter(PDXGKRNL_ADAPTER a) { }
VOID DxgkVidMmResumeAdapter(PDXGKRNL_ADAPTER a) { }
NTSTATUS VidSchSuspendScheduler(PDXGKRNL_ADAPTER a) { return STATUS_SUCCESS; }
NTSTATUS VidSchHoldRendering(PDXGKRNL_ADAPTER a, ULONG TimeoutMs) { return STATUS_SUCCESS; }
VOID VidSchReleaseRendering(PDXGKRNL_ADAPTER a) { }
NTSTATUS VidSchResumeScheduler(PDXGKRNL_ADAPTER a) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmPrepareForPowerDown(PDXGKRNL_ADAPTER a) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmRestoreAfterPowerUp(PDXGKRNL_ADAPTER a) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmRestoreHostApertures(PDXGKRNL_ADAPTER a) { return STATUS_SUCCESS; }
NTSTATUS DxgkGpuVaRestorePagingProcess(PDXGKRNL_ADAPTER a) { return STATUS_SUCCESS; }
VOID DxgkMarkAdapterProcessTablesLost(PDXGKRNL_ADAPTER a) { }
VOID DxgkVidMmSaveBeforeSleep(PDXGKRNL_ADAPTER a, ULONG TimeoutMs) { }
VOID DxgkKmtHoldRequests(PDXGKRNL_ADAPTER a, BOOLEAN Hold) { }
BOOLEAN DxgkKmtIoctlsInFlight(VOID) { return FALSE; }
VOID DxgkRequestCompositionRefresh(VOID) { }

PDEVICE_OBJECT GDxgControlDeviceObject;
static DRIVER_OBJECT BusDriver;
static DEVICE_OBJECT Bus, Fdo;
static BOOLEAN ReleaseAtBus;
static NTSTATUS BusStatus;

static NTSTATUS NTAPI BusPower(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    if (ReleaseAtBus)
        Release();
    ReleaseAtBus = FALSE;
    Irp->IoStatus.Status = BusStatus;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return BusStatus;
}

static NTSTATUS NTAPI PowerDone(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static VOID SetPower(DEVICE_POWER_STATE State)
{
    PIRP Irp = HostAllocateIrp(3);
    PIO_STACK_LOCATION Stack;

    IoSetCompletionRoutine(Irp, PowerDone, NULL, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->DeviceObject = &Fdo;
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State.DeviceState = State;
    HOST_CHECK(DxgkpMiniportPowerDispatch(&Fdo, Irp) == BusStatus);
    HOST_CHECK(!Adapter.Level3TransitionOwnerThread && !Adapter.KmdExclusiveOwnerThread);
    free(Irp);
}

/* The application shows its picture directly on an adapter that can sleep and stop */
static VOID ShowDirect(VOID)
{
    PrepareGrant();
    Fdo.DeviceExtension = &Adapter;
    Bus.DriverObject = &BusDriver;
    Bus.StackSize = 1;
    BusDriver.MajorFunction[IRP_MJ_POWER] = BusPower;
    BusStatus = STATUS_SUCCESS;
    Adapter.LowerDeviceObject = &Bus;
    Adapter.DevicePowerState = PowerDeviceD0;
    Adapter.SystemPowerState = PowerSystemWorking;
    Adapter.MiniportDeviceContext = &Miniport;
    Adapter.SchedulerClassKickQueued = 1;
    KeInitializeMutex(&Adapter.AdapterMutex, 0);
    KeInitializeMutex(&Adapter.Level3TransitionMutex, 0);
    KeInitializeMutex(&Adapter.MiniportCallbackMutex, 0);
    KeInitializeMutex(&Adapter.SharedPrimaryMutex, 0);
    KeInitializeMutex(&Adapter.KmdExclusiveMutex, 0);
    KeInitializeEvent(&Adapter.AdapterStopCompletedEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Adapter.SubmitDmaReservationsDrainedEvent, NotificationEvent, TRUE);
    KeInitializeSpinLock(&Adapter.SubmitDmaLock);
    InitializeListHead(&Adapter.SubmitDmaListHead);
    InitializeListHead(&Adapter.SubmitDmaRetireListHead);
    InitializeListHead(&Adapter.DmaBufferDestroyListHead);
    HOST_CHECK(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS);
    QueueApplication();
    ExpectApplication(TRUE);
    HOST_CHECK(!KeReadStateEvent(&Released) && !Releases[0]);
}

static VOID ReturnedOnce(PCSTR Name)
{
    HOST_CHECK_MSG(KeReadStateEvent(&Released) && Releases[0] == 1, "%s: the picture came back %u times", Name, Releases[0]);
    HOST_CHECK_MSG(Adapter.PresentQueueActiveCalls == 0, "%s: %d references to the present queues", Name, Adapter.PresentQueueActiveCalls);
}

/* The compositor may give a source up while its adapter sleeps, stops or is gone */
static VOID SourceGivenUpWhileAwayTest(VOID)
{
    ShowDirect();
    SetPower(PowerDeviceD3);
    HOST_CHECK(Adapter.DevicePowerState == PowerDeviceD3);
    Release();
    SetPower(PowerDeviceD0);
    HOST_CHECK(Adapter.DevicePowerState == PowerDeviceD0);
    ReturnedOnce("given up asleep");
    GrantAgain();
    HOST_CHECK(Releases[0] == 1);
    Finish(TRUE);

    ShowDirect();
    ReleaseAtBus = TRUE;
    BusStatus = STATUS_UNSUCCESSFUL;
    SetPower(PowerDeviceD3);
    HOST_CHECK(!ReleaseAtBus && Adapter.DevicePowerState == PowerDeviceD0);
    ReturnedOnce("given up as the adapter fails to sleep");
    GrantAgain();
    Finish(TRUE);

    for (ULONG Round = 0; Round < 4; ++Round)
    {
        BOOLEAN System = Round & 1, InFlight = Round & 2;
        BOOLEAN OnScreen;

        ShowDirect();
        if (InFlight)
        {
            Request.Frame.Slot = 1;
            QueueApplication();
            Expected = 0x3000;
            RunOther(WorkerFlip);
            HOST_CHECK(OtherRuns && Pins == 2);
            Expected = NEW_BUFFER;
        }
        if (System)
            Adapter.SystemPowerState = PowerSystemSleeping3;
        SetPower(PowerDeviceD3);
        HOST_CHECK(!OtherRuns && Adapter.DevicePowerState == PowerDeviceD3);
        Adapter.SystemPowerState = PowerSystemWorking;
        SetPower(PowerDeviceD0);
        OnScreen = Queue(Shown)->MmioCurrentAllocation != NULL;
        HOST_CHECK_MSG(Releases[0] == !OnScreen, "round %u: a picture that is %s the screen after a sleep came back %u times",
                       Round, OnScreen ? "still on" : "off", Releases[0]);
        HOST_CHECK((Pins != 0) == OnScreen);
        HOST_CHECK_MSG(!InFlight || Releases[1] == !OnScreen, "round %u: the flip in flight came back %u times", Round, Releases[1]);
        if (!OnScreen)
        {
            HOST_CHECK(KeReadStateEvent(&Wake) && !NT_SUCCESS(Control(RXGK_FLIP_CHECK)));
            Request.Frame.Slot = 0;
            FlipIs(TRUE);
            KeClearEvent(&Wake);
            ++Request.Revision;
            HOST_CHECK_MSG(Control(RXGK_FLIP_GRANT) == STATUS_SUCCESS, "round %u: no direct display after a sleep", Round);
            QueueApplication();
            ExpectApplication(TRUE);
            HOST_CHECK(Releases[0] == 1 && Pins == 1);
            Releases[0] = 0;
        }
        Release();
        ReturnedOnce("given up after a sleep");
        GrantAgain();
        Finish(TRUE);
    }

    ShowDirect();
    ReleaseAtStop = TRUE;
    HOST_CHECK(DxgkAdapterStop(&Adapter) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(!ReleaseAtStop && Adapter.State == DxgkAdapterStateStarted);
    ReturnedOnce("given up during a stop that was called off");
    GrantAgain();
    Finish(TRUE);

    ShowDirect();
    DxgkPresentBeginStop(&Adapter);
    Adapter.State = DxgkAdapterStateSurpriseRemoved;
    Release();
    HOST_CHECK(!Releases[0]);
    DxgkPresentRetireScanout(&Adapter);
    ReturnedOnce("given up before the adapter is removed");
    HOST_CHECK(!Pins);

    Adapter.State = DxgkAdapterStateStarted;
    DxgkPresentResume(&Adapter);
    GrantAgain();
    QueueApplication();
    ExpectApplication(TRUE);
    DxgkPresentBeginStop(&Adapter);
    Adapter.State = DxgkAdapterStateRemoved;
    DxgkPresentRetireScanout(&Adapter);
    HOST_CHECK(Releases[0] == 2 && !Pins);
    Release();
    HOST_CHECK_MSG(Releases[0] == 2, "a picture of a removed adapter came back twice");
    Adapter.State = DxgkAdapterStateStarted;
    DxgkPresentResume(&Adapter);
    Claim(8, 4);
    Finish(FALSE);
    HOST_CHECK_MSG(!HostObjectReferences, "leaked references %d", HostObjectReferences);
}

static ULONG RefusalLines;

ULONG vDbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, va_list ap)
{
    RefusalLines += strstr(Format, "no grant for source") != NULL;
    if (getenv("HOSTWDK_TRACE"))
        vfprintf(stderr, Format, ap);
    return 0;
}

/* A window whose format the screen never takes asks with every composed frame, sometimes before the frame is on screen */
static VOID RefusedWindowLines(VOID)
{
    ULONG Frame;

    PrepareGrant();
    Request.Frame.Set.Format = DWM_DX_FORMAT_R16G16B16A16_FLOAT;
    RefusalLines = 0;
    for (Frame = 0; Frame < 20; ++Frame)
    {
        ++Request.Revision;
        if (Frame & 1)
        {
            RunOther(Flip);
            HOST_CHECK(OtherRuns);
            HOST_CHECK(!NT_SUCCESS(Control(RXGK_FLIP_GRANT)));
            VSync();
            if (OtherRuns)
                ResumeOther();
        }
        else
        {
            FlipIs(TRUE);
            HOST_CHECK(!NT_SUCCESS(Control(RXGK_FLIP_GRANT)));
        }
    }
    HOST_CHECK_MSG(RefusalLines == 1, "source %u: 20 frames of one refused window write %u lines", Shown, RefusalLines);
    Finish(TRUE);
}

int main(void)
{
    ULONG i;

    for (Shown = 0; Shown < SOURCES; ++Shown)
    {
        RtlZeroMemory(&Request, sizeof(Request));
        RtlZeroMemory(&App, sizeof(App));
        RtlZeroMemory(Releases, sizeof(Releases));
        GrantTest();
        TestPlanes();
        SourceGivenUpTest();
        SourceGivenUpWhileAwayTest();
        RefusedWindowLines();
    }
    Shown = 0;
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
