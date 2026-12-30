/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A flip to a source other than the desktop's checks its request first and takes the mode it is scanned out at
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"
#include <hostrt.h>

#include "drivers/directx/dxgkrnl/vidpn.c"
#include "drivers/directx/dxgkrnl/display.c"
#include "drivers/directx/dxgkrnl/display_core.c"
#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/present.c"
#include "drivers/directx/dxgkrnl/present_queue_core.c"
#include "drivers/directx/dxgkrnl/dma.c"

#define SOURCES 2
#define DESKTOP_WIDTH 16
#define DESKTOP_HEIGHT 8
#define PRIMARY 0x1000
#define ADMITTED STATUS_ACCESS_DENIED

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_DEVICE Device;
static DXGKVMM_ALLOCATION Primary;
static PDXGKP_VIDPN Before, After;
static VOID (*AtTransaction)(VOID);
static BOOLEAN TransactionHeld;
static ULONG Planes, PlaneWidth, PlaneHeight, PostWidth, PostHeight;
static BOOLEAN PostComposition;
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

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a)
{
    VOID (*Hook)(VOID) = AtTransaction;

    AtTransaction = NULL;
    if (Hook != NULL)
        Hook();
    HOST_CHECK_MSG(!TransactionHeld, "%s: the transaction is taken twice", Case);
    TransactionHeld = TRUE;
    return TRUE;
}

VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a)
{
    HOST_CHECK(TransactionHeld);
    TransactionHeld = FALSE;
}

BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { return TRUE; }
NTSTATUS DxgkVidMmEnsureAllocationApertureMapped(PDXGKVMM_ALLOCATION Allocation) { return STATUS_SUCCESS; }
VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation) { }
VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE d) { }
VOID DxgkDereferenceContext(PDXGKRNL_CONTEXT Context) { }
VOID DxgkVidMmDereferenceLogicalAllocation(PDXGKVMM_ALLOCATION Allocation) { }
NTSTATUS DxgkVidMmDestroyPresentBinding(PDXGKRNL_DEVICE d, PDXGKVMM_ALLOCATION Allocation) { return STATUS_SUCCESS; }
VOID DxgkDeviceWorkDestroy(PDXGKRNL_DEVICE_WORK Work) { }

LARGE_INTEGER DxgkVidMmGetAllocationPrimaryAddress(PDXGKVMM_ALLOCATION Allocation)
{
    LARGE_INTEGER Address;

    Address.QuadPart = PRIMARY;
    return Address;
}

NTSTATUS DxgkVidMmReferenceAllocation(HANDLE Handle, PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d, PDXGKVMM_ALLOCATION *Allocation)
{
    if (Handle != (HANDLE)(ULONG_PTR)PRIMARY)
        return STATUS_INVALID_HANDLE;
    *Allocation = &Primary;
    return STATUS_SUCCESS;
}

/* An admitted flip stops when it opens its source */
NTSTATUS DxgkVidMmReferenceOpenBinding(HANDLE Handle, PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d, PHANDLE Binding, PDXGKVMM_ALLOCATION *Reference)
{
    return ADMITTED;
}

PDXGKRNL_CONTEXT DxgkLookupContextByHandle(D3DKMT_HANDLE Handle, PDXGKRNL_ADAPTER *a, PDXGKRNL_DEVICE *d)
{
    return NULL;
}

NTSTATUS DxgkReferenceOwnedDeviceByHandle(D3DKMT_HANDLE Handle, PEPROCESS Process, PDXGKRNL_ADAPTER *a, PDXGKRNL_DEVICE *d)
{
    *a = &Adapter;
    *d = &Device;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DriverSetPlanes(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 Args)
{
    const RECT *Src = &Args->ppPlanes[0]->PlaneAttributes.SrcRect;
    const RECT *Dst = &Args->ppPlanes[0]->PlaneAttributes.DstRect;

    HOST_CHECK_MSG(TransactionHeld, "%s: the plane is programmed outside the transaction", Case);
    HOST_CHECK_MSG(Args->PlaneCount == 1 && Args->VidPnSourceId == 1, "%s: %u planes on source %u", Case, Args->PlaneCount,
                   Args->VidPnSourceId);
    HOST_CHECK_MSG(Src->left == 0 && Src->top == 0 && Dst->left == Src->left && Dst->top == Src->top && Dst->right == Src->right &&
                   Dst->bottom == Src->bottom, "%s: the plane copies another rectangle than it covers", Case);
    Planes++;
    PlaneWidth = (ULONG)Src->right;
    PlaneHeight = (ULONG)Src->bottom;
    PostComposition = Args->pPostComposition != NULL;
    if (PostComposition)
    {
        PostWidth = (ULONG)Args->pPostComposition->DstRect.right;
        PostHeight = (ULONG)Args->pPostComposition->DstRect.bottom;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DriverVisibility(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_SETVIDPNSOURCEVISIBILITY Args)
{
    return STATUS_SUCCESS;
}

/* Source 0 shows the desktop; source 1 has its own mode, or no path when Width is 0 */
static PDXGKP_VIDPN NewVidPn(ULONG Width, ULONG Height)
{
    PDXGKP_VIDPN v = DxgkpAllocateVidPn(&Adapter, SOURCES);
    ULONG Paths = Width != 0 ? 2 : 1;
    ULONG i;

    v->NumSources = SOURCES;
    v->NumTargets = Paths;
    v->NumPaths = Paths;
    for (i = 0; i < SOURCES; i++)
        v->SourceModeSets[i] = DxgkpAllocateSourceModeSet(v, i);
    for (i = 0; i < Paths; i++)
    {
        D3DKMDT_VIDPN_SOURCE_MODE *Source = &v->SourceModeSets[i]->Modes[0];

        RtlZeroMemory(Source, sizeof(*Source));
        Source->Type = D3DKMDT_RMT_GRAPHICS;
        Source->Format.Graphics.PrimSurfSize.cx = Source->Format.Graphics.VisibleRegionSize.cx = i ? Width : DESKTOP_WIDTH;
        Source->Format.Graphics.PrimSurfSize.cy = Source->Format.Graphics.VisibleRegionSize.cy = i ? Height : DESKTOP_HEIGHT;
        Source->Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
        v->SourceModeSets[i]->NumModes = v->SourceModeSets[i]->NextModeId = 1;
        v->SourceModeSets[i]->PinnedModeId = Source->Id;
        v->TargetModeSets[i] = DxgkpAllocateTargetModeSet(v, i);
        v->MonitorModeSets[i] = DxgkpAllocateMonitorModeSet(v, i);
        v->Paths[i].VidPnSourceId = i;
        v->Paths[i].VidPnTargetId = i;
        v->Paths[i].ContentTransformation.Scaling = D3DKMDT_VPPS_IDENTITY;
        v->Paths[i].ContentTransformation.Rotation = D3DKMDT_VPPR_IDENTITY;
    }
    return v;
}

static VOID ChangeMode(VOID)
{
    Adapter.VidPn = After;
}

static VOID Start(PCSTR Name, ULONG Width, ULONG Height, ULONG NewWidth, ULONG NewHeight)
{
    Case = Name;
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Primary, sizeof(Primary));
    InitializeListHead(&Adapter.ChildListHead);
    Adapter.MiniportContext = &Miniport;
    Adapter.NumberOfVideoPresentSources = SOURCES;
    Adapter.NodeCount = 1;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.CommittedWidth = DESKTOP_WIDTH;
    Adapter.CommittedHeight = DESKTOP_HEIGHT;
    Adapter.VidPnCommitted = TRUE;
    Adapter.SharedPrimaryVidPnSourceId = 0;
    KeInitializeMutex(&Adapter.VidPnMutex, 0);
    KeInitializeMutex(&Adapter.VsyncControlMutex, 0);
    KeInitializeMutex(&Adapter.PresentLifecycleMutex, 0);
    KeInitializeMutex(&Adapter.SharedPrimaryMutex, 0);
    KeInitializeEvent(&Adapter.PresentQueueCallsDrainedEvent, NotificationEvent, TRUE);
    Miniport.InitData.s.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = DriverSetPlanes;
    Miniport.InitData.s.DxgkDdiSetVidPnSourceVisibility = DriverVisibility;
    Device.Adapter = &Adapter;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Device.hMiniportDevice = &Device;
    Primary.Adapter = &Adapter;
    Primary.MiniportHandle = (HANDLE)(ULONG_PTR)PRIMARY;
    Primary.SegmentId = 1;
    Primary.PrimaryVidPnSourceId = 1;
    DxgkpEnsureSourceOwnerMutex();
    InitializeListHead(&g_CompositorSourceOwnerList);
    HOST_CHECK(DxgkPresentInit(&Adapter) == STATUS_SUCCESS);
    Before = NewVidPn(Width, Height);
    After = NewVidPn(NewWidth, NewHeight);
    Adapter.VidPn = Before;
    Planes = PlaneWidth = PlaneHeight = PostWidth = PostHeight = 0;
    PostComposition = FALSE;
    AtTransaction = NULL;
}

static VOID Finish(VOID)
{
    HOST_CHECK_MSG(!TransactionHeld, "%s: the transaction is still held", Case);
    HOST_CHECK_MSG(Adapter.KmdActiveCalls == 0, "%s: %d driver calls", Case, Adapter.KmdActiveCalls);
    Adapter.VidPn = NULL;
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)Before);
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)After);
    ExFreePoolWithTag(Adapter.PresentQueues, TAG_DXGK_PRESENT);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%s: %u allocations, %u frees", Case, HostPoolAllocations, HostPoolFrees);
}

/* A request a flip can never make is refused as such, before the source is looked at */
static VOID Refused(PCSTR Name, ULONG Width, BOOLEAN ColorFill, BOOLEAN Blt, BOOLEAN Destination, BOOLEAN SubRects, NTSTATUS Expected)
{
    D3DKMT_PRESENT Present;
    RECT SubRect = { 0, 0, 1, 1 };
    NTSTATUS Status;

    Start(Name, Width, Width / 2, Width, Width / 2);
    RtlZeroMemory(&Present, sizeof(Present));
    Present.hDevice = 1;
    Present.hSource = PRIMARY;
    Present.hDestination = Destination ? PRIMARY : 0;
    Present.Flags.Flip = 1;
    Present.Flags.ColorFill = ColorFill;
    Present.Flags.Blt = Blt;
    if (SubRects)
    {
        Present.SubRectCnt = 1;
        Present.pSrcSubRects = &SubRect;
    }
    Status = DxgkPresent(&Present, sizeof(Present));
    HOST_CHECK_MSG(Status == Expected, "%s: 0x%08X, expected 0x%08X", Case, Status, Expected);
    Finish();
}

/* A window's buffer may be made for the desktop's source: it is still scanned out at the mode of the source it is shown on */
static VOID WindowFlip(PCSTR Name, ULONG Width, BOOLEAN Admitted)
{
    RXGK_FLIP_REQUEST Request;
    NTSTATUS Status;

    Start(Name, Width, Width / 2, Width, Width / 2);
    RtlZeroMemory(&Request, sizeof(Request));
    Primary.PrimaryVidPnSourceId = 0;
    Request.Source = 1;
    Request.Window = 9;
    Request.Revision = Request.Update = 1;
    Request.Frame.Set.Device = 1;
    Request.Frame.Set.Count = 2;
    Request.Frame.Set.Allocations[0] = PRIMARY;
    Request.Frame.Released = 1;
    Status = DxgkpFlipSubmit(&Request);
    HOST_CHECK_MSG((Status == ADMITTED) == Admitted, "%s: 0x%08X", Case, Status);
    Finish();
}

/* The mode of the source changes after the flip was admitted and before it is scanned out */
static VOID ModeChange(PCSTR Name, ULONG Width, ULONG Height, ULONG NewWidth, ULONG NewHeight, NTSTATUS Expected)
{
    NTSTATUS Status;

    Start(Name, Width, Height, NewWidth, NewHeight);
    AtTransaction = ChangeMode;
    Status = DxgkpProgramSharedPrimaryScanout(&Adapter, &Primary, 1, PRIMARY, 7, D3DDDI_FLIPINTERVAL_ONE, NULL, 0, 0, FALSE);
    HOST_CHECK_MSG(AtTransaction == NULL, "%s: the flip never took the transaction", Case);
    HOST_CHECK_MSG(Status == Expected, "%s: 0x%08X, expected 0x%08X", Case, Status, Expected);
    if (NT_SUCCESS(Expected))
    {
        HOST_CHECK_MSG(Planes == 1, "%s: %u planes", Case, Planes);
        HOST_CHECK_MSG(PlaneWidth == NewWidth && PlaneHeight == NewHeight, "%s: the plane is %ux%u, the mode %ux%u", Case,
                       PlaneWidth, PlaneHeight, NewWidth, NewHeight);
        HOST_CHECK_MSG(PostComposition && PostWidth == NewWidth && PostHeight == NewHeight,
                       "%s: the post-composition is %ux%u, the mode %ux%u", Case, PostWidth, PostHeight, NewWidth, NewHeight);
    }
    else
    {
        HOST_CHECK_MSG(Planes == 0, "%s: %u planes for a source without a mode", Case, Planes);
    }
    Finish();
}

int main(void)
{
    Refused("a flip to a source with a mode", 4, FALSE, FALSE, FALSE, FALSE, ADMITTED);
    Refused("a flip to a source without a mode", 0, FALSE, FALSE, FALSE, FALSE, STATUS_GRAPHICS_PRESENT_OCCLUDED);
    Refused("a flip with a color fill", 0, TRUE, FALSE, FALSE, FALSE, STATUS_INVALID_PARAMETER);
    Refused("a flip with a blt", 0, FALSE, TRUE, FALSE, FALSE, STATUS_INVALID_PARAMETER);
    Refused("a flip with a destination", 0, FALSE, FALSE, TRUE, FALSE, STATUS_INVALID_PARAMETER);
    Refused("a flip with sub-rectangles", 0, FALSE, FALSE, FALSE, TRUE, STATUS_INVALID_PARAMETER);
    WindowFlip("a window flip to a source with a mode", 4, TRUE);
    WindowFlip("a window flip to a source without a mode", 0, FALSE);
    ModeChange("the same mode", 8, 4, 8, 4, STATUS_SUCCESS);
    ModeChange("a larger mode", 8, 4, 12, 6, STATUS_SUCCESS);
    ModeChange("a smaller mode", 12, 6, 8, 4, STATUS_SUCCESS);
    ModeChange("the path leaves", 8, 4, 0, 0, STATUS_GRAPHICS_PRESENT_OCCLUDED);
    return HOST_CHECK_DONE();
}
