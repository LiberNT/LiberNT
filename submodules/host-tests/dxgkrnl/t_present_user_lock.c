/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A present never asks win32k about its window while a change of the screens would wait for that present
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"
#include <hostrt.h>

#include "drivers/directx/dxgkrnl/vidpn.c"
#include "drivers/directx/dxgkrnl/display.c"
#include "drivers/directx/dxgkrnl/display_core.c"
static VOID CountDesktopFrame(PDXGKRNL_ADAPTER Adapter);
#define DxgkDisplayRequestDesktopFrame CountDesktopFrame
#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/present.c"
#include "drivers/directx/dxgkrnl/present_queue_core.c"
#include "drivers/directx/dxgkrnl/dma.c"

#define SOURCE 0x1000
#define DESTINATION 0x2000
#define SHARE 0x3000
#define PRIMARY 0x5000
#define NEW_PRIMARY 0x6000
#define SHADOW 0x7000
#define NEW_SHADOW 0x8000
#define WINDOW ((HWND)(ULONG_PTR)0x4000)
#define UPDATE 5
#define REFUSED STATUS_ACCESS_DENIED

typedef enum _WIN32K_CALL
{
    CallQueryState,
    CallQueryClient,
    CallIssue,
    CallAdmit,
    CallCancel,
    CallCount
} WIN32K_CALL;

static const PCSTR CallNames[CallCount] = { "the window state", "the window client", "the window target", "the admission", "the cancel" };

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKVMM_ALLOCATION Source, Destination, Primary, NewPrimary, Shadow, NewShadow;
static DXGKVMM_RESOURCE Resource;
static ULONG Calls[CallCount];
static ULONG Changes;
static ULONG WithdrawnPresents, NewPrimaryReads, DesktopFrames;
static LONG SharedReferences;
static LONG DeviceReferences;
static BOOLEAN ReplacePrimary;
static NTSTATUS StateResult, IssueResult, AdmitResult, ClientResult;
static PCSTR Case;

DPT_BANK g_DxgPresentTrace;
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
    return STATUS_SUCCESS;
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
    HOST_CHECK(Ref->Count == 0);
    Ref->Count = 1;
}

static VOID Win32kCall(WIN32K_CALL Call)
{
    Calls[Call]++;
    HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 0,
                   "%s: win32k is called for %s while the present holds the shared surfaces: the change of the screens waits for the "
                   "present and the present for the USER lock", Case, CallNames[Call]);
    if (Adapter.SharedSurfaceRundown.Count != 0)
        return;
    KeWaitForSingleObject(&Adapter.SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    DxgkpBeginSharedSurfaceMutationLocked(&Adapter);
    if (ReplacePrimary)
    {
        Adapter.SharedPrimaryAllocationHandle = (HANDLE)(ULONG_PTR)NEW_PRIMARY;
        Adapter.SharedShadowAllocationHandle = (HANDLE)(ULONG_PTR)NEW_SHADOW;
    }
    DxgkpEndSharedSurfaceMutationLocked(&Adapter);
    KeReleaseMutex(&Adapter.SharedPrimaryMutex, FALSE);
    Changes++;
}

NTSTATUS DxgkQueryWindowPresentState(ULONG_PTR Window)
{
    HOST_CHECK(Window == (ULONG_PTR)WINDOW);
    Win32kCall(CallQueryState);
    return StateResult;
}

NTSTATUS DxgkQueryRedirectedBltClient(const DXGKRNL_REDIRECTED_BLT_PRESENT *Present, RECT *Client)
{
    HOST_CHECK(Present->GlobalShare == SHARE);
    Win32kCall(CallQueryClient);
    if (NT_SUCCESS(ClientResult))
        *Client = (RECT){ 0, 0, 16, 8 };
    return ClientResult;
}

static VOID CountDesktopFrame(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK_MSG(a == &Adapter && a->SharedSurfaceRundown.Count == 0, "%s: a frame is asked for while the surfaces are held", Case);
    HOST_CHECK_MSG(DeviceReferences == 1, "%s: a frame is asked for after the present gave back the device, which keeps the adapter", Case);
    DesktopFrames++;
}

NTSTATUS DxgkIssueWindowBltTarget(ULONG_PTR Window, PDXGKRNL_WINDOW_BLT_TARGET Target)
{
    Win32kCall(CallIssue);
    if (!NT_SUCCESS(IssueResult))
        return IssueResult;
    Target->GlobalShare = SHARE;
    Target->UpdateId = UPDATE;
    Target->ClientRect.right = 16;
    Target->ClientRect.bottom = 8;
    return STATUS_SUCCESS;
}

NTSTATUS DxgkAdmitRedirectedBltPresent(const DXGKRNL_REDIRECTED_BLT_PRESENT *Present)
{
    HOST_CHECK(Present->UpdateId == UPDATE);
    Win32kCall(CallAdmit);
    if (NT_SUCCESS(AdmitResult))
        InterlockedExchange(&Device.Destroying, 1);
    return AdmitResult;
}

VOID DxgkCancelWindowBltTarget(ULONG_PTR Window, ULONGLONG UpdateId)
{
    HOST_CHECK(UpdateId == UPDATE);
    Win32kCall(CallCancel);
}

PVOID DxgkAllocateRedirectedBltWork(VOID) { return ExAllocatePoolWithTag(NonPagedPool, 16, TAG_DXGK_PRESENT); }
VOID DxgkFreeRedirectedBltWork(PVOID Work) { ExFreePoolWithTag(Work, TAG_DXGK_PRESENT); }
static BOOLEAN IsShared(PDXGKVMM_ALLOCATION Allocation)
{
    return Allocation == &Primary || Allocation == &NewPrimary || Allocation == &Shadow || Allocation == &NewShadow;
}

VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation)
{
    if (IsShared(Allocation))
        HOST_CHECK_MSG(--SharedReferences >= 0, "%s: a shared surface is released twice", Case);
}

VOID DxgkQueueRedirectedBltPresent(PVOID Work, const DXGKRNL_REDIRECTED_BLT_PRESENT *Present, BOOLEAN Completed, const RECT *DirtyRects,
                                   UINT DirtyRectCount, PDXGKRNL_CONTEXT Context)
{
    HOST_CHECK_MSG(!Completed && Present->UpdateId == UPDATE, "%s: the wrong present is withdrawn", Case);
    WithdrawnPresents++;
    DxgkFreeRedirectedBltWork(Work);
}

VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION Allocation) { }
VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { DeviceReferences--; }
VOID DxgkDereferenceContext(PDXGKRNL_CONTEXT Context) { }
VOID DxgkDeviceWorkDestroy(PDXGKRNL_DEVICE_WORK Work) { }
ULONG DxgkReferenceStartedAdapters(PDXGKRNL_ADAPTER *Adapters, ULONG Capacity) { return 0; }

NTSTATUS DxgkVidMmReferenceAllocation(HANDLE Handle, PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d, PDXGKVMM_ALLOCATION *Allocation)
{
    switch ((ULONG_PTR)Handle)
    {
        case SOURCE: *Allocation = &Source; break;
        case DESTINATION: *Allocation = &Destination; break;
        case PRIMARY: *Allocation = &Primary; break;
        case NEW_PRIMARY: *Allocation = &NewPrimary; break;
        case SHADOW: *Allocation = &Shadow; break;
        case NEW_SHADOW: *Allocation = &NewShadow; break;
        default: *Allocation = NULL; break;
    }
    if (IsShared(*Allocation))
        SharedReferences++;
    if (*Allocation == &NewPrimary)
        NewPrimaryReads++;
    return *Allocation != NULL ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
}

NTSTATUS DxgkVidMmReferenceOpenBinding(HANDLE Handle, PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d, PHANDLE Binding, PDXGKVMM_ALLOCATION *Reference)
{
    return STATUS_NOT_FOUND;
}

PDXGKRNL_CONTEXT DxgkLookupContextByHandle(D3DKMT_HANDLE Handle, PDXGKRNL_ADAPTER *a, PDXGKRNL_DEVICE *d)
{
    return NULL;
}

NTSTATUS DxgkReferenceOwnedDeviceByHandle(D3DKMT_HANDLE Handle, PEPROCESS Process, PDXGKRNL_ADAPTER *a, PDXGKRNL_DEVICE *d)
{
    *a = &Adapter;
    *d = &Device;
    DeviceReferences++;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DriverPresent(IN_CONST_HANDLE Context, INOUT_PDXGKARG_PRESENT Args)
{
    HOST_CHECK_MSG(FALSE, "%s: the present reached the driver", Case);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DriverDescribe(IN_CONST_HANDLE Context, INOUT_PDXGKARG_DESCRIBEALLOCATION Args)
{
    Args->Width = 16;
    Args->Height = 8;
    return STATUS_SUCCESS;
}

static VOID Start(PCSTR Name)
{
    Case = Name;
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Source, sizeof(Source));
    RtlZeroMemory(&Destination, sizeof(Destination));
    RtlZeroMemory(&Resource, sizeof(Resource));
    RtlZeroMemory(Calls, sizeof(Calls));
    Changes = WithdrawnPresents = NewPrimaryReads = DesktopFrames = 0;
    ReplacePrimary = FALSE;
    SharedReferences = 0;
    DeviceReferences = 0;
    StateResult = IssueResult = STATUS_SUCCESS;
    AdmitResult = ClientResult = REFUSED;
    InitializeListHead(&Adapter.ChildListHead);
    Adapter.MiniportContext = &Miniport;
    Adapter.NumberOfVideoPresentSources = 1;
    Adapter.NodeCount = 1;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.CommittedWidth = 16;
    Adapter.CommittedHeight = 8;
    Adapter.VidPnCommitted = TRUE;
    KeInitializeMutex(&Adapter.VidPnMutex, 0);
    KeInitializeMutex(&Adapter.VsyncControlMutex, 0);
    KeInitializeMutex(&Adapter.PresentLifecycleMutex, 0);
    KeInitializeMutex(&Adapter.SharedPrimaryMutex, 0);
    KeInitializeEvent(&Adapter.PresentQueueCallsDrainedEvent, NotificationEvent, TRUE);
    Miniport.InitData.s.DxgkDdiPresent = DriverPresent;
    Miniport.InitData.s.DxgkDdiDescribeAllocation = DriverDescribe;
    KeInitializeMutex(&Device.WindowBltMutex, 0);
    Device.Adapter = &Adapter;
    Device.OwnerProcess = PsGetCurrentProcess();
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Device.WindowBltResource = 1;
    Device.WindowBltShare = SHARE;
    Device.WindowBltAllocation = DESTINATION;
    Resource.GlobalShareHandle = SHARE;
    Source.Adapter = Destination.Adapter = &Adapter;
    RtlZeroMemory(&Primary, sizeof(Primary));
    RtlZeroMemory(&NewPrimary, sizeof(NewPrimary));
    RtlZeroMemory(&Shadow, sizeof(Shadow));
    RtlZeroMemory(&NewShadow, sizeof(NewShadow));
    Primary.Adapter = NewPrimary.Adapter = Shadow.Adapter = NewShadow.Adapter = &Adapter;
    Primary.PrimaryVidPnSourceId = NewPrimary.PrimaryVidPnSourceId = D3DDDI_ID_UNINITIALIZED;
    Shadow.PrimaryVidPnSourceId = NewShadow.PrimaryVidPnSourceId = D3DDDI_ID_UNINITIALIZED;
    Source.PrimaryVidPnSourceId = Destination.PrimaryVidPnSourceId = D3DDDI_ID_UNINITIALIZED;
    Destination.Resource = &Resource;
    Destination.RedirectionSurfaceHandle = 7;
    DxgkpEnsureSourceOwnerMutex();
    InitializeListHead(&g_CompositorSourceOwnerList);
    HOST_CHECK(DxgkPresentInit(&Adapter) == STATUS_SUCCESS);
}

static VOID Finish(D3DKMT_PRESENT *Present, NTSTATUS Expected, ULONG Expect)
{
    ULONG Call, Total = 0;
    NTSTATUS Status;

    Present->hDevice = 1;
    if (Present->hSource == 0)
        Present->hSource = SOURCE;
    Present->hWindow = WINDOW;
    Present->Flags.Blt = 1;
    Status = DxgkPresent(Present, sizeof(*Present));
    HOST_CHECK_MSG(Status == Expected, "%s: 0x%08X, expected 0x%08X", Case, Status, Expected);
    for (Call = 0; Call < CallCount; Call++)
    {
        HOST_CHECK_MSG((Calls[Call] != 0) == ((Expect >> Call) & 1), "%s: win32k was called %u times for %s", Case, Calls[Call], CallNames[Call]);
        Total += Calls[Call];
    }
    HOST_CHECK_MSG(Changes == Total, "%s: %u of %u changes of the screens went through", Case, Changes, Total);
    HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 0, "%s: the shared surfaces are still held", Case);
    HOST_CHECK_MSG(SharedReferences == 0, "%s: %d references of the shared surfaces are left", Case, SharedReferences);
    HOST_CHECK_MSG(DeviceReferences == 0, "%s: %d references of the device are left", Case, DeviceReferences);
    ExFreePoolWithTag(Adapter.PresentQueues, TAG_DXGK_PRESENT);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%s: %u allocations, %u frees", Case, HostPoolAllocations, HostPoolFrees);
}

static VOID WindowPresent(PCSTR Name, NTSTATUS State, NTSTATUS Issue, NTSTATUS Expected, ULONG Expect)
{
    D3DKMT_PRESENT Present;

    Start(Name);
    StateResult = State;
    IssueResult = Issue;
    RtlZeroMemory(&Present, sizeof(Present));
    Finish(&Present, Expected, Expect);
}

static VOID AcceptedPresent(PCSTR Name, D3DKMT_HANDLE From, BOOLEAN Replace, NTSTATUS Expected)
{
    D3DKMT_PRESENT Present;

    Start(Name);
    AdmitResult = STATUS_SUCCESS;
    ReplacePrimary = Replace;
    Adapter.SharedPrimaryAllocationHandle = (HANDLE)(ULONG_PTR)PRIMARY;
    Adapter.SharedShadowAllocationHandle = (HANDLE)(ULONG_PTR)SHADOW;
    RtlZeroMemory(&Present, sizeof(Present));
    Present.hSource = From;
    Finish(&Present, Expected, 1u << CallQueryState | 1u << CallIssue | 1u << CallAdmit);
    HOST_CHECK_MSG(WithdrawnPresents == 1, "%s: withdrawn %u times", Name, WithdrawnPresents);
    HOST_CHECK_MSG((NewPrimaryReads != 0) == Replace, "%s: the present goes on with the surfaces of the old screens", Name);
    HOST_CHECK_MSG(DesktopFrames == (Expected == STATUS_GRAPHICS_PRESENT_OCCLUDED), "%s: %u desktop frames are asked for", Name, DesktopFrames);
}

static VOID ScreenPresent(PCSTR Name, D3DKMT_HANDLE To, BOOLEAN Replace)
{
    NTSTATUS Expected = Replace ? STATUS_GRAPHICS_PRESENT_OCCLUDED : STATUS_DEVICE_REMOVED;
    D3DKMT_PRESENT Present;

    Start(Name);
    ClientResult = AdmitResult = STATUS_SUCCESS;
    ReplacePrimary = Replace;
    Primary.Resource = Shadow.Resource = &Resource;
    Primary.RedirectionSurfaceHandle = Shadow.RedirectionSurfaceHandle = 7;
    Adapter.SharedPrimaryAllocationHandle = (HANDLE)(ULONG_PTR)PRIMARY;
    Adapter.SharedShadowAllocationHandle = (HANDLE)(ULONG_PTR)SHADOW;
    RtlZeroMemory(&Present, sizeof(Present));
    Present.hDestination = To;
    Present.Flags.RedirectedBlt = 1;
    Present.PresentHistoryToken.Model = D3DKMT_PM_REDIRECTED_BLT;
    Present.PresentHistoryToken.Token.Blt.hPhysicalSurface = SHARE;
    Present.PresentHistoryToken.Token.Blt.EventId = UPDATE;
    Finish(&Present, Expected, 1u << CallQueryClient | 1u << CallAdmit);
    HOST_CHECK_MSG(WithdrawnPresents == 1, "%s: withdrawn %u times", Name, WithdrawnPresents);
    HOST_CHECK_MSG(DesktopFrames == Replace, "%s: %u desktop frames are asked for", Name, DesktopFrames);
}

static VOID RedirectedPresent(PCSTR Name)
{
    D3DKMT_PRESENT Present;

    Start(Name);
    RtlZeroMemory(&Present, sizeof(Present));
    Present.hDestination = DESTINATION;
    Present.Flags.RedirectedBlt = 1;
    Present.PresentHistoryToken.Model = D3DKMT_PM_REDIRECTED_BLT;
    Present.PresentHistoryToken.Token.Blt.hPhysicalSurface = SHARE;
    Present.PresentHistoryToken.Token.Blt.EventId = UPDATE;
    Finish(&Present, REFUSED, 1u << CallQueryClient);
}

int main(void)
{
    WindowPresent("a present to a hidden window", STATUS_GRAPHICS_PRESENT_OCCLUDED, STATUS_SUCCESS, STATUS_GRAPHICS_PRESENT_OCCLUDED,
                  1u << CallQueryState);
    WindowPresent("a present to a window without a target", STATUS_SUCCESS, REFUSED, REFUSED, 1u << CallQueryState | 1u << CallIssue);
    WindowPresent("a present that is not admitted", STATUS_SUCCESS, STATUS_SUCCESS, REFUSED,
                  1u << CallQueryState | 1u << CallIssue | 1u << CallAdmit | 1u << CallCancel);
    RedirectedPresent("a present to a window surface");
    AcceptedPresent("a present during a mode change", SOURCE, FALSE, STATUS_DEVICE_REMOVED);
    AcceptedPresent("a present while the screens get new surfaces", SOURCE, TRUE, STATUS_DEVICE_REMOVED);
    AcceptedPresent("a copy from the screen", PRIMARY, FALSE, STATUS_DEVICE_REMOVED);
    AcceptedPresent("a copy from a screen that is gone", PRIMARY, TRUE, STATUS_GRAPHICS_PRESENT_OCCLUDED);
    AcceptedPresent("a copy from the shadow of the screen", SHADOW, FALSE, STATUS_DEVICE_REMOVED);
    AcceptedPresent("a copy from the shadow of a screen that is gone", SHADOW, TRUE, STATUS_GRAPHICS_PRESENT_OCCLUDED);
    ScreenPresent("a copy to the screen", PRIMARY, FALSE);
    ScreenPresent("a copy to a screen that is gone", PRIMARY, TRUE);
    ScreenPresent("a copy to the shadow of the screen", SHADOW, FALSE);
    ScreenPresent("a copy to the shadow of a screen that is gone", SHADOW, TRUE);
    return HOST_CHECK_DONE();
}
