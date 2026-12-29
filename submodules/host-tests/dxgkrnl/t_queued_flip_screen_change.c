/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A flip that waits for its refresh does not hold up a change of the screens
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ucontext.h>
#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"
#include <hostrt.h>
#include "drivers/directx/dxgkrnl/fliprequest.h"
#include "drivers/directx/dxgkrnl/vidpn.h"
__typeof__(DxgkVidPnAcquireScanoutLease) RealAcquireLease;
__typeof__(DxgkVidPnReleaseScanoutLease) RealReleaseLease;
#define DxgkVidPnAcquireScanoutLease RealAcquireLease
#define DxgkVidPnReleaseScanoutLease RealReleaseLease
#include "drivers/directx/dxgkrnl/vidpn.c"
#undef DxgkVidPnAcquireScanoutLease
#undef DxgkVidPnReleaseScanoutLease
#include "drivers/directx/dxgkrnl/display.c"
#include "drivers/directx/dxgkrnl/display_core.c"
#include "drivers/directx/dxgkrnl/adapter.c"
static VOID PowerDemand(PDXGKRNL_ADAPTER a);
#define DxgkVsyncPowerDemand PowerDemand
#include "drivers/directx/dxgkrnl/present.c"
#undef DxgkVsyncPowerDemand
#define DxgkpResolveCrossAdapterSource DxgkpResolveRealCrossAdapterSource
#include "drivers/directx/dxgkrnl/dma.c"
#undef DxgkpResolveCrossAdapterSource
#include "drivers/directx/dxgkrnl/present_queue_core.c"
#include "drivers/directx/dxgkrnl/submit_reservation_core.c"

DPT_BANK g_DxgPresentTrace;
ULONG DxgkDisableIndependentFlip;

#define SOURCES 2
#define PRIMARY 0x100
#define SHADOW 0x200

static DXGKRNL_ADAPTER Adapter, Renderer;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device, OtherDevice;
static DXGKP_DISPLAY_BRIDGE Bridge;
static DXGKP_WIN32K_SESSION Session;
static DXGKVMM_ALLOCATION Buffer, OtherBuffer, Primaries[2], Shadow;
static ULONG Work, OtherWork, Ran, Ended, OtherEnded, Released, OtherReleased, Resolved, Repaints;
static NTSTATUS EndStatus, OtherEndStatus, OtherResult = STATUS_INVALID_DEVICE_STATE;
static const char *Case = "start";

static ucontext_t MainThread, ChangeThread;
static UCHAR ChangeStack[1 << 20];
static BOOLEAN OnChange, ChangeRuns, StopInside, ReferenceFails, Unheld, RunIsOccluded;
static VOID (*WhileWaiting)(VOID), (*WhileRepainting)(VOID), (*WhileBlocked)(VOID), (*OnceQueued)(VOID), (*AfterDrop)(VOID), (*WhileOrdered)(VOID);
static ULONG Waits, NoRoom;
static PDXGKP_VIDPN NextVidPn, OldVidPn;
static BOOLEAN NextCommitted, NextHeadless;

static PDXGKRNL_PRESENT_QUEUE Queue(ULONG Source) { return &((PDXGKRNL_PRESENT_QUEUE)Adapter.PresentQueues)[Source]; }

static VOID GiveWay(VOID)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    swapcontext(&ChangeThread, &MainThread);
}

static VOID ResumeChange(VOID)
{
    OnChange = TRUE;
    swapcontext(&MainThread, &ChangeThread);
    OnChange = FALSE;
}

static VOID Once(VOID (**Hook)(VOID))
{
    VOID (*Routine)(VOID) = *Hook;

    *Hook = NULL;
    if (Routine != NULL)
        Routine();
}

static VOID PowerDemand(PDXGKRNL_ADAPTER a)
{
    Once(&OnceQueued);
    DxgkVsyncPowerDemand(a);
}

BOOLEAN ExAcquireRundownProtection(PEX_RUNDOWN_REF Ref)
{
    if (Ref->Count & 1)
        return FALSE;
    Ref->Count += 2;
    return TRUE;
}

VOID ExReleaseRundownProtection(PEX_RUNDOWN_REF Ref)
{
    HOST_CHECK(Ref->Count >= 2);
    Ref->Count -= 2;
}

VOID ExWaitForRundownProtectionRelease(PEX_RUNDOWN_REF Ref)
{
    Ref->Count |= 1;
    while (Ref->Count != 1)
    {
        if (!OnChange)
            HostFail("%s: the wait for the shared surface would block", Case);
        GiveWay();
    }
}

static KEVENT DwmEvent;
static POBJECT_TYPE EventType;
POBJECT_TYPE *ExEventObjectType = &EventType;

NTSTATUS NTAPI ZwCreateEvent(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, EVENT_TYPE Type, BOOLEAN State)
{
    *Handle = &DwmEvent;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION Information)
{
    *Object = Handle;
    ObReferenceObject(Handle);
    return STATUS_SUCCESS;
}

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a) { return TRUE; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a) { }

static VOID NTAPI Win32kCallout(PVOID Params)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(((PVIDEO_WIN32K_CALLBACKS_PARAMS)Params)->CalloutType == VideoRepaintDesktop);
    ++Repaints;
    Once(&WhileRepainting);
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (AfterDrop != NULL && Ended != 0 && Object == &Queue(1)->ExecutionMutex)
        Once(&AfterDrop);
    if (Header->SignalState <= 0)
    {
        if (Timeout != NULL && Timeout->QuadPart == 0)
            return STATUS_TIMEOUT;
        Once(&WhileOrdered);
        if (Header->SignalState > 0)
            return STATUS_SUCCESS;
        if (Object != &Adapter.SharedPrimaryMutex || OnChange || !ChangeRuns)
            HostFail("%s: the wait for %p would block", Case, Object);
        Once(&WhileBlocked);
        if (Header->SignalState <= 0)
        {
            HOST_CHECK_MSG(FALSE, "%s: a program that holds the present queues waits for the change after the stop", Case);
            ResumeChange();
        }
    }
    if (Header->Type == SynchronizationEvent || Header->Type == MutantObject)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeWaitForMultipleObjects(ULONG Count, PVOID Objects[], WAIT_TYPE Type, KWAIT_REASON Reason, KPROCESSOR_MODE Mode,
                                        BOOLEAN Alertable, PLARGE_INTEGER Timeout, PKWAIT_BLOCK Blocks)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Count == 2 && Objects[0] == &Adapter.SharedPrimaryMutex)
    {
        HOST_CHECK(Type == WaitAny && Timeout == NULL && Objects[1] == &Adapter.PresentStopEvent);
        if (Adapter.SharedPrimaryMutex.Header.SignalState <= 0)
        {
            HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 1, "%s: a waiting program holds the shared surface", Case);
            Once(&WhileBlocked);
        }
        if (Adapter.SharedPrimaryMutex.Header.SignalState > 0)
        {
            Adapter.SharedPrimaryMutex.Header.SignalState--;
            return STATUS_WAIT_0;
        }
        if (Adapter.PresentStopEvent.Header.SignalState <= 0)
            HostFail("%s: the wait for the change would block", Case);
        return STATUS_WAIT_1;
    }
    if (++Waits > 10)
        HostFail("%s: the program waits forever", Case);
    HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count <= 1, "%s: a waiting program holds the shared surface", Case);
    if (Adapter.SharedSurfaceRundown.Count > 1)
    {
        WhileWaiting = NULL;
        NoRoom = 0;
        DxgkpCancelQueuedPresents(&Adapter, &Device, NULL);
        return STATUS_WAIT_0;
    }
    Once(&WhileWaiting);
    return STATUS_WAIT_0;
}

NTSTATUS DxgkContextOrderCheckRoom(PDXGKRNL_CONTEXT Context, DXGK_CONTEXT_ORDER_ROOM Room) { return NoRoom ? STATUS_DEVICE_BUSY : STATUS_SUCCESS; }

NTSTATUS DxgkContextOrderWaitForRoom(PDXGKRNL_CONTEXT Context, DXGK_CONTEXT_ORDER_ROOM Room, ULONGLONG Deadline)
{
    (VOID)KeWaitForMultipleObjects(0, NULL, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);
    return NoRoom && --NoRoom ? STATUS_DEVICE_BUSY : STATUS_SUCCESS;
}

BOOLEAN DxgkSyncHasPeriodicFences(VOID) { return FALSE; }
VOID DxgkSyncAdvancePeriodicFences(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { }
VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { }
BOOLEAN NTAPI PsIsThreadTerminating(PETHREAD Thread) { return FALSE; }
VOID DxgkDereferenceContext(PDXGKRNL_CONTEXT Context) { }
VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION Allocation) { }
ULONGLONG DxgkVidMmSnapshotTrackedSubmissions(PDXGKVMM_ALLOCATION Allocation) { return 1; }

NTSTATUS DxgkVidMmReferenceAllocation(HANDLE Handle, PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d, PDXGKVMM_ALLOCATION *Allocation)
{
    ULONG_PTR Value = (ULONG_PTR)Handle;

    if (ReferenceFails)
        return STATUS_INVALID_HANDLE;
    *Allocation = Value == SHADOW ? &Shadow : &Primaries[Value - PRIMARY];
    ++(*Allocation)->ReferenceCount;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation)
{
    HOST_CHECK_MSG(Allocation->ReferenceCount > 0, "%s: an allocation is released twice", Case);
    --Allocation->ReferenceCount;
}

static ULONG IdleWaits;

VOID DxgkDereferenceAdapter(PDXGKRNL_ADAPTER a) { }

ULONG DxgkReferenceStartedAdapters(PDXGKRNL_ADAPTER *Adapters, ULONG Capacity)
{
    Adapters[0] = &Adapter;
    return 1;
}

NTSTATUS DxgkDeviceWaitForIdle(PDXGKRNL_DEVICE d)
{
    HOST_CHECK_MSG(Renderer.SharedSurfaceRundown.Count == 0, "%s: the frame holds up a change on the adapter that drew it", Case);
    ++IdleWaits;
    return STATUS_SUCCESS;
}

NTSTATUS DxgkpResolveCrossAdapterSource(const DXGKRNL_PRESENT_ENTRY *Entry, PVOID *SourceVa, PULONG SourcePitch)
{
    HOST_CHECK_MSG(!Adapter.SharedSurfaceRundown.Count || !Queue(Entry->VidPnSourceId)->VSyncWorkQueued,
                   "%s: the copy runs with the shared surface held, which it takes itself", Case);
    *SourceVa = &Work;
    *SourcePitch = 0;
    ++Resolved;
    return Queue(Entry->VidPnSourceId)->VSyncWorkQueued ? STATUS_CANCELLED : STATUS_SUCCESS;
}

NTSTATUS DxgkVidMmWaitForSubmissionSequence(PDXGKVMM_ALLOCATION Allocation, ULONGLONG Sequence, BOOLEAN DoNotWait)
{
    HOST_CHECK_MSG(Unheld || Adapter.SharedSurfaceRundown.Count > 1, "%s: a present runs without holding the shared surface", Case);
    HOST_CHECK_MSG(!Unheld || Adapter.SharedSurfaceRundown.Count < 2, "%s: a present holds a shared surface that it does not use", Case);
    ++Ran;
    if (Allocation == &OtherBuffer)
        return OtherResult;
    return RunIsOccluded ? STATUS_GRAPHICS_PRESENT_OCCLUDED : STATUS_CANCELLED;
}

NTSTATUS DxgkDeviceWorkCreate(PDXGKRNL_DEVICE d, BOOLEAN Memory, PDXGKRNL_DEVICE_WORK *Item)
{
    *Item = (PDXGKRNL_DEVICE_WORK)(d == &OtherDevice ? &OtherWork : &Work);
    return STATUS_SUCCESS;
}

NTSTATUS DxgkDeviceWorkActivate(PDXGKRNL_DEVICE_WORK Item)
{
    HOST_CHECK_MSG(Unheld || Adapter.SharedSurfaceRundown.Count > 1, "%s: a present enters the queue without holding the shared surface", Case);
    return STATUS_SUCCESS;
}

VOID DxgkDeviceWorkDestroy(PDXGKRNL_DEVICE_WORK Item)
{
    if (Item == (PDXGKRNL_DEVICE_WORK)&Work)
        ++Released;
    if (Item == (PDXGKRNL_DEVICE_WORK)&OtherWork)
        ++OtherReleased;
}

VOID DxgkDeviceWorkCompleteWithStatus(PDXGKRNL_DEVICE_WORK Item, NTSTATUS Status) { HOST_CHECK_MSG(FALSE, "%s: the present fails before it is queued, 0x%08X", Case, Status); }

VOID DxgkDeviceCompletePresent(PDXGKRNL_DEVICE d, PDXGKRNL_DEVICE_WORK Item, NTSTATUS Status)
{
    if (d == &OtherDevice)
    {
        HOST_CHECK(Item == (PDXGKRNL_DEVICE_WORK)&OtherWork);
        ++OtherEnded;
        OtherEndStatus = Status;
        return;
    }
    HOST_CHECK(d == &Device && Item == (PDXGKRNL_DEVICE_WORK)&Work);
    ++Ended;
    EndStatus = Status;
}

static NTSTATUS APIENTRY DriverPresent(IN_CONST_HANDLE Context, INOUT_PDXGKARG_PRESENT Args) { return STATUS_SUCCESS; }

static PDXGKP_VIDPN NewVidPn(ULONG Paths)
{
    PDXGKP_VIDPN v = DxgkpAllocateVidPn(&Adapter, 2);
    ULONG Source;

    v->NumSources = SOURCES;
    v->NumTargets = 2;
    for (Source = 0; Source < SOURCES; ++Source)
    {
        D3DKMDT_VIDPN_SOURCE_MODE *Mode;

        v->SourceModeSets[Source] = DxgkpAllocateSourceModeSet(v, Source);
        v->TargetModeSets[Source] = DxgkpAllocateTargetModeSet(v, Source);
        Mode = &v->SourceModeSets[Source]->Modes[0];
        RtlZeroMemory(Mode, sizeof(*Mode));
        Mode->Type = D3DKMDT_RMT_GRAPHICS;
        Mode->Format.Graphics.PrimSurfSize.cx = 800;
        Mode->Format.Graphics.PrimSurfSize.cy = 600;
        Mode->Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
        v->SourceModeSets[Source]->NumModes = v->SourceModeSets[Source]->NextModeId = 1;
        v->SourceModeSets[Source]->PinnedModeId = Mode->Id;
        if (Paths & (1 << Source))
        {
            v->Paths[v->NumPaths].VidPnSourceId = v->Paths[v->NumPaths].VidPnTargetId = Source;
            v->Paths[v->NumPaths++].ContentTransformation.Rotation = D3DKMDT_VPPR_IDENTITY;
        }
    }
    return v;
}

static VOID ChangeScreens(VOID)
{
    (VOID)KeWaitForSingleObject(&Adapter.SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    DxgkpBeginSharedSurfaceMutationLocked(&Adapter);
    if (StopInside)
        GiveWay();
    if (NextVidPn != NULL)
    {
        OldVidPn = (PDXGKP_VIDPN)Adapter.VidPn;
        Adapter.VidPn = (HANDLE)NextVidPn;
        Adapter.VidPnCommitted = NextCommitted;
        Adapter.HeadlessDesktop = NextHeadless;
        Adapter.CommittedWidth = 800;
        Adapter.CommittedHeight = 600;
        NextVidPn = NULL;
    }
    DxgkpEndSharedSurfaceMutationLocked(&Adapter);
    KeReleaseMutex(&Adapter.SharedPrimaryMutex, FALSE);
    if (OldVidPn != NULL)
        DxgkVidPnDestroy((D3DKMDT_HVIDPN)OldVidPn);
    OldVidPn = NULL;
    ChangeRuns = FALSE;
}

static VOID StartChange(PDXGKP_VIDPN v)
{
    NextVidPn = v;
    NextCommitted = v != NULL && v->NumPaths != 0;
    NextHeadless = v != NULL && v->NumPaths == 0;
    ChangeRuns = TRUE;
    getcontext(&ChangeThread);
    ChangeThread.uc_stack.ss_sp = ChangeStack;
    ChangeThread.uc_stack.ss_size = sizeof(ChangeStack);
    ChangeThread.uc_link = &MainThread;
    makecontext(&ChangeThread, ChangeScreens, 0);
    ResumeChange();
}

static VOID ExpectChanged(VOID)
{
    HOST_CHECK_MSG(!ChangeRuns, "%s: the change of the screens waits for a present that waits for its refresh", Case);
    if (ChangeRuns)
    {
        DxgkpCancelQueuedPresents(&Adapter, &Device, NULL);
        ResumeChange();
    }
}

static VOID Change(PDXGKP_VIDPN v)
{
    StartChange(v);
    ExpectChanged();
}

static VOID StartChangeAndStop(PDXGKP_VIDPN v)
{
    StopInside = TRUE;
    StartChange(v);
    StopInside = FALSE;
}

static VOID Begin(const char *Name)
{
    Case = Name;
    Change(NewVidPn(3));
    HostRunWorkItems();
    Ran = Ended = OtherEnded = Released = OtherReleased = Repaints = Waits = 0;
    EndStatus = OtherEndStatus = STATUS_PENDING;
}

static DXGKRNL_PRESENT_ENTRY NewEntry(ULONG Source)
{
    DXGKRNL_PRESENT_ENTRY Entry;

    RtlZeroMemory(&Entry, sizeof(Entry));
    Entry.Type = DxgkPresentTypeFlip;
    Entry.VidPnSourceId = Source;
    Entry.Device = &Device;
    Entry.hSource = 1;
    Entry.SourceAllocation = &Buffer;
    ++Buffer.ReferenceCount;
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_ONE;
    HOST_CHECK(DxgkpAcquireSharedSurfaceSnapshot(&Adapter, &Entry.SharedSurface) == STATUS_SUCCESS);
    return Entry;
}

static NTSTATUS Send(DXGKRNL_PRESENT_ENTRY Entry)
{
    ULONG64 Id;

    return DxgkpQueuePresent(&Adapter, &Entry, &Id);
}

static VOID Flip(ULONG Source)
{
    NTSTATUS Status = Send(NewEntry(Source));

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the flip is queued with 0x%08X", Case, Status);
    HOST_CHECK_MSG(Queue(Source)->Count == 1, "%s: %u flips wait for a refresh, expected 1", Case, Queue(Source)->Count);
}

static DXGKRNL_PRESENT_ENTRY NewCopy(ULONG Source, BOOLEAN IntoPrimary)
{
    DXGKRNL_PRESENT_ENTRY Entry = NewEntry(Source);

    Entry.Type = DxgkPresentTypeBlt;
    Entry.hDestination = 2;
    Entry.DestinationAllocation = IntoPrimary ? Entry.SharedSurface.PrimaryAllocation : &Buffer;
    ++Entry.DestinationAllocation->ReferenceCount;
    Entry.DestinationIsSharedPrimary = IntoPrimary;
    return Entry;
}

static DXGKRNL_PRESENT_ENTRY NewUnheldCopy(ULONG Source)
{
    DXGKRNL_PRESENT_ENTRY Entry = NewCopy(Source, FALSE);

    DxgkpReleaseSharedSurfaceSnapshot(&Entry.SharedSurface);
    return Entry;
}

static VOID Refresh(ULONG Source)
{
    KIRQL Irql;

    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    DxgkpNotifyVSync(&Adapter, Source);
    KeLowerIrql(Irql);
    HostRunWorkItems();
}

static VOID CheckIdle(VOID)
{
    ULONG Source;

    for (Source = 0; Source < SOURCES; ++Source)
    {
        HOST_CHECK_MSG(Queue(Source)->Count == 0, "%s: a present is left on source %u", Case, Source);
        HOST_CHECK_MSG(DxgkPresentLimitCoreGetReserved(DxgkDevicePresentLimitForSource(&Device.PresentLimit, Source)) == 0,
                       "%s: a present still counts on source %u", Case, Source);
        HOST_CHECK_MSG(DxgkPresentLimitCoreGetReserved(DxgkDevicePresentLimitForSource(&OtherDevice.PresentLimit, Source)) == 0,
                       "%s: a present of the other program still counts on source %u", Case, Source);
        HOST_CHECK_MSG(Queue(Source)->VSyncWorkQueued == 0, "%s: the worker of source %u does not end", Case, Source);
    }
    HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 0, "%s: the shared surface is still held", Case);
    HOST_CHECK_MSG(Adapter.PresentQueueActiveCalls == 0, "%s: the present queues are still held", Case);
    HOST_CHECK_MSG(Buffer.ReferenceCount == 0 && OtherBuffer.ReferenceCount == 0 && Primaries[0].ReferenceCount == 0 && Primaries[1].ReferenceCount == 0 && Shadow.ReferenceCount == 0,
                   "%s: an allocation is still referenced", Case);
}

static VOID ExpectOccludedAndDrawn(ULONG Frames)
{
    HostRunWorkItems();
    HOST_CHECK_MSG(Ended == 1 && EndStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: ended %u times, 0x%08X, expected occluded", Case, Ended, EndStatus);
    HOST_CHECK_MSG(Ran == 0, "%s: a present for the old screens runs", Case);
    HOST_CHECK_MSG(Repaints == Frames, "%s: the desktop is asked for %u new frames, expected %u", Case, Repaints, Frames);
    CheckIdle();
}

static VOID ExpectOccluded(VOID) { ExpectOccludedAndDrawn(1); }

static VOID ExpectRan(VOID)
{
    HostRunWorkItems();
    HOST_CHECK_MSG(Ended == 1 && Ran == 1, "%s: ran %u and ended %u times, 0x%08X, expected once", Case, Ran, Ended, EndStatus);
    HOST_CHECK_MSG(Repaints == 0, "%s: the desktop is asked for a new frame", Case);
    CheckIdle();
}

static VOID ExpectWaiting(ULONG Source)
{
    HostRunWorkItems();
    HOST_CHECK_MSG(Ended == 0 && Ran == 0, "%s: the flip ran %u and ended %u times, 0x%08X, before its refresh", Case, Ran, Ended, EndStatus);
    HOST_CHECK_MSG(Queue(Source)->Count == 1, "%s: the flip left the queue", Case);
    HOST_CHECK_MSG(Buffer.ReferenceCount != 0, "%s: the waiting present does not keep its buffer", Case);
    HOST_CHECK_MSG(Queue(Source)->VSyncWorkQueued == 0, "%s: the worker does not sleep", Case);
}

static VOID ExpectKept(ULONG Source)
{
    ExpectWaiting(Source);
    Refresh(Source);
    ExpectRan();
}

static VOID CheckFlips(VOID)
{
    ULONGLONG Last;
    DXGKRNL_PRESENT_ENTRY Entry;
    PDXGKP_VIDPN v;

    Case = "no mode yet";
    Flip(1);
    Change(NULL);
    ExpectWaiting(1);
    DxgkpCancelQueuedPresents(&Adapter, &Device, NULL);
    CheckIdle();

    Begin("path lost");
    Flip(1);
    Change(NewVidPn(1));
    ExpectOccluded();
    Case = "flip to a source without a path";
    Repaints = 0;
    HOST_CHECK_MSG(Send(NewEntry(1)) == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s is accepted", Case);
    HostRunWorkItems();
    HOST_CHECK_MSG(Repaints == 0, "%s: its program knows, but the desktop is asked for a new frame", Case);
    CheckIdle();

    Begin("all paths gone");
    Flip(0);
    Change(NewVidPn(0));
    ExpectOccluded();

    Begin("path lost and back");
    Flip(1);
    Change(NewVidPn(1));
    Change(NewVidPn(3));
    ExpectOccluded();

    Begin("a new flip behind an old one");
    Flip(1);
    v = NewVidPn(3);
    v->Paths[1].ContentTransformation.Rotation = D3DKMDT_VPPR_ROTATE180;
    Change(v);
    Last = Queue(1)->LastPresentVBlank;
    Queue(1)->VBlankCount = Last + 1;
    HOST_CHECK(Send(NewEntry(1)) == STATUS_SUCCESS);
    HostRunWorkItems();
    HOST_CHECK_MSG(Ended == 2 && Ran == 1, "%s: ended %u and ran %u, expected 2 and 1", Case, Ended, Ran);
    HOST_CHECK(Queue(1)->LastPresentVBlank == Last + 1);
    CheckIdle();

    Begin("path lost twice");
    Flip(1);
    Change(NewVidPn(1));
    Change(NewVidPn(1));
    ExpectOccluded();

    Begin("the other source lost its path");
    Flip(0);
    Change(NewVidPn(1));
    ExpectKept(0);

    Begin("nothing changed");
    Flip(1);
    Change(NULL);
    ExpectKept(1);

    Begin("another monitor");
    Flip(1);
    v = NewVidPn(2);
    v->Paths[0].VidPnTargetId = 0;
    Change(v);
    ExpectKept(1);

    Begin("another size");
    Flip(1);
    v = NewVidPn(3);
    v->SourceModeSets[1]->Modes[0].Format.Graphics.PrimSurfSize.cx = 1024;
    Change(v);
    ExpectOccluded();

    Begin("another format");
    Flip(1);
    v = NewVidPn(3);
    v->SourceModeSets[1]->Modes[0].Format.Graphics.PixelFormat = D3DDDIFMT_A2B10G10R10;
    Change(v);
    ExpectOccluded();

    Begin("another rotation");
    Flip(1);
    v = NewVidPn(3);
    v->Paths[1].ContentTransformation.Rotation = D3DKMDT_VPPR_ROTATE180;
    Change(v);
    ExpectOccluded();

    Begin("failed change");
    Flip(1);
    StartChangeAndStop(NewVidPn(3));
    NextCommitted = FALSE;
    ResumeChange();
    ExpectChanged();
    ExpectOccluded();

    Begin("flip of the shared primary");
    Entry = NewEntry(0);
    Entry.SourceIsSharedPrimary = TRUE;
    HOST_CHECK(Send(Entry) == STATUS_SUCCESS);
    Change(NULL);
    Refresh(0);
    ExpectOccluded();

    Begin("flip of the shadow");
    Entry = NewEntry(0);
    Entry.SourceIsSharedShadow = TRUE;
    HOST_CHECK(Send(Entry) == STATUS_SUCCESS);
    Change(NULL);
    Refresh(0);
    ExpectOccluded();
}

static VOID CheckCopies(VOID)
{
    DXGKRNL_PRESENT_ENTRY Entry;

    Begin("copy into a window, path lost");
    HOST_CHECK(Send(NewCopy(1, FALSE)) == STATUS_SUCCESS);
    Change(NewVidPn(1));
    ExpectRan();
    Case = "copy into a window without a path";
    Ran = Ended = 0;
    HOST_CHECK(Send(NewCopy(1, FALSE)) == STATUS_CANCELLED);
    ExpectRan();

    Begin("copy into the same shared primary");
    HOST_CHECK(Send(NewCopy(0, TRUE)) == STATUS_SUCCESS);
    Change(NULL);
    ExpectKept(0);

    Begin("copy into a replaced shared primary");
    HOST_CHECK(Send(NewCopy(0, TRUE)) == STATUS_SUCCESS);
    Adapter.SharedPrimaryAllocationHandle = (HANDLE)(PRIMARY + 1);
    Change(NULL);
    Refresh(0);
    ExpectOccluded();
    Adapter.SharedPrimaryAllocationHandle = (HANDLE)PRIMARY;

    Begin("the shared primary cannot be referenced");
    HOST_CHECK(Send(NewCopy(0, TRUE)) == STATUS_SUCCESS);
    ReferenceFails = TRUE;
    Refresh(0);
    ReferenceFails = FALSE;
    ExpectOccludedAndDrawn(0);

    Begin("the shared primary cannot be referenced after a change");
    HOST_CHECK(Send(NewCopy(0, TRUE)) == STATUS_SUCCESS);
    Change(NULL);
    ReferenceFails = TRUE;
    Refresh(0);
    ReferenceFails = FALSE;
    ExpectOccluded();

    Begin("the shared primary belongs to another source");
    HOST_CHECK(Send(NewCopy(0, TRUE)) == STATUS_SUCCESS);
    Adapter.SharedPrimaryVidPnSourceId = 1;
    Change(NULL);
    Refresh(0);
    ExpectOccluded();
    Adapter.SharedPrimaryVidPnSourceId = 0;

    Unheld = TRUE;
    Begin("copy without the shared surface");
    HOST_CHECK(Send(NewUnheldCopy(1)) == STATUS_SUCCESS);
    Change(NULL);
    ExpectWaiting(1);
    Refresh(1);
    ExpectRan();

    Begin("copy without the shared surface, path lost");
    HOST_CHECK(Send(NewUnheldCopy(1)) == STATUS_SUCCESS);
    Change(NewVidPn(1));
    ExpectRan();
    Case = "copy without the shared surface and without a path";
    Ran = Ended = 0;
    HOST_CHECK(Send(NewUnheldCopy(1)) == STATUS_CANCELLED);
    ExpectRan();

    Begin("copy without the shared surface during a change");
    Entry = NewUnheldCopy(1);
    StartChangeAndStop(NewVidPn(1));
    HOST_CHECK(Send(Entry) == STATUS_SUCCESS);
    ExpectWaiting(1);
    ResumeChange();
    ExpectChanged();
    ExpectRan();
    Unheld = FALSE;
}

static VOID LoseThePath(VOID) { Change(NewVidPn(1)); HostRunWorkItems(); }
static VOID ChangeNothing(VOID) { Change(NULL); Refresh(1); }
static VOID ReplacePrimary(VOID) { Adapter.SharedPrimaryAllocationHandle = (HANDLE)(PRIMARY + 1); Change(NULL); Refresh(1); }

static VOID RefreshAndStopInsideChange(VOID) { Refresh(1); StartChangeAndStop(NULL); }
static VOID StopTheQueues(VOID) { HOST_CHECK(DxgkPresentTryBeginStop(&Adapter)); }
static VOID RunWorker(VOID) { HostRunWorkItems(); }
static VOID EndTheChange(VOID) { ResumeChange(); ExpectChanged(); }

static VOID Fill(ULONG Count)
{
    while (Count-- != 0)
        HOST_CHECK(Send(NewEntry(1)) == STATUS_SUCCESS);
    HOST_CHECK(Waits == 0);
}

static VOID CheckWaitingPrograms(VOID)
{
    static DXGKRNL_CONTEXT Context;
    static const struct { const char *Name; ULONG Limit, Queued, NoRoom; } Reasons[] =
    {
        { "at the limit", 3, 3, 0 },
        { "at a full queue", DXGKRNL_PRESENT_QUEUE_DEPTH + 1, DXGKRNL_PRESENT_QUEUE_DEPTH, 0 },
        { "for room in the context", 3, 0, 2 },
    };
    char Name[80];
    ULONG Index;

    Context.Device = &Device;
    Context.Mms2ContextStream = (PVOID)&Work;
    for (Index = 0; Index < RTL_NUMBER_OF(Reasons); ++Index)
    {
        const ULONG Queued = Reasons[Index].Queued;
        const ULONG Left = Queued != 0 ? Queued - 1 : 0;
        DXGKRNL_PRESENT_ENTRY Entry;
        NTSTATUS Status;

        DxgkDevicePresentLimitInitialize(&Device.PresentLimit, Reasons[Index].Limit);

        snprintf(Name, sizeof(Name), "path lost while a program waits %s", Reasons[Index].Name);
        Begin(Name);
        Fill(Queued);
        Entry = NewEntry(1);
        Entry.Context = Reasons[Index].NoRoom ? &Context : NULL;
        NoRoom = Reasons[Index].NoRoom;
        WhileWaiting = LoseThePath;
        HOST_CHECK_MSG(Send(Entry) == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: its flip is accepted", Case);
        HOST_CHECK_MSG(Waits != 0 && WhileWaiting == NULL, "%s: it does not wait", Case);
        HostRunWorkItems();
        HOST_CHECK_MSG(Ended == Queued && Ran == 0, "%s: ended %u and ran %u", Case, Ended, Ran);
        CheckIdle();

        snprintf(Name, sizeof(Name), "change of nothing while a program waits %s", Reasons[Index].Name);
        Begin(Name);
        Fill(Queued);
        Entry = NewEntry(1);
        Entry.Context = Reasons[Index].NoRoom ? &Context : NULL;
        NoRoom = Reasons[Index].NoRoom;
        WhileWaiting = ChangeNothing;
        HOST_CHECK_MSG(Send(Entry) == STATUS_SUCCESS, "%s: its flip is refused", Case);
        while (Queue(1)->Count != 0 && Ran <= Queued)
            Refresh(1);
        HOST_CHECK_MSG(Ran == Queued + 1 && Ended == Ran, "%s: ran %u and ended %u", Case, Ran, Ended);
        HOST_CHECK(Repaints == 0);
        CheckIdle();

        snprintf(Name, sizeof(Name), "adapter stops during a change that a program waits for %s", Reasons[Index].Name);
        Begin(Name);
        Fill(Queued);
        Entry = NewEntry(1);
        Entry.Context = Reasons[Index].NoRoom ? &Context : NULL;
        NoRoom = Reasons[Index].NoRoom;
        WhileWaiting = RefreshAndStopInsideChange;
        WhileBlocked = StopTheQueues;
        Status = Send(Entry);
        HOST_CHECK_MSG(WhileBlocked == NULL, "%s: it does not wait for the change", Case);
        HOST_CHECK_MSG(Status == STATUS_DELETE_PENDING, "%s: its flip ends with 0x%08X", Case, Status);
        HOST_CHECK_MSG(ChangeRuns, "%s: it waited for the end of the change", Case);
        HOST_CHECK_MSG(Adapter.PresentQueueActiveCalls == 0, "%s: the stop waits for it", Case);
        HOST_CHECK_MSG(Buffer.ReferenceCount == (LONG)Left, "%s: the buffer has %d references", Case, Buffer.ReferenceCount);
        HOST_CHECK_MSG(DxgkPresentLimitCoreGetReserved(DxgkDevicePresentLimitForSource(&Device.PresentLimit, 1)) == (LONG)Left,
                       "%s: it still counts", Case);
        HOST_CHECK(Queue(1)->Count == Left && Ran == Queued - Left && Ended == Ran);
        if (ChangeRuns)
            EndTheChange();
        HOST_CHECK(DxgkpCancelQueuedPresents(&Adapter, &Device, NULL) == Left);
        DxgkPresentResume(&Adapter);
        HostRunWorkItems();
        CheckIdle();

        snprintf(Name, sizeof(Name), "change ends while a program waits for it %s", Reasons[Index].Name);
        Begin(Name);
        Fill(Queued);
        Entry = NewEntry(1);
        Entry.Context = Reasons[Index].NoRoom ? &Context : NULL;
        NoRoom = Reasons[Index].NoRoom;
        WhileWaiting = RefreshAndStopInsideChange;
        WhileBlocked = EndTheChange;
        Status = Send(Entry);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: its flip ends with 0x%08X", Case, Status);
        HOST_CHECK(WhileBlocked == NULL && !ChangeRuns);
        while (Queue(1)->Count != 0 && Ran <= Queued)
            Refresh(1);
        HOST_CHECK_MSG(Ran == Queued + 1 && Ended == Ran && Repaints == 0, "%s: ran %u and ended %u", Case, Ran, Ended);
        CheckIdle();

        snprintf(Name, sizeof(Name), "shared primary replaced while a program waits %s", Reasons[Index].Name);
        Begin(Name);
        Fill(Queued);
        Entry = NewCopy(1, TRUE);
        Entry.Context = Reasons[Index].NoRoom ? &Context : NULL;
        NoRoom = Reasons[Index].NoRoom;
        WhileWaiting = ReplacePrimary;
        HOST_CHECK_MSG(Send(Entry) == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: its copy is accepted", Case);
        Adapter.SharedPrimaryAllocationHandle = (HANDLE)PRIMARY;
        while (Queue(1)->Count != 0 && Ran <= Queued)
            Refresh(1);
        HOST_CHECK_MSG(Ran == Queued && Ended == Queued, "%s: ran %u and ended %u", Case, Ran, Ended);
        CheckIdle();
    }
    DxgkDevicePresentLimitInitialize(&Device.PresentLimit, 3);
}

static VOID FlipAndLoseThePath(VOID)
{
    HOST_CHECK(Send(NewEntry(0)) == STATUS_SUCCESS);
    Change(NewVidPn(2));
}

static VOID CheckWorker(VOID)
{
    PDXGKP_VIDPN v;

    Begin("flip occluded for another reason");
    Flip(1);
    RunIsOccluded = TRUE;
    Refresh(1);
    RunIsOccluded = FALSE;
    HOST_CHECK_MSG(Ended == 1 && Ran == 1 && EndStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: ran %u and ended %u times", Case, Ran, Ended);
    HOST_CHECK_MSG(Repaints == 0, "%s: the desktop is asked for a new frame", Case);
    CheckIdle();

    Begin("a change as the worker ends");
    Flip(0);
    v = NewVidPn(3);
    v->Paths[0].ContentTransformation.Rotation = D3DKMDT_VPPR_ROTATE180;
    WhileRepainting = FlipAndLoseThePath;
    Change(v);
    HostRunWorkItems();
    HOST_CHECK(WhileRepainting == NULL);
    HOST_CHECK_MSG(Ended == 2 && Ran == 0 && Repaints == 2, "%s: ended %u, ran %u, %u new frames", Case, Ended, Ran, Repaints);
    CheckIdle();

    Begin("change while submissions are closed");
    Flip(1);
    DxgkAcquireLevel3Transition(&Adapter);
    InterlockedExchange(&Adapter.SubmitDmaStopping, 1);
    Change(NewVidPn(1));
    ExpectWaiting(1);
    DxgkAcquireLevel3Transition(&Adapter);
    DxgkReleaseLevel3Transition(&Adapter);
    ExpectWaiting(1);
    InterlockedExchange(&Adapter.SubmitDmaStopping, 0);
    DxgkReleaseLevel3Transition(&Adapter);
    ExpectOccluded();

    Begin("submissions stay closed");
    Flip(1);
    DxgkAcquireLevel3Transition(&Adapter);
    InterlockedExchange(&Adapter.SubmitDmaStopping, 1);
    Change(NewVidPn(1));
    HostRunWorkItems();
    DxgkReleaseLevel3Transition(&Adapter);
    HOST_CHECK_MSG(Queue(1)->VSyncWorkQueued == 0, "%s: the worker starts for nothing", Case);
    ExpectWaiting(1);
    InterlockedExchange(&Adapter.SubmitDmaStopping, 0);
    DxgkpCancelQueuedPresents(&Adapter, &Device, NULL);
    CheckIdle();
}

static VOID CheckOtherAdapter(VOID)
{
    static DXGKP_COMPOSITOR_SOURCE_OWNER Compositor;
    BOOLEAN Handled;
    DXGKRNL_PRESENT_ENTRY Entry;

    DxgkpEnsureSourceOwnerMutex();
    Compositor.AdapterLuid = Adapter.AdapterLuid;
    Compositor.Process = Device.OwnerProcess = PsGetCurrentProcess();
    Compositor.Window = 7;
    Compositor.SourceId = 1;
    Compositor.Generation = 1;
    InsertTailList(&g_CompositorSourceOwnerList, &Compositor.Entry);

    Begin("frame of another adapter, path lost");
    Device.Adapter = &Renderer;
    Entry = NewEntry(1);
    DxgkpReleaseSharedSurfaceSnapshot(&Entry.SharedSurface);
    HOST_CHECK(DxgkpAcquireSharedSurfaceSnapshot(&Renderer, &Entry.SharedSurface) == STATUS_SUCCESS);
    Entry.Window = Compositor.Window;
    Adapter.VsyncInterruptEnabled = TRUE;
    HOST_CHECK(DxgkpPresentCrossAdapterCompositor(&Renderer, &Device, &Entry, &Handled) == STATUS_SUCCESS);
    HOST_CHECK(Handled && Queue(1)->Count == 1);
    HOST_CHECK_MSG(IdleWaits == 1, "%s: the renderer is not waited for", Case);
    Resolved = 0;
    Change(NewVidPn(1));
    HostRunWorkItems();
    HOST_CHECK_MSG(Resolved == 1, "%s: the frame waits for a refresh that does not come", Case);
    HOST_CHECK_MSG(DxgkPresentLimitCoreGetReserved(&Queue(1)->CrossAdapterLimit) == 0, "%s: the frame keeps its slot", Case);
    DxgkpCancelQueuedPresents(&Adapter, &Device, NULL);
    CheckIdle();
    Adapter.VsyncInterruptEnabled = FALSE;
    RemoveEntryList(&Compositor.Entry);
    Device.Adapter = &Adapter;
}

static VOID CheckRunningChange(VOID)
{
    DXGKRNL_PRESENT_ENTRY Entry;

    Begin("flip without VSync as a change starts");
    Entry = NewEntry(1);
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_IMMEDIATE;
    StartChange(NULL);
    HOST_CHECK_MSG(ChangeRuns, "%s: the change does not wait for a flip on its way into the queue", Case);
    HOST_CHECK_MSG(Send(Entry) == STATUS_SUCCESS, "%s: the flip is refused", Case);
    ExpectWaiting(1);
    if (ChangeRuns)
        ResumeChange();
    ExpectChanged();
    ExpectRan();

    Begin("refresh during a change");
    Flip(1);
    StartChangeAndStop(NULL);
    Refresh(1);
    ExpectWaiting(1);
    if (ChangeRuns)
        ResumeChange();
    ExpectChanged();
    ExpectRan();
}

static VOID TurnTheScreen(VOID)
{
    PDXGKP_VIDPN v = NewVidPn(3);

    v->Paths[1].ContentTransformation.Rotation = D3DKMDT_VPPR_ROTATE180;
    Change(v);
}

static VOID CheckForeignFlip(VOID)
{
    DXGKRNL_PRESENT_ENTRY Entry;

    Begin("another program's call drops an accepted flip");
    Flip(1);
    TurnTheScreen();
    HOST_CHECK(Queue(1)->Count == 1 && Ended == 0);
    Entry = NewEntry(1);
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_IMMEDIATE;
    HOST_CHECK_MSG(Send(Entry) == STATUS_CANCELLED, "%s: the program does not get the result of its own flip", Case);
    HOST_CHECK_MSG(Ended == 2 && Ran == 1 && EndStatus == STATUS_CANCELLED, "%s: ended %u and ran %u", Case, Ended, Ran);
    HOST_CHECK_MSG(Repaints == 0, "%s: the program's call itself asks for a new frame", Case);
    HostRunWorkItems();
    HOST_CHECK_MSG(Repaints == 1, "%s: the desktop is asked for %u new frames, expected 1", Case, Repaints);
    CheckIdle();

    Begin("the worker ends after another program's call dropped a flip");
    Flip(1);
    TurnTheScreen();
    Entry = NewEntry(1);
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_IMMEDIATE;
    AfterDrop = RunWorker;
    HOST_CHECK_MSG(Send(Entry) == STATUS_SUCCESS, "%s: the new flip is refused", Case);
    HOST_CHECK_MSG(AfterDrop == NULL && Ended == 2 && Ran == 1, "%s: ended %u and ran %u", Case, Ended, Ran);
    HOST_CHECK(Repaints == 0);
    HostRunWorkItems();
    HOST_CHECK_MSG(Repaints == 1, "%s: the desktop is asked for %u new frames, expected 1", Case, Repaints);
    CheckIdle();

    Begin("a program's call drops its own flip");
    Entry = NewEntry(1);
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_IMMEDIATE;
    OnceQueued = TurnTheScreen;
    HOST_CHECK_MSG(Send(Entry) == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: its flip is accepted", Case);
    HOST_CHECK(OnceQueued == NULL);
    ExpectOccludedAndDrawn(0);
}

static DXGKRNL_PRESENT_ENTRY FromOther(DXGKRNL_PRESENT_ENTRY Entry)
{
    --Buffer.ReferenceCount;
    ++OtherBuffer.ReferenceCount;
    Entry.SourceAllocation = &OtherBuffer;
    Entry.Device = &OtherDevice;
    return Entry;
}

static DXGKRNL_PRESENT_ENTRY WithoutVSync(DXGKRNL_PRESENT_ENTRY Entry)
{
    Entry.FlipInterval = D3DDDI_FLIPINTERVAL_IMMEDIATE;
    return Entry;
}

static VOID CountRefresh(VOID)
{
    KIRQL Irql;

    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    DxgkpNotifyVSync(&Adapter, 1);
    KeLowerIrql(Irql);
}

static VOID ReplaceOwnFlip(VOID)
{
    Refresh(1);
    Refresh(1);
    HOST_CHECK(Send(FromOther(NewEntry(1))) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Ended == 1 && Queue(1)->Count == 1, "%s: ended %u, %u in the queue", Case, Ended, Queue(1)->Count);
    CountRefresh();
}

static VOID ReplaceOwnFlipAndLoseThePath(VOID)
{
    Refresh(1);
    Refresh(1);
    HOST_CHECK(Send(FromOther(NewEntry(1))) == STATUS_SUCCESS);
    HOST_CHECK(Send(FromOther(NewEntry(1))) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Ended == 1 && Queue(1)->Count == 2, "%s: ended %u, %u in the queue", Case, Ended, Queue(1)->Count);
    Change(NewVidPn(1));
}

static VOID ExpectBoth(NTSTATUS Status, NTSTATUS OtherStatus, ULONG Frames)
{
    HOST_CHECK_MSG(Ended == 1 && EndStatus == Status, "%s: ended %u times, 0x%08X, expected 0x%08X", Case, Ended, EndStatus, Status);
    HOST_CHECK_MSG(OtherEnded == 1 && OtherEndStatus == OtherStatus, "%s: the other program's present ended %u times, 0x%08X, expected 0x%08X",
                   Case, OtherEnded, OtherEndStatus, OtherStatus);
    HostRunWorkItems();
    HOST_CHECK_MSG(Ended == 1 && OtherEnded == 1, "%s: a present ends twice", Case);
    HOST_CHECK_MSG(Repaints == Frames, "%s: the desktop is asked for %u new frames, expected %u", Case, Repaints, Frames);
    CheckIdle();
}

static VOID CheckOwnResult(VOID)
{
    DXGKRNL_PRESENT_ENTRY Entry;
    NTSTATUS Status;

    Unheld = TRUE;
    Begin("flip behind another program's copy, path lost");
    HOST_CHECK(Send(FromOther(NewUnheldCopy(1))) == STATUS_SUCCESS);
    Change(NewVidPn(1));
    HOST_CHECK(Queue(1)->Count == 1 && OtherEnded == 0);
    Status = Send(NewEntry(1));
    HOST_CHECK_MSG(Status == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: the flip returns 0x%08X", Case, Status);
    ExpectBoth(STATUS_GRAPHICS_PRESENT_OCCLUDED, STATUS_INVALID_DEVICE_STATE, 0);

    Begin("flip after the worker ran another program's copy, path lost");
    HOST_CHECK(Send(FromOther(NewUnheldCopy(1))) == STATUS_SUCCESS);
    Change(NewVidPn(1));
    HostRunWorkItems();
    HOST_CHECK(Queue(1)->Count == 0 && OtherEnded == 1);
    Status = Send(NewEntry(1));
    HOST_CHECK_MSG(Status == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: the flip returns 0x%08X", Case, Status);
    ExpectBoth(STATUS_GRAPHICS_PRESENT_OCCLUDED, STATUS_INVALID_DEVICE_STATE, 0);

    Begin("copy behind another program's flip, path lost");
    HOST_CHECK(Send(FromOther(NewEntry(1))) == STATUS_SUCCESS);
    Change(NewVidPn(1));
    HOST_CHECK(Queue(1)->Count == 1 && OtherEnded == 0);
    Status = Send(NewUnheldCopy(1));
    HOST_CHECK_MSG(Status == STATUS_CANCELLED, "%s: the copy returns 0x%08X", Case, Status);
    ExpectBoth(STATUS_CANCELLED, STATUS_GRAPHICS_PRESENT_OCCLUDED, 1);

    OtherResult = STATUS_DELETE_PENDING;
    Begin("the worker goes on after another program's copy, path lost");
    HOST_CHECK(Send(FromOther(NewUnheldCopy(1))) == STATUS_SUCCESS);
    HOST_CHECK(Send(NewUnheldCopy(1)) == STATUS_SUCCESS);
    Change(NewVidPn(1));
    HOST_CHECK(Queue(1)->Count == 2 && Ended == 0 && OtherEnded == 0);
    HostRunWorkItems();
    ExpectBoth(STATUS_CANCELLED, STATUS_DELETE_PENDING, 0);
    OtherResult = STATUS_INVALID_DEVICE_STATE;
    Unheld = FALSE;

    Begin("flip without VSync behind another program's flip");
    HOST_CHECK(Send(FromOther(NewEntry(1))) == STATUS_SUCCESS);
    CountRefresh();
    Status = Send(WithoutVSync(NewEntry(1)));
    HOST_CHECK_MSG(Status == STATUS_CANCELLED, "%s: the flip returns 0x%08X", Case, Status);
    ExpectBoth(STATUS_CANCELLED, STATUS_INVALID_DEVICE_STATE, 0);

    Begin("flip without VSync behind another program's flip that waits for its refresh");
    HOST_CHECK(Send(FromOther(NewEntry(1))) == STATUS_SUCCESS);
    Status = Send(WithoutVSync(NewEntry(1)));
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the flip returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(Queue(1)->Count == 2 && Ended == 0 && OtherEnded == 0, "%s: %u in the queue", Case, Queue(1)->Count);
    Refresh(1);
    ExpectBoth(STATUS_CANCELLED, STATUS_INVALID_DEVICE_STATE, 0);

    Begin("another program's newer flip runs in the call");
    Entry = WithoutVSync(NewEntry(1));
    OnceQueued = ReplaceOwnFlip;
    Status = Send(Entry);
    HOST_CHECK(OnceQueued == NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the flip returns 0x%08X", Case, Status);
    ExpectBoth(STATUS_CANCELLED, STATUS_INVALID_DEVICE_STATE, 0);

    Begin("another program's newer flips are left to the worker");
    Entry = WithoutVSync(NewEntry(1));
    OnceQueued = ReplaceOwnFlipAndLoseThePath;
    Status = Send(Entry);
    HOST_CHECK(OnceQueued == NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the flip returns 0x%08X", Case, Status);
    HOST_CHECK_MSG(Queue(1)->Count == 1 && OtherEnded == 1, "%s: the call goes on to %u newer flips", Case, OtherEnded);
    HostRunWorkItems();
    HOST_CHECK_MSG(OtherEnded == 2 && OtherEndStatus == STATUS_GRAPHICS_PRESENT_OCCLUDED, "%s: ended %u times, 0x%08X", Case, OtherEnded, OtherEndStatus);
    HOST_CHECK_MSG(Ended == 1 && EndStatus == STATUS_CANCELLED, "%s: the own flip ended %u times, 0x%08X", Case, Ended, EndStatus);
    HOST_CHECK_MSG(Repaints == 1, "%s: the desktop is asked for %u new frames, expected 1", Case, Repaints);
    CheckIdle();

    Begin("the queues stop with the flip accepted");
    Entry = WithoutVSync(NewEntry(1));
    OnceQueued = StopTheQueues;
    Status = Send(Entry);
    HOST_CHECK(OnceQueued == NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the flip returns 0x%08X", Case, Status);
    ExpectWaiting(1);
    DxgkPresentResume(&Adapter);
    Refresh(1);
    ExpectRan();
}

static VOID ResumeQueues(VOID) { DxgkPresentResume(&Adapter); }

static VOID CloseSubmissions(VOID) { InterlockedExchange(&Adapter.SubmitDmaStopping, 1); }

static VOID CancelStopped(VOID) { DxgkPresentCancelAllStopped(&Adapter); DxgkPresentResume(&Adapter); }

static VOID OpenSubmissions(VOID)
{
    DxgkAcquireLevel3Transition(&Adapter);
    InterlockedExchange(&Adapter.SubmitDmaStopping, 0);
    DxgkReleaseLevel3Transition(&Adapter);
}

static VOID LoseBothDevices(VOID)
{
    InterlockedExchange(&Device.ExecutionState, D3DKMT_DEVICEEXECUTION_RESET);
    InterlockedExchange(&OtherDevice.ExecutionState, D3DKMT_DEVICEEXECUTION_RESET);
    DxgkPresentResume(&Adapter);
}

static VOID CancelBothDevices(VOID)
{
    DxgkPresentResume(&Adapter);
    HOST_CHECK(DxgkpCancelQueuedPresents(&Adapter, &Device, NULL) == 1);
    HOST_CHECK(DxgkpCancelQueuedPresents(&Adapter, &OtherDevice, NULL) == 1);
}

static VOID CheckAcceptedEnds(VOID)
{
    static const struct { PCSTR Name; VOID (*Stop)(VOID); VOID (*Leave)(VOID); ULONG Runs; } Ways[] =
    {
        { "accepted flips, the adapter resumes", StopTheQueues, ResumeQueues, 1 },
        { "accepted flips, the adapter powers down", StopTheQueues, CancelStopped, 0 },
        { "accepted flips, a transition ends", CloseSubmissions, OpenSubmissions, 1 },
        { "accepted flips, both devices are lost", StopTheQueues, LoseBothDevices, 1 },
        { "accepted flips, both devices are destroyed", StopTheQueues, CancelBothDevices, 0 },
    };
    DXGKRNL_PRESENT_ENTRY Entry;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Ways); ++Index)
    {
        Begin(Ways[Index].Name);
        HOST_CHECK(Send(FromOther(NewEntry(1))) == STATUS_SUCCESS);
        Change(NewVidPn(1));
        Entry = NewEntry(1);
        OnceQueued = Ways[Index].Stop;
        Status = Send(Entry);
        HOST_CHECK_MSG(OnceQueued == NULL && Status == STATUS_SUCCESS, "%s: the flip returns 0x%08X", Case, Status);
        HostRunWorkItems();
        HOST_CHECK_MSG(Queue(1)->Count == 2 && Released == 0 && OtherReleased == 0, "%s: a present ends during the stop", Case);
        Ways[Index].Leave();
        HostRunWorkItems();
        HOST_CHECK_MSG(Released == 1 && Ended == Ways[Index].Runs, "%s: the flip is released %u and ended %u times", Case, Released, Ended);
        HOST_CHECK_MSG(OtherReleased == 1 && OtherEnded == Ways[Index].Runs, "%s: the other flip is released %u and ended %u times", Case, OtherReleased, OtherEnded);
        CheckIdle();
        Device.ExecutionState = OtherDevice.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    }
}

static VOID CheckTeardown(VOID)
{
    Begin("device destroyed");
    Flip(1);
    Flip(0);
    HOST_CHECK(DxgkpCancelQueuedPresents(&Adapter, &Device, NULL) == 2);
    CheckIdle();
    Change(NewVidPn(1));
    HostRunWorkItems();
    CheckIdle();

    Begin("change while the queues are stopped");
    Flip(1);
    HOST_CHECK(DxgkPresentTryBeginStop(&Adapter));
    Change(NewVidPn(1));
    ExpectWaiting(1);
    DxgkPresentResume(&Adapter);
    ExpectOccluded();
}

static VOID CheckSubmittedFlips(VOID)
{
    PDXGKP_VIDPN v;
    ULONG Changed;

    for (Changed = 0; Changed < 4; ++Changed)
    {
        const ULONG64 Programmed = Changed < 2 ? 7 : 0;

        Begin(Changed & 1 ? "submitted flip, another size" : "submitted flip, path lost");
        Queue(0)->DmaFlipActive = Queue(1)->DmaFlipActive = TRUE;
        Queue(0)->FlipPresentId = Queue(1)->FlipPresentId = 7;
        Queue(0)->ProgrammedPresentId = Queue(1)->ProgrammedPresentId = Programmed;
        v = NewVidPn(Changed & 1 ? 3 : 1);
        v->SourceModeSets[1]->Modes[0].Format.Graphics.PrimSurfSize.cx = 1024;
        Change(v);
        HOST_CHECK_MSG(!Queue(1)->DmaFlipActive && !Queue(1)->FlipPresentId && !Queue(1)->ProgrammedPresentId, "%s: the old flip is still expected", Case);
        HOST_CHECK_MSG(Queue(0)->DmaFlipActive && Queue(0)->FlipPresentId == 7 && Queue(0)->ProgrammedPresentId == Programmed,
                       "%s: the flip of the unchanged source is forgotten", Case);
        Queue(0)->DmaFlipActive = FALSE;
        Queue(0)->FlipPresentId = Queue(0)->ProgrammedPresentId = 0;
        HostRunWorkItems();
        CheckIdle();
    }
}

NTSTATUS DxgkVidPnAcquireScanoutLease(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, ULONG_PTR Window,
                                      ULONG64 Generation, const DXGKRNL_PRESENT_ENTRY *Frame, PBOOLEAN Program)
{
    *Program = TRUE;
    return STATUS_SUCCESS;
}
VOID DxgkVidPnReleaseScanoutLease(VOID) { }

NTSTATUS DxgkVidMmEnsureAllocationApertureMapped(PDXGKVMM_ALLOCATION Allocation) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmAcquireSubmissionResidencyPinEx(PDXGKVMM_ALLOCATION Allocation, PDXGKRNL_ADAPTER a, DXGK_ALLOCATIONLIST *Entry, BOOLEAN Reader) { return STATUS_SUCCESS; }
VOID DxgkVidMmReleaseSubmissionResidencyPin(PDXGKVMM_ALLOCATION Allocation) { }

static PVOID OrderedFlip;
static PDXGK_CONTEXT_ORDER_COMPLETION_ROUTINE RunOrdered;
static PDXGK_CONTEXT_ORDER_COMPLETION_RELEASE_ROUTINE ReleaseOrdered;

NTSTATUS DxgkContextOrderAdmitCompletion(PDXGKRNL_CONTEXT Context, PVOID CallbackContext, PDXGK_CONTEXT_ORDER_COMPLETION_ROUTINE Run,
                                         PDXGK_CONTEXT_ORDER_COMPLETION_RELEASE_ROUTINE Release)
{
    HOST_CHECK(OrderedFlip == NULL);
    OrderedFlip = CallbackContext;
    RunOrdered = Run;
    ReleaseOrdered = Release;
    return STATUS_SUCCESS;
}

static VOID EndOrderedWork(VOID)
{
    NTSTATUS Status;

    HOST_CHECK(OrderedFlip != NULL);
    if (OrderedFlip == NULL)
        return;
    Status = RunOrdered(OrderedFlip);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HostRunWorkItems();
    HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 0, "%s: a finished flip holds the shared surface", Case);
    ReleaseOrdered(OrderedFlip, Status);
    OrderedFlip = NULL;
}
static VOID LoseThePathAndEndOrderedWork(VOID)
{
    HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 0, "%s: it holds the shared surface while it waits", Case);
    if (Adapter.SharedSurfaceRundown.Count == 0)
        Change(NewVidPn(1));
    EndOrderedWork();
}

static VOID CheckOrderedFlip(VOID)
{
    static DXGKRNL_CONTEXT Context;
    DXGKRNL_PRESENT_ENTRY Entry;
    ULONG Kind;

    Context.Device = &Device;
    Context.hMiniportContext = &Context;
    Context.Mms2ContextStream = (PVOID)&Work;
    Buffer.MiniportHandle = &Buffer;
    Buffer.PrimaryVidPnSourceId = 1;
    Adapter.FlipCaps.FlipOnVSyncMmIo = 1;
    for (Kind = 0; Kind < 4; ++Kind)
    {
        static const char *const Names[] = { "ordered flip", "ordered flip, change of nothing", "ordered flip, path lost", "ordered flip that a program waits for, path lost" };
        const BOOLEAN Refused = Kind >= 2;
        NTSTATUS Status;

        Begin(Names[Kind]);
        Entry = NewEntry(1);
        Entry.Context = &Context;
        Entry.SourceOpenBindingReference = &Buffer;
        Entry.SourceOpenBindingHandle = &Buffer;
        Entry.FlipRevision = Kind == 3;
        if (Kind == 3)
            WhileOrdered = LoseThePathAndEndOrderedWork;
        Status = Send(Entry);
        HOST_CHECK_MSG(Status == (Kind == 3 ? STATUS_GRAPHICS_PRESENT_OCCLUDED : STATUS_SUCCESS), "%s: ends with 0x%08X", Case, Status);
        HOST_CHECK(WhileOrdered == NULL);
        if (Kind < 3)
        {
            HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 0, "%s: it holds the shared surface while it waits", Case);
            HOST_CHECK(OrderedFlip != NULL && Ended == 0 && Buffer.ReferenceCount != 0);
            if (Kind == 2)
                LoseThePathAndEndOrderedWork();
            else
            {
                if (Kind == 1 && Adapter.SharedSurfaceRundown.Count == 0)
                    Change(NULL);
                EndOrderedWork();
            }
        }
        HOST_CHECK_MSG(Ended == 1 && EndStatus == (Refused ? STATUS_GRAPHICS_PRESENT_OCCLUDED : STATUS_NOT_SUPPORTED), "%s: ended %u times, 0x%08X", Case,
                       Ended, EndStatus);
        HOST_CHECK_MSG(Repaints == (Kind == 2), "%s: the desktop is asked for %u new frames", Case, Repaints);
        HostRunWorkItems();
        CheckIdle();
    }
    Adapter.FlipCaps.FlipOnVSyncMmIo = 0;
}

static VOID CheckDisplayOnly(VOID)
{
    Begin("display-only adapter");
    Miniport.IsDisplayOnlyDriver = TRUE;
    Change(NewVidPn(2));
    Flip(0);
    Change(NULL);
    ExpectWaiting(0);
    DxgkpCancelQueuedPresents(&Adapter, &Device, NULL);
    CheckIdle();
    Miniport.IsDisplayOnlyDriver = FALSE;
}

int main(void)
{
    InitializeListHead(&Adapter.ChildListHead);
    Adapter.MiniportContext = &Miniport;
    Adapter.NumberOfVideoPresentSources = SOURCES;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.SharedPrimaryAllocationHandle = (HANDLE)PRIMARY;
    Adapter.SharedShadowAllocationHandle = (HANDLE)SHADOW;
    KeInitializeMutex(&Renderer.SharedPrimaryMutex, 0);
    KeInitializeMutex(&Adapter.VidPnMutex, 0);
    KeInitializeMutex(&Adapter.Level3TransitionMutex, 0);
    KeInitializeMutex(&Adapter.VsyncControlMutex, 0);
    KeInitializeMutex(&Adapter.PresentLifecycleMutex, 0);
    KeInitializeMutex(&Adapter.SharedPrimaryMutex, 0);
    KeInitializeEvent(&Adapter.PresentQueueCallsDrainedEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Adapter.PresentStopEvent, NotificationEvent, FALSE);
    Miniport.InitData.s.DxgkDdiPresent = DriverPresent;
    Device.Adapter = OtherDevice.Adapter = Buffer.Adapter = OtherBuffer.Adapter = Primaries[0].Adapter = Primaries[1].Adapter = Shadow.Adapter = &Adapter;
    Device.ExecutionState = OtherDevice.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    DxgkDevicePresentLimitInitialize(&Device.PresentLimit, 3);
    DxgkDevicePresentLimitInitialize(&OtherDevice.PresentLimit, 3);
    ExInitializeRundownProtection(&Bridge.Rundown);
    ExInitializeRundownProtection(&Session.Rundown);
    InsertTailList(&g_DisplayWin32kSessions, &Session.Entry);
    Session.Process = PsGetCurrentProcess();
    Session.Generation = Bridge.Win32kGeneration = 1;
    Bridge.Win32kCallout = Win32kCallout;
    Adapter.DisplayBridge = &Bridge;
    HOST_CHECK(DxgkPresentInit(&Adapter) == STATUS_SUCCESS);

    CheckFlips();
    CheckCopies();
    CheckOtherAdapter();
    CheckWaitingPrograms();
    CheckWorker();
    CheckRunningChange();
    CheckForeignFlip();
    CheckOwnResult();
    CheckAcceptedEnds();
    CheckTeardown();
    CheckSubmittedFlips();
    CheckOrderedFlip();
    CheckDisplayOnly();

    DxgkVidPnDestroy((D3DKMDT_HVIDPN)Adapter.VidPn);
    ExFreePoolWithTag(Adapter.PresentQueues, TAG_DXGK_PRESENT);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%u allocations, %u frees", HostPoolAllocations, HostPoolFrees);
    return HOST_CHECK_DONE();
}
