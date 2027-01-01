/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every output of an extended desktop gets its own timing and keeps it while its monitor stays
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/vidpn.c"
#include "drivers/directx/dxgkrnl/display.c"
#include "drivers/directx/dxgkrnl/display_core.c"
#include <hostrt.h>

#define TARGET_BASE 4356
#define SOURCES 4
#define OUTPUTS 2
#define CARD_OUTPUTS 3

/* As in wingdi.h */
enum { DMDO_DEFAULT, DMDO_90, DMDO_180, DMDO_270 };

/* How a driver answers DxgkDdiEnumVidPnCofuncModality for several outputs */
typedef enum _DRIVER_KIND
{
    ListsOneOutput,        /* lists nothing for several outputs */
    FailsWithPinnedTarget, /* also fails for several outputs once a target is pinned */
    TimesNextToFirst,      /* times a further output only next to the pinned target of the first one */
    TimesFirstAlone,       /* the same, and times the first one only as the only path */
    PinnedPathOnly,        /* nvlddmkm: an unpinned source gets its modes, a pinned source on a pinned path its timings, none preferred */
    PinnedOnly,            /* with several outputs, times pinned sources only */
    AnySource,             /* times every output at once */
    OneOutput,             /* the same, but accepts one output only */
    FailsForSeveral,       /* fails for several outputs */
    NamesNoRates,          /* viogpudo: times a pinned source in its own size, without a refresh rate */
    ListsNoTimings         /* lists source modes alone */
} DRIVER_KIND;

/* Which of two rasters of the same size and rate the driver lists first, or that it lists the blanked one alone */
typedef enum _RASTERS { PlainFirst, BlankedFirst, BlankedOnly } RASTERS;

typedef struct _TIMED_OUTPUT
{
    ULONG Target;
    UINT Rate;
    D3DKMDT_2DREGION Size, Total, Source;
    D3DDDIFORMAT Format;
    D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Rotation;
    D3DKMDT_VIDPN_PRESENT_PATH_SCALING Scaling;
} TIMED_OUTPUT;

/* What a set mode on one source does not get through */
typedef enum _SET_FAILURE { SetWorks, DriverRefuses, DriverFails, NoPrimary, NoScanOut, MonitorArrives } SET_FAILURE;

static const D3DKMDT_2DREGION MonitorSize[CARD_OUTPUTS] = { { 1024, 600 }, { 3840, 2160 }, { 1920, 1200 } };
static ULONG Outputs = OUTPUTS, TimingCalls, Enumerations;
static UINT MonitorRate = 60;
static BOOLEAN RefusesQueries, FailsAfterListing, ChecksImportance;
static NTSTATUS QueryFailure;
static DRIVER_KIND Kind;
/* The rates of the two modes of the monitor's own size, and which of them the driver prefers: 1 or 2, 0 for none */
static UINT OwnRates[2], PreferredOwnRate;
static RASTERS Rasters;
static BOOLEAN Portrait, TurnsOver, TurnsSideways, RefusesSmall;
static SET_FAILURE Failure;
static ULONG ScanOuts, LivePrimaries;
static D3DKMDT_2DREGION ScannedOut;
static D3DDDIFORMAT PrimaryFormat, ScannedOutFormat;
static struct _PRIMARY { DXGKVMM_ALLOCATION Allocation; DXGKVMM_RESOURCE Resource; D3DDDIFORMAT Format; BOOLEAN Used; } Primary[4];
static NTSTATUS PinnedAnswer = STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
static ULONG FirstTarget, Timed;
static TIMED_OUTPUT TimedOutput[DXGKP_MAX_PATHS];
static DXGK_PATH_UPDATE Update[CARD_OUTPUTS];
static DXGK_CONNECTION_STATUS LinkAnswer[CARD_OUTPUTS];
static LONG Calls, Transactions;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;

static BOOLEAN RemovesAdapter, DisplayOnly, BasicDisplay;

BOOLEAN
DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a)
{
    if (RemovesAdapter)
        return FALSE;
    Transactions++;
    return TRUE;
}
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a) { Transactions--; }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER a) { Calls++; return TRUE; }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER a) { Calls--; }
BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { return TRUE; }
VOID DxgkpLoadSourceGamma(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, D3DKMDT_GAMMA_RAMP *Ramp) { }
UINT DxgkChildIntegratedDisplayOrientation(const ULONG *Uids, const UINT *Orientations, ULONG Count, ULONG Uid) { return 0; }
BOOLEAN DxgkPresentDeferVisibility(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { return TRUE; }
NTSTATUS DxgkPresentApplyPendingModeChange(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { return STATUS_SUCCESS; }
NTSTATUS DxgkCollectAdapterDiagnosticInfo(PDXGKRNL_ADAPTER a, DXGK_DIAGNOSTICINFO_TYPE Reason) { return STATUS_SUCCESS; }

/* The adapter's mutexes know their owner, and the owner can take them again */
NTSTATUS
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PKMUTEX Mutex = Object;

    HOST_CHECK(Object == &Adapter.SharedPrimaryMutex || Object == &Adapter.VidPnMutex);
    Mutex->OwnerThread = KeGetCurrentThread();
    Mutex->Header.SignalState--;
    return STATUS_SUCCESS;
}

LONG
KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex->OwnerThread == KeGetCurrentThread() && Mutex->Header.SignalState <= 0);
    if (Mutex->Header.SignalState == 0)
        Mutex->OwnerThread = NULL;
    return Mutex->Header.SignalState++;
}

BOOLEAN ExAcquireRundownProtection(PEX_RUNDOWN_REF Ref) { return TRUE; }
VOID ExReleaseRundownProtection(PEX_RUNDOWN_REF Ref) { }
VOID DxgkpBeginSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER a) { a->SharedSurfaceMutationDepth++; }
VOID DxgkpEndSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER a) { a->SharedSurfaceMutationDepth--; }
VOID DxgkBeginAdapterRundown(PDXGKRNL_ADAPTER a) { HOST_CHECK_MSG(FALSE, "the adapter is given up"); }

NTSTATUS
DxgkVidMmCreateAllocation(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE Device, DXGK_ALLOCATIONINFO *Info, CONST VOID *Private, UINT PrivateSize,
                          HANDLE Resource, DXGK_CREATEALLOCATIONFLAGS Flags, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source,
                          HANDLE *Allocation, HANDLE *MiniportResource)
{
    ULONG i;

    HOST_CHECK(Source != 0 && Source < Outputs);
    if (Failure == NoPrimary)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (i = 0; Primary[i].Used; i++);
    RtlZeroMemory(&Primary[i], sizeof(Primary[i]));
    Primary[i].Used = TRUE;
    Primary[i].Format = PrimaryFormat;
    Primary[i].Allocation.Resident = TRUE;
    LivePrimaries++;
    *Allocation = &Primary[i];
    *MiniportResource = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkVidMmReferenceAllocation(HANDLE Handle, PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE Device, PDXGKVMM_ALLOCATION *Allocation)
{
    *Allocation = Handle;
    return STATUS_SUCCESS;
}

VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation) { }
NTSTATUS DxgkVidMmAcquireDeviceResidencyReference(PDXGKVMM_ALLOCATION Allocation, PDXGKRNL_DEVICE Device) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmEnsureAllocationApertureMapped(PDXGKVMM_ALLOCATION Allocation) { return STATUS_SUCCESS; }
VOID DxgkVidMmDereferenceResource(PDXGKVMM_RESOURCE Resource) { }

PDXGKVMM_RESOURCE
DxgkVidMmCreateResourceWrapper(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE Device, HANDLE MiniportResource, D3DKMT_HANDLE Share, BOOLEAN Shared,
                               CONST VOID *Runtime, UINT RuntimeSize, CONST VOID *Private, UINT PrivateSize)
{
    ULONG i;

    for (i = RTL_NUMBER_OF(Primary) - 1; !Primary[i].Used || Primary[i].Resource.Handle != 0; i--);
    Primary[i].Resource.Adapter = a;
    Primary[i].Resource.Handle = i + 1;
    return &Primary[i].Resource;
}

NTSTATUS DxgkVidMmAttachAllocationToResource(PDXGKVMM_RESOURCE Resource, PDXGKVMM_ALLOCATION Allocation) { return STATUS_SUCCESS; }

NTSTATUS
DxgkVidMmReferenceResource(D3DKMT_HANDLE Handle, BOOLEAN Global, PDXGKRNL_DEVICE Device, PDXGKVMM_RESOURCE *Resource)
{
    HOST_CHECK(Handle - 1 < RTL_NUMBER_OF(Primary) && Primary[Handle - 1].Used);
    *Resource = &Primary[Handle - 1].Resource;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkpVidMmDestroyResourceWrapper(PDXGKRNL_ADAPTER a, PDXGKVMM_RESOURCE Resource)
{
    HOST_CHECK(Primary[Resource->Handle - 1].Used);
    Primary[Resource->Handle - 1].Used = FALSE;
    LivePrimaries--;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkPresentScanOutSourcePrimary(PDXGKRNL_ADAPTER a, PDXGKVMM_ALLOCATION Allocation, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, ULONG Width, ULONG Height)
{
    HOST_CHECK(Source != 0 && Source < Outputs);
    if (Failure == NoScanOut)
    {
        Failure = SetWorks;
        return STATUS_UNSUCCESSFUL;
    }
    ScanOuts++;
    ScannedOut.cx = Width;
    ScannedOut.cy = Height;
    ScannedOutFormat = CONTAINING_RECORD(Allocation, struct _PRIMARY, Allocation)->Format;
    return STATUS_SUCCESS;
}

D3DKMDT_VIDPN_PRESENT_PATH_ROTATION
DxgkChildSelectPanelRotation(D3DKMDT_VIDPN_PRESENT_PATH_ROTATION_SUPPORT Support, UINT Orientation)
{
    return D3DKMDT_VPPR_UNINITIALIZED;
}

static const D3DKMDT_VIDPN_SOURCE_MODE *
PinnedSource(PDXGKP_VIDPN v, ULONG s)
{
    SIZE_T i;

    for (i = 0; i < v->SourceModeSets[s]->NumModes; i++)
    {
        if (v->SourceModeSets[s]->Modes[i].Id == v->SourceModeSets[s]->PinnedModeId)
            return &v->SourceModeSets[s]->Modes[i];
    }
    return NULL;
}

static const D3DKMDT_VIDPN_TARGET_MODE *
PinnedTarget(PDXGKP_VIDPN v, ULONG t)
{
    SIZE_T i;

    for (i = 0; i < v->TargetModeSets[t]->NumModes; i++)
    {
        if (v->TargetModeSets[t]->Modes[i].Id == v->TargetModeSets[t]->PinnedModeId)
            return &v->TargetModeSets[t]->Modes[i];
    }
    return NULL;
}

static VOID
SetSourceMode(D3DKMDT_VIDPN_SOURCE_MODE *Mode, UINT Id, D3DKMDT_2DREGION Size, D3DDDIFORMAT Format)
{
    RtlZeroMemory(Mode, sizeof(*Mode));
    Mode->Id = Id;
    Mode->Type = D3DKMDT_RMT_GRAPHICS;
    Mode->Format.Graphics.PrimSurfSize = Mode->Format.Graphics.VisibleRegionSize = Size;
    Mode->Format.Graphics.PixelFormat = Format;
}

/* The format each size is listed in besides A8R8G8B8, as A16B16G16R16F is of no use to GDI */
static D3DDDIFORMAT OtherFormat = D3DDDIFMT_A16B16G16R16F;

static VOID
ListSources(PDXGKP_VIDPN_SOURCE_MODESET Set, D3DKMDT_2DREGION Native)
{
    const D3DKMDT_2DREGION Sizes[3] = { { 640, 480 }, { 800, 600 }, Native };
    UINT i;

    for (i = 0; i < 6; i++)
        SetSourceMode(&Set->Modes[i], i, Sizes[i / 2], i % 2 ? D3DDDIFMT_A8R8G8B8 : OtherFormat);
    Set->NumModes = Set->NextModeId = 6;
    Set->PinnedModeId = (UINT)-1;
}

static VOID
SetTiming(D3DKMDT_VIDEO_SIGNAL_INFO *Timing, D3DKMDT_2DREGION Size, UINT Rate)
{
    RtlZeroMemory(Timing, sizeof(*Timing));
    Timing->ActiveSize = Timing->TotalSize = Size;
    Timing->VSyncFreq.Numerator = Rate;
    Timing->VSyncFreq.Denominator = 1;
    Timing->ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
}

static BOOLEAN
DriverTimes(PDXGKP_VIDPN v, const D3DKMDT_VIDPN_PRESENT_PATH *Path, ULONG t)
{
    BOOLEAN Pinned = PinnedSource(v, Path->VidPnSourceId) != NULL;

    switch (Kind)
    {
        case TimesNextToFirst:
        case TimesFirstAlone:
            return t == FirstTarget || (v->NumPaths > 1 && PinnedTarget(v, FirstTarget) != NULL);
        case PinnedPathOnly:
            return Pinned && Path->ContentTransformation.Scaling != D3DKMDT_VPPS_UNPINNED &&
                   Path->ContentTransformation.Rotation != D3DKMDT_VPPR_UNPINNED;
        case PinnedOnly:
            return Pinned || v->NumPaths == 1;
        default:
            return TRUE;
    }
}

static VOID
ListTimings(PDXGKP_VIDPN_TARGET_MODESET Set, D3DKMDT_2DREGION Native)
{
    const D3DKMDT_2DREGION Sizes[3] = { Native, { 640, 480 }, Native };
    UINT i;

    for (i = 0; i < 6; i++)
    {
        D3DKMDT_VIDPN_TARGET_MODE *Mode = &Set->Modes[i];

        RtlZeroMemory(Mode, sizeof(*Mode));
        Mode->Id = i;
        SetTiming(&Mode->VideoSignalInfo, Sizes[i / 2], i / 2 ? 60 : 24);
        if (Rasters == BlankedOnly || i % 2 == (Rasters == PlainFirst))
        {
            Mode->VideoSignalInfo.TotalSize.cx += 160;
            Mode->VideoSignalInfo.TotalSize.cy += 31;
        }
        Mode->Preference = i == 4 && Kind != PinnedPathOnly ? D3DKMDT_MP_PREFERRED : D3DKMDT_MP_NOTPREFERRED;
        if (OwnRates[0] != 0 && i / 2 != 1)
        {
            Mode->VideoSignalInfo.VSyncFreq.Numerator = OwnRates[i / 4];
            Mode->Preference = i % 2 == 0 && PreferredOwnRate == i / 4 + 1 ? D3DKMDT_MP_PREFERRED : D3DKMDT_MP_NOTPREFERRED;
        }
    }
    Set->NumModes = Set->NextModeId = 6;
}

static VOID
TimeWithoutRate(PDXGKP_VIDPN_TARGET_MODESET Set, D3DKMDT_2DREGION Size)
{
    D3DKMDT_VIDPN_TARGET_MODE *Mode = &Set->Modes[0];

    if (Set->NumModes != 0)
        return;
    RtlZeroMemory(Mode, sizeof(*Mode));
    SetTiming(&Mode->VideoSignalInfo, Size, D3DKMDT_FREQUENCY_NOTSPECIFIED);
    Mode->VideoSignalInfo.VSyncFreq.Denominator = D3DKMDT_FREQUENCY_NOTSPECIFIED;
    Mode->Preference = D3DKMDT_MP_PREFERRED;
    Set->NumModes = Set->NextModeId = 1;
}

static NTSTATUS APIENTRY
DriverEnumerate(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_ENUMVIDPNCOFUNCMODALITY_CONST Args)
{
    PDXGKP_VIDPN v = (PDXGKP_VIDPN)Args->hConstrainingVidPn;
    SIZE_T p, Other;

    Enumerations++;
    for (p = 0; p < v->NumPaths; p++)
    {
        for (Other = 0; Other < p; Other++)
        {
            HOST_CHECK_MSG(v->Paths[p].ImportanceOrdinal != v->Paths[Other].ImportanceOrdinal || !ChecksImportance,
                           "driver %d: two of %u paths have the importance %d", Kind, (ULONG)v->NumPaths, v->Paths[p].ImportanceOrdinal);
        }
    }
    if (QueryFailure != STATUS_SUCCESS)
        return QueryFailure;
    if (RefusesQueries)
        return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
    if (Args->EnumPivotType == D3DKMDT_EPT_VIDPNSOURCE)
        HOST_CHECK(PinnedSource(v, Args->EnumPivot.VidPnSourceId) != NULL);
    if (v->NumPaths > 1)
    {
        if (Kind == FailsForSeveral)
            return PinnedAnswer;
        if (Kind == FailsWithPinnedTarget && PinnedTarget(v, v->Paths[0].VidPnTargetId - TARGET_BASE) != NULL)
            return PinnedAnswer;
        if (Kind == ListsOneOutput || Kind == FailsWithPinnedTarget ||
            (Kind == TimesFirstAlone && PinnedTarget(v, FirstTarget) == NULL))
        {
            return STATUS_SUCCESS;
        }
    }
    for (p = 0; p < v->NumPaths; p++)
    {
        D3DKMDT_VIDPN_PRESENT_PATH *Path = &v->Paths[p];
        ULONG t = Path->VidPnTargetId - TARGET_BASE;
        BOOLEAN SourcePinned = PinnedSource(v, Path->VidPnSourceId) != NULL;

        Path->ContentTransformation.ScalingSupport.Identity = Path->ContentTransformation.ScalingSupport.Centered = 1;
        Path->ContentTransformation.ScalingSupport.Stretched = Path->ContentTransformation.ScalingSupport.AspectRatioCenteredMax = 1;
        Path->ContentTransformation.RotationSupport.Identity = !Portrait;
        Path->ContentTransformation.RotationSupport.Rotate90 = Portrait || TurnsSideways;
        Path->ContentTransformation.RotationSupport.Rotate270 = TurnsSideways;
        Path->ContentTransformation.RotationSupport.Rotate180 = TurnsOver;
        if (Kind == NamesNoRates && SourcePinned)
        {
            TimeWithoutRate(v->TargetModeSets[t], PinnedSource(v, Path->VidPnSourceId)->Format.Graphics.PrimSurfSize);
        }
        else if (Kind != NamesNoRates && Kind != ListsNoTimings && PinnedTarget(v, t) == NULL)
        {
            v->TargetModeSets[t]->NumModes = v->TargetModeSets[t]->NextModeId = 0;
            if (DriverTimes(v, Path, t))
                ListTimings(v->TargetModeSets[t], MonitorSize[t]);
        }
        if (!SourcePinned)
            ListSources(v->SourceModeSets[Path->VidPnSourceId], MonitorSize[t]);
    }
    return FailsAfterListing ? STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED : STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
DriverSupports(IN_CONST_HANDLE Context, INOUT_PDXGKARG_ISSUPPORTEDVIDPN Args)
{
    PDXGKP_VIDPN v = (PDXGKP_VIDPN)Args->hDesiredVidPn;

    Args->IsVidPnSupported = v->NumPaths == 1 ||
                             (Kind != OneOutput &&
                              !(RefusesSmall && PinnedSource(v, v->Paths[0].VidPnSourceId)->Format.Graphics.PrimSurfSize.cx == 640) &&
                              !(Failure == DriverRefuses && PinnedSource(v, v->Paths[1].VidPnSourceId)->Format.Graphics.PrimSurfSize.cx == 640));
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
DriverSetTimings(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_SETTIMINGSFROMVIDPN Args)
{
    PDXGKP_VIDPN v = (PDXGKP_VIDPN)Args->hFunctionalVidPn;
    ULONG i;

    if (Failure == DriverFails)
    {
        Failure = SetWorks;
        return STATUS_UNSUCCESSFUL;
    }
    if (Failure == MonitorArrives)
    {
        Failure = SetWorks;
        InterlockedIncrement64(&Adapter.HotPlugGeneration);
    }
    Timed = 0;
    for (i = 0; i < Args->PathCount; i++)
    {
        ULONG Target = Args->pSetTimingPathInfo[i].VidPnTargetId;
        const D3DKMDT_VIDPN_TARGET_MODE *Timing = PinnedTarget(v, Target - TARGET_BASE);
        const D3DKMDT_VIDPN_SOURCE_MODE *Source = PinnedSource(v, v->Paths[i].VidPnSourceId);
        TIMED_OUTPUT *Output = &TimedOutput[Timed];

        HOST_CHECK(Timing != NULL);
        HOST_CHECK(Source != NULL);
        if (Timing == NULL || Source == NULL)
            return STATUS_UNSUCCESSFUL;
        HOST_CHECK(TurnsSideways ||
                   v->Paths[i].ContentTransformation.Rotation == (Portrait ? D3DKMDT_VPPR_ROTATE90 : D3DKMDT_VPPR_IDENTITY));
        Output->Rotation = v->Paths[i].ContentTransformation.Rotation;
        Output->Scaling = v->Paths[i].ContentTransformation.Scaling;
        Update[Target - TARGET_BASE] = Args->pSetTimingPathInfo[i].Input.VidPnPathUpdates;
        Args->pSetTimingPathInfo[i].TargetState.ConnectionStatus = LinkAnswer[Target - TARGET_BASE];
        Output->Target = Target;
        Output->Rate = Timing->VideoSignalInfo.VSyncFreq.Numerator;
        Output->Size = Timing->VideoSignalInfo.ActiveSize;
        Output->Total = Timing->VideoSignalInfo.TotalSize;
        Output->Source = Source->Format.Graphics.PrimSurfSize;
        Output->Format = Source->Format.Graphics.PixelFormat;
        Timed++;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
DriverStandardAllocation(IN_CONST_HANDLE Context, INOUT_PDXGKARG_GETSTANDARDALLOCATIONDRIVERDATA Args)
{
    HOST_CHECK(Args->StandardAllocationType == D3DKMDT_STANDARDALLOCATION_SHAREDPRIMARYSURFACE);
    PrimaryFormat = Args->pCreateSharedPrimarySurfaceData->Format;
    HOST_CHECK(PrimaryFormat == D3DDDIFMT_A8R8G8B8 || PrimaryFormat == OtherFormat);
    Args->AllocationPrivateDriverDataSize = Args->ResourcePrivateDriverDataSize = 0;
    return STATUS_SUCCESS;
}

static VOID
StartAdapter(BOOLEAN Committed)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    InitializeListHead(&Adapter.ChildListHead);
    Adapter.MiniportContext = &Miniport;
    Adapter.VidPnCommitted = Committed;
    Adapter.NumberOfVideoPresentSources = SOURCES;
    KeInitializeMutex(&Adapter.VidPnMutex, 0);
    KeInitializeMutex(&Adapter.SharedPrimaryMutex, 0);
    Miniport.IsDisplayOnlyDriver = DisplayOnly;
    Miniport.IsBasicDisplayFallback = BasicDisplay;
    Miniport.InitData.s.DxgkDdiGetStandardAllocationDriverData = DriverStandardAllocation;
    Miniport.InitData.s.DxgkDdiEnumVidPnCofuncModality = DriverEnumerate;
    Miniport.InitData.s.DxgkDdiIsSupportedVidPn = DriverSupports;
    Miniport.InitData.s.DxgkDdiSetTimingsFromVidPn = DriverSetTimings;
    Timed = 0;
}

static PDXGKP_VIDPN
NewVidPn(ULONG Paths, const ULONG *PathOutputs, BOOLEAN KnownMonitors, BOOLEAN Pinned)
{
    const D3DKMDT_2DREGION Default = { 1920, 1080 };
    PDXGKP_VIDPN v = DxgkpAllocateVidPn(&Adapter, Outputs);
    ULONG i;

    v->NumSources = SOURCES;
    v->NumTargets = Outputs;
    v->NumPaths = Paths;
    for (i = 0; i < SOURCES; i++)
    {
        v->SourceModeSets[i] = DxgkpAllocateSourceModeSet(v, i);
        ListSources(v->SourceModeSets[i], Default);
    }
    for (i = 0; i < Outputs; i++)
    {
        PDXGKP_MONITOR_SOURCE_MODESET Set = DxgkpAllocateMonitorModeSet(v, TARGET_BASE + i);

        v->TargetModeSets[i] = DxgkpAllocateTargetModeSet(v, TARGET_BASE + i);
        v->MonitorModeSets[i] = Set;
        if (!KnownMonitors)
            continue;
        Set->NumModes = 1;
        Set->Modes[0].Preference = D3DKMDT_MP_PREFERRED;
        Set->Modes[0].Origin = D3DKMDT_MCO_MONITORDESCRIPTOR;
        SetTiming(&Set->Modes[0].VideoSignalInfo, MonitorSize[i], MonitorRate);
    }
    for (i = 0; i < Paths; i++)
    {
        v->Paths[i].VidPnSourceId = i;
        v->Paths[i].VidPnTargetId = TARGET_BASE + PathOutputs[i];
        v->Paths[i].ContentTransformation.Scaling = Pinned ? D3DKMDT_VPPS_IDENTITY : D3DKMDT_VPPS_UNPINNED;
        v->Paths[i].ContentTransformation.Rotation = Pinned ? D3DKMDT_VPPR_IDENTITY : D3DKMDT_VPPR_UNPINNED;
        if (Pinned)
            ListSources(v->SourceModeSets[i], MonitorSize[PathOutputs[i]]);
    }
    return v;
}

static VOID
CheckNothingOpen(PCSTR Case)
{
    HOST_CHECK(Adapter.SharedPrimaryMutex.OwnerThread == NULL && Adapter.VidPnMutex.OwnerThread == NULL);
    HOST_CHECK_MSG(Calls == 0, "%s, driver %d: %d driver calls", Case, Kind, Calls);
    HOST_CHECK_MSG(Transactions == 0, "%s, driver %d: %d transactions", Case, Kind, Transactions);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%s, driver %d: %u allocations, %u frees", Case, Kind,
                   HostPoolAllocations, HostPoolFrees);
}

static VOID
CheckSize(PCSTR Case, PCSTR What, D3DKMDT_2DREGION Size, UINT Width, UINT Height)
{
    HOST_CHECK_MSG(Size.cx == Width && Size.cy == Height, "%s, driver %d: the %s is %ux%u, expected %ux%u", Case, Kind, What,
                   Size.cx, Size.cy, Width, Height);
}

static VOID
CheckOutput(PCSTR Case, const TIMED_OUTPUT *Output, D3DKMDT_2DREGION Size, UINT Rate)
{
    CheckSize(Case, "timing", Output->Size, Size.cx, Size.cy);
    CheckSize(Case, "source", Output->Source, Size.cx, Size.cy);
    HOST_CHECK_MSG(Output->Rate == Rate, "%s, driver %d: %u Hz, expected %u", Case, Kind, Output->Rate, Rate);
    HOST_CHECK_MSG(Output->Format == D3DDDIFMT_A8R8G8B8, "%s, driver %d: format %d", Case, Kind, Output->Format);
}

static VOID
Run(PCSTR Case, DRIVER_KIND Driver, ULONG First, ULONG Paths, BOOLEAN Pinned, BOOLEAN Known)
{
    const ULONG Outputs[OUTPUTS] = { First, First ^ 1 };
    BOOLEAN Gone = PinnedAnswer == STATUS_DELETE_PENDING || PinnedAnswer == STATUS_DEVICE_REMOVED;
    ULONG i, Expected = Gone ? 0 : Driver == OneOutput ? 1 : Paths;
    DXGKP_DISPLAY_COMMIT_RESULT Result;
    PDXGKP_VIDPN v;
    NTSTATUS Status;

    Kind = Driver;
    FirstTarget = First;
    StartAdapter(FALSE);
    v = NewVidPn(Paths, Outputs, Known, Pinned);
    Status = DxgkpCommitHotPlugCandidate(&Adapter, v, &Result);
    HOST_CHECK_MSG(Status == (Gone ? PinnedAnswer : STATUS_SUCCESS), "%s, driver %d: status 0x%08X", Case, Kind, Status);
    HOST_CHECK_MSG(Timed == Expected, "%s, driver %d: %u outputs are driven, expected %u", Case, Kind, Timed, Expected);
    for (i = 0; i < Timed; i++)
    {
        HOST_CHECK(TimedOutput[i].Target == TARGET_BASE + Outputs[i]);
        if (Known)
            CheckOutput(Case, &TimedOutput[i], MonitorSize[Outputs[i]], 60);
    }
    if (Known && Expected != 0)
        HOST_CHECK(Result.CommittedWidth == MonitorSize[First].cx && Result.CommittedHeight == MonitorSize[First].cy);
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)v);
    CheckNothingOpen(Case);
}

/* What happened to the monitors between two rebuilds */
typedef enum _CHANGE
{
    SameMonitors,
    SinceStart,  /* connected before the first hot plug */
    NotRebuilt,  /* no rebuild laid the paths out before */
    Reconnected,
    Replaced,    /* by a monitor with another timing */
    Refused      /* the driver does not run the first mode next to a second output */
} CHANGE;

static VOID
SetSnapshot(PDXGKP_HOTPLUG_MONITOR_SNAPSHOT Snapshot, ULONG Index, ULONG Output, ULONG64 Sequence)
{
    if (Index == 0)
    {
        Snapshot->TargetId = TARGET_BASE + Output;
        Snapshot->ChildConnectSequence = Sequence;
        return;
    }
    Snapshot->Extra[Snapshot->ExtraCount].ChildUid = TARGET_BASE + Output;
    Snapshot->Extra[Snapshot->ExtraCount++].ChildConnectSequence = Sequence;
}

/* The outputs in Before run in modes the user chose: the first at 640x480, a second at its own size with 24 Hz */
static VOID
Change(PCSTR Case, CHANGE What, ULONG Before, const ULONG *Old, ULONG After, const ULONG *New)
{
    const D3DKMDT_2DREGION Small = { 640, 480 }, OtherMonitor = { 1600, 1200 };
    BOOLEAN Counted = What != SinceStart && What != NotRebuilt;
    DXGKP_HOTPLUG_MONITOR_SNAPSHOT Earlier, Now;
    DXGKP_DISPLAY_COMMIT_RESULT Result;
    PDXGKP_VIDPN Empty, OldVidPn, v;
    ULONG i, j;
    NTSTATUS Status;

    RtlZeroMemory(&Earlier, sizeof(Earlier));
    RtlZeroMemory(&Now, sizeof(Now));
    FirstTarget = New[0];
    RefusesSmall = What == Refused;
    StartAdapter(TRUE);
    Empty = NewVidPn(0, NULL, TRUE, FALSE);
    OldVidPn = NewVidPn(Before, Old, TRUE, TRUE);
    v = NewVidPn(After, New, TRUE, FALSE);
    for (i = 0; i < Before; i++)
    {
        PDXGKP_VIDPN_TARGET_MODESET Targets = OldVidPn->TargetModeSets[Old[i]];

        SetSnapshot(&Earlier, i, Old[i], Counted ? 7 + Old[i] : 0);
        OldVidPn->SourceModeSets[i]->PinnedModeId = i ? 5 : 1;
        SetTiming(&Targets->Modes[0].VideoSignalInfo, i ? MonitorSize[Old[i]] : Small, i ? 24 : 60);
        Targets->Modes[0].Id = Targets->PinnedModeId = 3;
        Targets->NumModes = 1;
        if (What == Replaced)
            SetTiming(&OldVidPn->MonitorModeSets[Old[i]]->Modes[0].VideoSignalInfo, OtherMonitor, 60);
    }
    if (What != NotRebuilt)
        DxgkpKeepUnchangedModes(&Adapter, Empty, OldVidPn, &Earlier);
    for (i = 0; i < After; i++)
    {
        ULONG64 Sequence = Counted ? 7 + New[i] : 0;

        if (What == Reconnected)
            Sequence += 10;
        for (j = 0; j < Before && Old[j] != New[i]; j++);
        if (What == SinceStart && j == Before)
            Sequence = 20;
        SetSnapshot(&Now, i, New[i], Sequence);
    }
    DxgkpKeepUnchangedModes(&Adapter, OldVidPn, v, &Now);
    Status = DxgkpCommitHotPlugCandidate(&Adapter, v, &Result);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s, driver %d: status 0x%08X", Case, Kind, Status);
    HOST_CHECK_MSG(Timed == After, "%s, driver %d: %u outputs are driven, expected %u", Case, Kind, Timed, After);
    for (i = 0; i < Timed; i++)
    {
        D3DKMDT_2DREGION Size = MonitorSize[New[i]];
        UINT Rate = 60;

        for (j = 0; j < Before && Old[j] != New[i]; j++);
        if ((What == SameMonitors || What == SinceStart) && j < Before)
        {
            Size = j ? Size : Small;
            Rate = j ? 24 : 60;
            CheckSize(Case, "kept raster", TimedOutput[i].Total, Size.cx + (Rasters == BlankedOnly ? 160 : 0),
                      Size.cy + (Rasters == BlankedOnly ? 31 : 0));
        }
        HOST_CHECK(TimedOutput[i].Target == TARGET_BASE + New[i]);
        CheckOutput(Case, &TimedOutput[i], Size, Rate);
        if (i == 0)
            HOST_CHECK(Result.CommittedWidth == Size.cx);
    }
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)Empty);
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)OldVidPn);
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)v);
    CheckNothingOpen(Case);
    RefusesSmall = FALSE;
}

static VOID
Changes(VOID)
{
    static const ULONG Small[] = { 0 }, Large[] = { 1 }, Both[] = { 0, 1 }, Turned[] = { 1, 0 };

    Change("a second monitor arrives", SameMonitors, 1, Small, 2, Both);
    Change("a second monitor arrives, the first is large", SameMonitors, 1, Large, 2, Turned);
    Change("the second monitor leaves", SameMonitors, 2, Both, 1, Small);
    Change("the first monitor leaves", SameMonitors, 2, Both, 1, Large);
    Change("both stay", SameMonitors, 2, Both, 2, Both);
    Change("the order changes", SameMonitors, 2, Both, 2, Turned);
    Change("a second monitor arrives, the first is there since the start", SinceStart, 1, Small, 2, Both);
    Change("both are there since the start, one leaves", SinceStart, 2, Both, 1, Small);
    Change("the first layout after the start", NotRebuilt, 1, Small, 2, Both);
    Change("both connected again", Reconnected, 2, Both, 2, Both);
    Change("another monitor on the same output", Replaced, 1, Small, 1, Small);
    Change("the mode does not fit two outputs", Refused, 1, Small, 2, Both);
}

/* A source mode no larger than the monitor, or than 1920x1080 when the monitor does not say */
static VOID
PinFitting(VOID)
{
    static const D3DKMDT_2DREGION Sizes[][2] = { { { 3840, 2160 }, { 1920, 1080 } }, { { 1920, 1080 }, { 3840, 2160 } },
                                                 { { 3840, 2160 }, { 800, 600 } }, { { 800, 600 }, { 3840, 2160 } },
                                                 { { 640, 480 }, { 800, 600 } }, { { 800, 600 }, { 640, 480 } } };
    static const UINT Expected[] = { 1920, 1920, 800, 800, 800, 800 };
    static const ULONG Small = 0;
    ULONG i, j, Known;

    for (Known = 0; Known < 2; Known++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
        {
            PDXGKP_VIDPN v = NewVidPn(1, &Small, Known != 0, FALSE);
            const D3DKMDT_VIDPN_SOURCE_MODE *Mode;

            for (j = 0; j < 4; j++)
                SetSourceMode(&v->SourceModeSets[0]->Modes[j], j, Sizes[i][j / 2], j % 2 ? D3DDDIFMT_A8R8G8B8 : D3DDDIFMT_A16B16G16R16F);
            v->SourceModeSets[0]->NumModes = 4;
            HOST_CHECK(DxgkpPinSourceForMonitor(v, &v->Paths[0]));
            Mode = PinnedSource(v, 0);
            HOST_CHECK_MSG(Mode != NULL && Mode->Format.Graphics.PrimSurfSize.cx == Expected[i] &&
                           Mode->Format.Graphics.PixelFormat == D3DDDIFMT_A8R8G8B8, "sizes %u, known %u", i, Known);
            DxgkVidPnDestroy((D3DKMDT_HVIDPN)v);
        }
    }
}

/* Two outputs, or one, run in the size of their monitors at 60 Hz */
static VOID
StartOutputs(DRIVER_KIND Driver, ULONG Paths)
{
    static const ULONG Outputs[] = { 1, 0 };
    PDXGKP_VIDPN v;
    ULONG i;

    Kind = Driver;
    FirstTarget = 1;
    StartAdapter(TRUE);
    v = NewVidPn(Paths, Outputs, TRUE, TRUE);
    for (i = 0; i < Paths; i++)
    {
        v->SourceModeSets[i]->PinnedModeId = i == 1 && OtherFormat == D3DDDIFMT_X8R8G8B8 ? 4 : 5;
        ListTimings(v->TargetModeSets[Outputs[i]], MonitorSize[Outputs[i]]);
        v->TargetModeSets[Outputs[i]]->PinnedModeId = 4;
    }
    Adapter.VidPn = v;
    Adapter.CommittedWidth = MonitorSize[1].cx;
    Adapter.CommittedHeight = MonitorSize[1].cy;
    (VOID)KeWaitForSingleObject(&Adapter.SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    DxgkpSyncSourcePrimariesLocked(&Adapter);
    KeReleaseMutex(&Adapter.SharedPrimaryMutex, FALSE);
    HOST_CHECK(LivePrimaries == Paths - 1);
}

static VOID
StopOutputs(PCSTR Case)
{
    ULONG Source;

    DxgkVidPnDestroyDisplayModeCache(&Adapter);
    DxgkVidPnForgetOffDesktopModes(&Adapter, D3DDDI_ID_ALL);
    (VOID)KeWaitForSingleObject(&Adapter.SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    DxgkpDestroySourcePrimariesLocked(&Adapter);
    KeReleaseMutex(&Adapter.SharedPrimaryMutex, FALSE);
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)Adapter.VidPn);
    HOST_CHECK_MSG(LivePrimaries == 0, "%s, driver %d: %u primaries are left", Case, Kind, LivePrimaries);
    HOST_CHECK(Adapter.SharedSurfaceMutationDepth == 0);
    for (Source = 0; Source < RTL_NUMBER_OF(Primary); Source++)
        HOST_CHECK(!Primary[Source].Used);
    CheckNothingOpen(Case);
}

/* The modes a source lists for GDI; returns how many */
static ULONG
ListModes(ULONG Source, VIDEO_MODE_INFORMATION *Modes, ULONG Capacity)
{
    ULONG Count = 0;
    NTSTATUS Status = DxgkVidPnQueryVideoModes(&Adapter, Source, Modes, Capacity, &Count, FALSE);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "driver %d, source %u: the modes are not listed, 0x%08X", Kind, Source, Status);
    return NT_SUCCESS(Status) ? Count : 0;
}

static VOID
CountDisplayModes(DRIVER_KIND Driver, ULONG Paths, ULONG Source, ULONG Expected)
{
    VIDEO_MODE_INFORMATION Modes[32];
    ULONG i, Count, TurnedOver = 0;

    StartOutputs(Driver, Paths);
    Count = ListModes(Source, Modes, RTL_NUMBER_OF(Modes));
    for (i = 0; i < Count; i++)
        TurnedOver += (Modes[i].DriverSpecificAttributeFlags & DXGK_DISP_DRIVERSPEC_ORIENTATION_180) != 0;
    HOST_CHECK_MSG(Count == Expected && TurnedOver == (TurnsOver ? Expected / 2 : 0),
                   "driver %d, %u outputs, source %u: %u modes, %u turned over, expected %u", Kind, Paths, Source, Count, TurnedOver, Expected);
    if (Count != 0)
    {
        HOST_CHECK_MSG(Modes[0].VisScreenWidth == MonitorSize[Source ^ 1].cx && Modes[0].VisScreenHeight == MonitorSize[Source ^ 1].cy &&
                       Modes[0].Frequency == 60, "driver %d, source %u: the first mode is %ux%u at %u Hz", Kind, Source,
                       Modes[0].VisScreenWidth, Modes[0].VisScreenHeight, Modes[0].Frequency);
    }
    HOST_CHECK(((PDXGKP_VIDPN)Adapter.VidPn)->NumPaths == Paths);
    StopOutputs("the listed modes");
}

/* Every source lists the modes of its own output, next to another one as without it: three sizes at 24 and 60 Hz */
static VOID
ListDisplayModes(VOID)
{
    static const DRIVER_KIND Drivers[] = { ListsOneOutput, FailsWithPinnedTarget, TimesNextToFirst, PinnedOnly, AnySource };
    VIDEO_MODE_INFORMATION Modes[8];
    ULONG i, Count, Expected;

    for (TurnsOver = FALSE; TurnsOver <= TRUE; TurnsOver++)
    {
        Expected = TurnsOver ? 12 : 6;
        for (i = 0; i < RTL_NUMBER_OF(Drivers); i++)
        {
            CountDisplayModes(Drivers[i], 1, 0, Expected);
            CountDisplayModes(Drivers[i], 2, 0, Expected);
            CountDisplayModes(Drivers[i], 2, 1, Expected);
        }
    }
    TurnsOver = FALSE;

    StartOutputs(AnySource, 1);
    HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, 1, NULL, 0, &Count, FALSE) == STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE);
    HOST_CHECK(Count == 0);
    StopOutputs("a source without an output");

    /* A source off the desktop lists the modes it had, whatever the other one does */
    StartOutputs(AnySource, 2);
    for (i = 0; i < 2; i++)
    {
        DxgkVidPnKeepOffDesktopModes(&Adapter, i);
        InterlockedOr(&Adapter.OffDesktopSourceMask, 1L << i);
    }
    for (i = 0; i < 2; i++)
    {
        HOST_CHECK_MSG(DxgkVidPnListsOffDesktopModes(&Adapter, i), "source %u lists nothing off the desktop", i);
        HOST_CHECK(ListModes(i, Modes, RTL_NUMBER_OF(Modes)) == 6 && Modes[0].VisScreenWidth == MonitorSize[i ^ 1].cx);
    }
    InterlockedAnd(&Adapter.OffDesktopSourceMask, ~1L);
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 0));
    HOST_CHECK(DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    DxgkVidPnForgetOffDesktopModes(&Adapter, 1);
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    StopOutputs("the modes off the desktop");
}

static NTSTATUS
SetMode(ULONG Source, UINT Width, UINT Rate)
{
    VIDEO_MODE_INFORMATION Modes[8];
    ULONG i, Count = ListModes(Source, Modes, RTL_NUMBER_OF(Modes));

    for (i = 0; i < Count; i++)
    {
        if (Modes[i].VisScreenWidth == Width && Modes[i].Frequency == Rate)
            return DxgkVidPnSetVideoMode(&Adapter, Source, Modes[i].ModeIndex);
    }
    HOST_CHECK_MSG(FALSE, "driver %d, source %u: no mode %u wide at %u Hz", Kind, Source, Width, Rate);
    return STATUS_NOT_FOUND;
}

/* Both outputs run, and are reported, in these modes; the further source scans out a primary of its size */
static VOID
CheckRunning(PCSTR Case, D3DKMDT_2DREGION First, UINT FirstRate, D3DKMDT_2DREGION Second, UINT SecondRate)
{
    const D3DKMDT_2DREGION Size[OUTPUTS] = { First, Second };
    const UINT Rate[OUTPUTS] = { FirstRate, SecondRate };
    VIDEO_MODE_INFORMATION Mode;
    ULONG i, Count, Width, Height;

    HOST_CHECK_MSG(Timed == OUTPUTS, "%s, driver %d: %u outputs are driven", Case, Kind, Timed);
    for (i = 0; i < OUTPUTS; i++)
    {
        NTSTATUS Status = DxgkVidPnQueryVideoModes(&Adapter, i, &Mode, 1, &Count, TRUE);

        CheckSize(Case, i ? "second source" : "first source", TimedOutput[i].Source, Size[i].cx, Size[i].cy);
        HOST_CHECK_MSG(TimedOutput[i].Rate == Rate[i], "%s, driver %d: output %u runs at %u Hz, expected %u", Case, Kind, i, TimedOutput[i].Rate, Rate[i]);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Count == 1 && Mode.VisScreenWidth == Size[i].cx && Mode.Frequency == Rate[i],
                       "%s, driver %d: source %u reports 0x%08X, %ux%u at %u Hz", Case, Kind, i, Status, Mode.VisScreenWidth,
                       Mode.VisScreenHeight, Mode.Frequency);
    }
    HOST_CHECK_MSG(Adapter.CommittedWidth == First.cx && Adapter.CommittedHeight == First.cy, "%s, driver %d: the desktop is %ux%u", Case, Kind,
                   Adapter.CommittedWidth, Adapter.CommittedHeight);
    HOST_CHECK(DxgkVidPnGetSourceDesktopSize(&Adapter, 1, &Width, &Height));
    HOST_CHECK_MSG(Width == Second.cx && Height == Second.cy, "%s, driver %d: the primary is %ux%u", Case, Kind, Width, Height);
    CheckSize(Case, "scanned out primary", ScannedOut, Second.cx, Second.cy);
    HOST_CHECK_MSG(LivePrimaries == 1, "%s, driver %d: %u primaries", Case, Kind, LivePrimaries);
    HOST_CHECK(Adapter.VidPnCommitted);
}

/* Each output changes its mode on its own, and the other one keeps the mode it was given */
static VOID
SetModes(VOID)
{
    static const DRIVER_KIND Drivers[] = { ListsOneOutput, FailsWithPinnedTarget, TimesNextToFirst, PinnedOnly, AnySource };
    static const SET_FAILURE Failures[] = { DriverRefuses, DriverFails, NoPrimary, NoScanOut, MonitorArrives };
    const D3DKMDT_2DREGION Small = { 640, 480 }, Medium = { 800, 600 };
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Drivers); i++)
    {
        StartOutputs(Drivers[i], 2);
        Status = SetMode(1, Small.cx, 24);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "driver %d: the second output refuses its mode, 0x%08X", Kind, Status);
        CheckRunning("the second output changes", MonitorSize[1], 60, Small, 24);
        HOST_CHECK(SetMode(0, Medium.cx, 60) == STATUS_SUCCESS);
        CheckRunning("the first output changes", Medium, 60, Small, 24);
        HOST_CHECK(SetMode(1, Medium.cx, 24) == STATUS_SUCCESS);
        CheckRunning("the second output changes again", Medium, 60, Medium, 24);
        HOST_CHECK(DxgkDisplayCommitVidPn(&Adapter) == STATUS_SUCCESS);
        CheckRunning("the modes are set again", Medium, 60, Medium, 24);
        HOST_CHECK(SetMode(1, MonitorSize[0].cx, 60) == STATUS_SUCCESS);
        CheckRunning("the second output changes back", Medium, 60, MonitorSize[0], 60);
        StopOutputs("set modes");
    }
    for (i = 0; i < RTL_NUMBER_OF(Failures); i++)
    {
        StartOutputs(AnySource, 2);
        HOST_CHECK(SetMode(1, Medium.cx, 24) == STATUS_SUCCESS);
        Failure = Failures[i];
        Status = SetMode(1, Small.cx, 60);
        Failure = SetWorks;
        HOST_CHECK_MSG(!NT_SUCCESS(Status), "failure %u: 0x%08X", Failures[i], Status);
        CheckRunning("the mode is not set", MonitorSize[1], 60, Medium, 24);
        HOST_CHECK(SetMode(1, Small.cx, 60) == STATUS_SUCCESS);
        CheckRunning("the mode is set the second time", MonitorSize[1], 60, Small, 60);
        StopOutputs("a mode that fails");
    }
}

/* A turned output keeps scanning out its source mode; only the desktop on it has the turned size */
static NTSTATUS
SetTurnedMode(ULONG Source, D3DKMDT_2DREGION Size, UINT Rate, UINT Orientation)
{
    const BOOLEAN Sideways = Orientation == DMDO_90 || Orientation == DMDO_270;
    VIDEO_MODE_INFORMATION Modes[32];
    ULONG i, Count = ListModes(Source, Modes, RTL_NUMBER_OF(Modes));

    for (i = 0; i < Count; i++)
    {
        if (Modes[i].VisScreenWidth == (Sideways ? Size.cy : Size.cx) && Modes[i].VisScreenHeight == (Sideways ? Size.cx : Size.cy) &&
            Modes[i].Frequency == Rate && DXGK_DISP_DRIVERSPEC_ORIENTATION(Modes[i].DriverSpecificAttributeFlags) == Orientation)
        {
            HOST_CHECK(Modes[i].ScreenStride == Modes[i].VisScreenWidth * 4);
            HOST_CHECK(Modes[i].VideoMemoryBitmapWidth == Modes[i].VisScreenWidth);
            HOST_CHECK(Modes[i].VideoMemoryBitmapHeight == Modes[i].VisScreenHeight);
            return DxgkVidPnSetVideoMode(&Adapter, Source, Modes[i].ModeIndex);
        }
    }
    HOST_CHECK_MSG(FALSE, "driver %d, source %u: no mode of %ux%u at %u Hz turned to %u", Kind, Source, Size.cx, Size.cy, Rate, Orientation);
    return STATUS_NOT_FOUND;
}

static VOID
CheckTurned(PCSTR Case, const D3DKMDT_2DREGION *Size, const UINT *Rate, const UINT *Orientation)
{
    VIDEO_MODE_INFORMATION Mode;
    D3DKMT_CURRENTDISPLAYMODE Current;
    ULONG i, Count, Width, Height;

    HOST_CHECK_MSG(Timed == OUTPUTS, "%s, driver %d: %u outputs are driven", Case, Kind, Timed);
    for (i = 0; i < OUTPUTS; i++)
    {
        const BOOLEAN Sideways = Orientation[i] == DMDO_90 || Orientation[i] == DMDO_270;
        const UINT DesktopWidth = Sideways ? Size[i].cy : Size[i].cx, DesktopHeight = Sideways ? Size[i].cx : Size[i].cy;
        NTSTATUS Status = DxgkVidPnQueryVideoModes(&Adapter, i, &Mode, 1, &Count, TRUE);

        CheckSize(Case, i ? "second source" : "first source", TimedOutput[i].Source, Size[i].cx, Size[i].cy);
        CheckSize(Case, i ? "second timing" : "first timing", TimedOutput[i].Size, MonitorSize[i ^ 1].cx, MonitorSize[i ^ 1].cy);
        HOST_CHECK_MSG(TimedOutput[i].Rate == Rate[i], "%s, driver %d: output %u runs at %u Hz", Case, Kind, i, TimedOutput[i].Rate);
        HOST_CHECK_MSG(TimedOutput[i].Rotation == D3DKMDT_VPPR_IDENTITY + (int)Orientation[i], "%s, driver %d: output %u has the rotation %d, expected %u",
                       Case, Kind, i, TimedOutput[i].Rotation, D3DKMDT_VPPR_IDENTITY + Orientation[i]);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Count == 1 && Mode.VisScreenWidth == DesktopWidth && Mode.VisScreenHeight == DesktopHeight &&
                       Mode.Frequency == Rate[i] && DXGK_DISP_DRIVERSPEC_ORIENTATION(Mode.DriverSpecificAttributeFlags) == Orientation[i],
                       "%s, driver %d: source %u reports 0x%08X, %ux%u at %u Hz, turned to %u", Case, Kind, i, Status, Mode.VisScreenWidth,
                       Mode.VisScreenHeight, Mode.Frequency, DXGK_DISP_DRIVERSPEC_ORIENTATION(Mode.DriverSpecificAttributeFlags));
        RtlZeroMemory(&Current, sizeof(Current));
        Current.VidPnSourceId = i;
        HOST_CHECK(DxgkVidPnQueryCurrentDisplayMode(&Adapter, &Current) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Current.DisplayMode.Width == DesktopWidth && Current.DisplayMode.Height == DesktopHeight &&
                       Current.DisplayMode.DisplayOrientation == D3DDDI_ROTATION_IDENTITY + (int)Orientation[i],
                       "%s, driver %d: source %u is %ux%u, turned to %d", Case, Kind, i, Current.DisplayMode.Width, Current.DisplayMode.Height,
                       Current.DisplayMode.DisplayOrientation);
    }
    HOST_CHECK_MSG(Adapter.CommittedWidth == Size[0].cx && Adapter.CommittedHeight == Size[0].cy, "%s, driver %d: %ux%u is scanned out", Case, Kind,
                   Adapter.CommittedWidth, Adapter.CommittedHeight);
    HOST_CHECK(DxgkVidPnGetSourceDesktopSize(&Adapter, 1, &Width, &Height));
    HOST_CHECK_MSG(Width == (Orientation[1] % 2 ? Size[1].cy : Size[1].cx) && Height == (Orientation[1] % 2 ? Size[1].cx : Size[1].cy),
                   "%s, driver %d: the desktop on the second source is %ux%u", Case, Kind, Width, Height);
    CheckSize(Case, "scanned out primary", ScannedOut, Size[1].cx, Size[1].cy);
    HOST_CHECK_MSG(LivePrimaries == 1, "%s, driver %d: %u primaries", Case, Kind, LivePrimaries);
    HOST_CHECK(Adapter.VidPnCommitted);
}

/* Every size and rate is listed in the four orientations, those on the side with width and height swapped */
static VOID
CheckTurnedList(ULONG Source)
{
    VIDEO_MODE_INFORMATION Modes[32];
    ULONG i, j, Turn, Count = ListModes(Source, Modes, RTL_NUMBER_OF(Modes)), Listed[4] = { 0 };

    for (i = 0; i < Count; i++)
        Listed[DXGK_DISP_DRIVERSPEC_ORIENTATION(Modes[i].DriverSpecificAttributeFlags)]++;
    HOST_CHECK_MSG(Listed[0] == 6 && Listed[1] == 6 && Listed[2] == 6 && Listed[3] == 6,
                   "driver %d, source %u lists %u, %u, %u and %u modes in the four orientations", Kind, Source, Listed[0], Listed[1], Listed[2], Listed[3]);
    for (i = 0; i < Count; i++)
    {
        if (DXGK_DISP_DRIVERSPEC_ORIENTATION(Modes[i].DriverSpecificAttributeFlags) != DMDO_DEFAULT)
            continue;
        for (Turn = DMDO_90; Turn <= DMDO_270; Turn++)
        {
            for (j = 0; j < Count; j++)
            {
                if (DXGK_DISP_DRIVERSPEC_ORIENTATION(Modes[j].DriverSpecificAttributeFlags) == Turn && Modes[j].Frequency == Modes[i].Frequency &&
                    Modes[j].VisScreenWidth == (Turn == DMDO_180 ? Modes[i].VisScreenWidth : Modes[i].VisScreenHeight) &&
                    Modes[j].VisScreenHeight == (Turn == DMDO_180 ? Modes[i].VisScreenHeight : Modes[i].VisScreenWidth))
                    break;
            }
            HOST_CHECK_MSG(j < Count, "driver %d, source %u: %ux%u at %u Hz is not listed turned to %u", Kind, Source, Modes[i].VisScreenWidth,
                           Modes[i].VisScreenHeight, Modes[i].Frequency, Turn);
        }
    }
}

static VOID
TurnOutputs(VOID)
{
    static const DRIVER_KIND Drivers[] = { ListsOneOutput, FailsWithPinnedTarget, TimesNextToFirst, PinnedOnly, AnySource };
    static const SET_FAILURE Failures[] = { DriverRefuses, DriverFails, NoPrimary, NoScanOut, MonitorArrives };
    static const UINT Turns[] = { DMDO_90, DMDO_180, DMDO_270, DMDO_90, DMDO_270, DMDO_DEFAULT };
    const D3DKMDT_2DREGION Small = { 640, 480 };
    ULONG i, Turn, Source;
    CHAR Case[64];
    NTSTATUS Status;

    TurnsOver = TurnsSideways = TRUE;
    for (i = 0; i < RTL_NUMBER_OF(Drivers); i++)
    {
        for (Source = 0; Source < OUTPUTS; Source++)
        {
            D3DKMDT_2DREGION Size[OUTPUTS] = { MonitorSize[1], MonitorSize[0] };
            UINT Rate[OUTPUTS] = { 60, 60 }, Orientation[OUTPUTS] = { DMDO_DEFAULT, DMDO_DEFAULT };

            StartOutputs(Drivers[i], 2);
            for (Turn = 0; Turn < RTL_NUMBER_OF(Turns); Turn++)
            {
                CheckTurnedList(Source);
                Orientation[Source] = Turns[Turn];
                Status = SetTurnedMode(Source, Size[Source], 60, Turns[Turn]);
                HOST_CHECK_MSG(Status == STATUS_SUCCESS, "driver %d: source %u is not turned to %u, 0x%08X", Kind, Source, Turns[Turn], Status);
                snprintf(Case, sizeof(Case), "turn %u of source %u, to %u", Turn, Source, Turns[Turn]);
                CheckTurned(Case, Size, Rate, Orientation);
                CheckTurnedList(Source ^ 1);
                HOST_CHECK(DxgkDisplayCommitVidPn(&Adapter) == STATUS_SUCCESS);
                CheckTurned("the turned mode is set again", Size, Rate, Orientation);
            }
            HOST_CHECK(SetTurnedMode(Source ^ 1, Size[Source ^ 1], 60, DMDO_270) == STATUS_SUCCESS);
            Orientation[Source ^ 1] = DMDO_270;
            CheckTurned("the other output is turned", Size, Rate, Orientation);
            HOST_CHECK(SetTurnedMode(Source, Small, 24, DMDO_90) == STATUS_SUCCESS);
            Size[Source] = Small;
            Rate[Source] = 24;
            Orientation[Source] = DMDO_90;
            CheckTurned("size, rate and orientation change together", Size, Rate, Orientation);
            StopOutputs("turned outputs");
        }
    }
    for (i = 0; i < RTL_NUMBER_OF(Failures); i++)
    {
        for (Turn = DMDO_DEFAULT; Turn <= DMDO_270; Turn++)
        {
            D3DKMDT_2DREGION Size[OUTPUTS] = { MonitorSize[1], MonitorSize[0] };
            UINT Rate[OUTPUTS] = { 60, 60 }, Orientation[OUTPUTS] = { DMDO_DEFAULT, Turn };

            StartOutputs(AnySource, 2);
            HOST_CHECK(SetTurnedMode(1, Size[1], 60, Turn == DMDO_180 ? DMDO_90 : DMDO_180) == STATUS_SUCCESS);
            HOST_CHECK(SetTurnedMode(1, Size[1], 60, Turn) == STATUS_SUCCESS);
            Failure = Failures[i];
            Status = SetTurnedMode(1, Small, 24, (Turn + 1) % 4);
            Failure = SetWorks;
            HOST_CHECK_MSG(!NT_SUCCESS(Status), "failure %u: 0x%08X", Failures[i], Status);
            CheckTurned("the turned mode is not set", Size, Rate, Orientation);
            StopOutputs("a turned mode that fails");
        }
    }
    TurnsOver = TurnsSideways = FALSE;
}

static VOID
CheckFormat(PCSTR Case, D3DDDIFORMAT Format)
{
    const D3DKMDT_VIDPN_SOURCE_MODE *Source = PinnedSource((PDXGKP_VIDPN)Adapter.VidPn, 1);

    HOST_CHECK_MSG(Source != NULL && Source->Format.Graphics.PixelFormat == Format, "%s, driver %d: the source is not in format %d", Case, Kind, Format);
    HOST_CHECK_MSG(ScannedOutFormat == Format, "%s, driver %d: the scanned out primary has format %d, expected %d", Case, Kind, ScannedOutFormat, Format);
    HOST_CHECK_MSG(LivePrimaries == 1, "%s, driver %d: %u primaries", Case, Kind, LivePrimaries);
    CheckSize(Case, "scanned out primary", ScannedOut, MonitorSize[0].cx, MonitorSize[0].cy);
}

/* A mode of the same size in another format needs a primary of that format; GDI is offered the A8R8G8B8 one */
static VOID
SetFormats(VOID)
{
    static const DRIVER_KIND Drivers[] = { ListsOneOutput, FailsWithPinnedTarget, TimesNextToFirst, PinnedOnly, AnySource };
    static const SET_FAILURE Failures[] = { DriverFails, NoPrimary, NoScanOut, MonitorArrives };
    NTSTATUS Status;
    ULONG i;

    OtherFormat = D3DDDIFMT_X8R8G8B8;
    for (i = 0; i < RTL_NUMBER_OF(Drivers) + RTL_NUMBER_OF(Failures); i++)
    {
        StartOutputs(i < RTL_NUMBER_OF(Drivers) ? Drivers[i] : AnySource, 2);
        CheckFormat("the first format", D3DDDIFMT_X8R8G8B8);
        if (i >= RTL_NUMBER_OF(Drivers))
        {
            Failure = Failures[i - RTL_NUMBER_OF(Drivers)];
            Status = SetMode(1, MonitorSize[0].cx, 60);
            HOST_CHECK_MSG(!NT_SUCCESS(Status), "failure %u: 0x%08X", Failures[i - RTL_NUMBER_OF(Drivers)], Status);
            Failure = SetWorks;
            CheckFormat("the format is not set", D3DDDIFMT_X8R8G8B8);
        }
        HOST_CHECK(SetMode(1, MonitorSize[0].cx, 60) == STATUS_SUCCESS);
        CheckFormat("another format", D3DDDIFMT_A8R8G8B8);
        CheckRunning("another format", MonitorSize[1], 60, MonitorSize[0], 60);
        StopOutputs("formats");
    }
    OtherFormat = D3DDDIFMT_A16B16G16R16F;
}

static VOID
CommitAgain(PCSTR Case, DXGK_PATH_UPDATE First, DXGK_PATH_UPDATE Second)
{
    /* The retries are used up, so that no rebuild is queued */
    Adapter.LinkRetrainAttempts = DXGKP_MAX_LINK_RETRAIN_ATTEMPTS;
    HOST_CHECK(DxgkDisplayCommitVidPn(&Adapter) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Update[0] == First && Update[1] == Second, "%s: the outputs are sent as %d and %d, expected %d and %d", Case,
                   Update[0], Update[1], First, Second);
}

/* The driver trains a link anew only for an output it is told is added */
static VOID
LostLinks(VOID)
{
    LinkAnswer[0] = LinkAnswer[1] = LinkConfigurationSucceeded;
    StartOutputs(AnySource, 2);
    CommitAgain("the outputs are new", DXGK_PATH_UPDATE_ADDED, DXGK_PATH_UPDATE_ADDED);
    CommitAgain("both links work", DXGK_PATH_UPDATE_MODIFIED, DXGK_PATH_UPDATE_MODIFIED);
    LinkAnswer[1] = LinkConfigurationFailed;
    CommitAgain("the second link fails now", DXGK_PATH_UPDATE_MODIFIED, DXGK_PATH_UPDATE_MODIFIED);
    CommitAgain("the second link failed", DXGK_PATH_UPDATE_MODIFIED, DXGK_PATH_UPDATE_ADDED);
    LinkAnswer[1] = LinkConfigurationSucceeded;
    CommitAgain("the second link still failed", DXGK_PATH_UPDATE_MODIFIED, DXGK_PATH_UPDATE_ADDED);
    CommitAgain("the second link is back", DXGK_PATH_UPDATE_MODIFIED, DXGK_PATH_UPDATE_MODIFIED);
    DxgkDisplayMarkLinksLost(&Adapter);
    CommitAgain("after a reset", DXGK_PATH_UPDATE_ADDED, DXGK_PATH_UPDATE_ADDED);
    CommitAgain("after the links are back", DXGK_PATH_UPDATE_MODIFIED, DXGK_PATH_UPDATE_MODIFIED);
    DxgkDisplaySetLinkFailed(&Adapter, TARGET_BASE, TRUE);
    CommitAgain("the first link was lost", DXGK_PATH_UPDATE_ADDED, DXGK_PATH_UPDATE_MODIFIED);
    DxgkDisplayMarkLinksLost(&Adapter);
    Failure = DriverFails;
    HOST_CHECK(!NT_SUCCESS(DxgkDisplayCommitVidPn(&Adapter)));
    CommitAgain("after a reset and a refused commit", DXGK_PATH_UPDATE_ADDED, DXGK_PATH_UPDATE_ADDED);
    LinkAnswer[0] = LinkAnswer[1] = ConnectionStatusUninitialized;
    StopOutputs("lost links");
}

static ULONG MonitorEvents, OpenedKeys;

VOID DxgkNotifyDesktopDisplaysAdded(VOID) { MonitorEvents++; }
LONG DxgkPresentGetFrameCount(PDXGKRNL_ADAPTER a, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { return 1; }
BOOLEAN DxgkpBootLogHoldsDisplay(VOID) { return TRUE; }

static DXGK_CHILD_PDO_EXTENSION Child[CARD_OUTPUTS];

/* The saved orders: a version, then 8 orders of a count and 16 outputs */
#define ORDER_ULONGS 17
static struct { ULONG Data[1 + 8 * ORDER_ULONGS]; ULONG Size, Type, Writes; BOOLEAN FailRead, FailWrite, FailOpen; } Registry;
static WCHAR AdapterKey[] = L"\\Registry\\Machine\\Adapter";
static BOOLEAN HasRegistry;
static ULONG OpenKeys;
static ACCESS_MASK KeyAccess;

static VOID
CheckValueName(PUNICODE_STRING Name)
{
    UNICODE_STRING Expected;

    RtlInitUnicodeString(&Expected, L"OutputOrders");
    HOST_CHECK(Name->Length == Expected.Length && RtlEqualMemory(Name->Buffer, Expected.Buffer, Expected.Length));
}

NTSTATUS NTAPI
ZwCreateKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG TitleIndex, PUNICODE_STRING Class,
            ULONG Options, PULONG Disposition)
{
    UNICODE_STRING Expected;

    RtlInitUnicodeString(&Expected, L"\\Registry\\Machine\\Adapter\\Display");
    HOST_CHECK(Attributes->ObjectName->Length == Expected.Length &&
               RtlEqualMemory(Attributes->ObjectName->Buffer, Expected.Buffer, Expected.Length));
    HOST_CHECK(Options == REG_OPTION_NON_VOLATILE);
    OpenedKeys++;
    HOST_CHECK(Adapter.VidPnMutex.OwnerThread == NULL && KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Registry.FailOpen)
        return STATUS_ACCESS_DENIED;
    OpenKeys++;
    KeyAccess = Access;
    *Key = &Registry;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key) { OpenKeys--; return STATUS_SUCCESS; }

NTSTATUS NTAPI
ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Information, ULONG Length, PULONG Needed)
{
    PKEY_VALUE_PARTIAL_INFORMATION Info = Information;

    HOST_CHECK(Class == KeyValuePartialInformation && (KeyAccess & KEY_QUERY_VALUE));
    CheckValueName(Name);
    if (Registry.FailRead)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Registry.Size == 0)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *Needed = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Registry.Size;
    if (Length < *Needed)
        return STATUS_BUFFER_OVERFLOW;
    Info->Type = Registry.Type;
    Info->DataLength = Registry.Size;
    RtlCopyMemory(Info->Data, Registry.Data, Registry.Size);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG Size)
{
    CheckValueName(Name);
    HOST_CHECK(KeyAccess & KEY_SET_VALUE);
    HOST_CHECK(Type == REG_BINARY && Size == sizeof(Registry.Data));
    if (Registry.FailWrite)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Registry.Data, Data, min(Size, sizeof(Registry.Data)));
    Registry.Size = Size;
    Registry.Type = Type;
    Registry.Writes++;
    return STATUS_SUCCESS;
}

/* Outputs that stop are sent too, without a path */
static NTSTATUS APIENTRY
DriverTakesTimings(IN_CONST_HANDLE Context, IN_OUT_PDXGKARG_SETTIMINGSFROMVIDPN Args)
{
    TimingCalls++;
    return STATUS_SUCCESS;
}

static VOID
Rebuild(VOID)
{
    NTSTATUS Status = DxgkVidPnRebuildForHotPlug(&Adapter);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the rebuild returned 0x%08X", Status);
}

static VOID
Connect(ULONG Output, BOOLEAN Connected)
{
    Child[Output].Connected = Connected;
    Child[Output].StateGeneration++;
    Adapter.HotPlugGeneration++;
    if (Connected)
        Child[Output].ConnectSequence = Adapter.HotPlugGeneration;
}

/* The EDID of a monitor that asks for a rate no driver here names: 74.996 Hz, and 72.05 Hz for the larger one */
static VOID
DescribeMonitor(ULONG Output)
{
    DXGK_CHILD_PDO_EXTENSION *Monitor = &Child[Output];
    const ULONG Width = MonitorSize[Output].cx, Height = MonitorSize[Output].cy, Clock = Output == 0 ? 5603 : 63148;
    static const UCHAR Header[8] = { 0, 255, 255, 255, 255, 255, 255, 0 };
    const UCHAR Timing[18] = { (UCHAR)Clock, (UCHAR)(Clock >> 8), (UCHAR)Width, 160, (UCHAR)(Width >> 8 << 4),
                               (UCHAR)Height, 31, (UCHAR)(Height >> 8 << 4), 48, 32, 0x36, 0, 0, 0, 0, 0, 0, 0x18 };
    ULONG i;
    UCHAR Sum = 0;

    RtlZeroMemory(Monitor->Edid, sizeof(Monitor->Edid));
    RtlCopyMemory(Monitor->Edid, Header, sizeof(Header));
    Monitor->Edid[18] = 1;
    Monitor->Edid[19] = 3;
    RtlCopyMemory(&Monitor->Edid[54], Timing, sizeof(Timing));
    for (i = 0; i < 127; i++)
        Sum += Monitor->Edid[i];
    Monitor->Edid[127] = (UCHAR)-Sum;
    Monitor->EdidValid = TRUE;
}

/* An adapter starts; First is connected before the other output, and OffDesktop are the sources off the desktop */
static VOID
StartCard(ULONG First, BOOLEAN Both, LONG OffDesktop)
{
    ULONG i;

    StartAdapter(TRUE);
    Miniport.InitData.s.DxgkDdiSetTimingsFromVidPn = DriverTakesTimings;
    KeInitializeSpinLock(&Adapter.ChildListLock);
    Adapter.ChildRelationsEnumerated = 1;
    Adapter.OffDesktopSourceMask = OffDesktop;
    if (HasRegistry)
        RtlInitUnicodeString(&Adapter.DeviceRegistryPath, AdapterKey);
    Adapter.VidPn = NewVidPn(0, NULL, TRUE, FALSE);
    RtlZeroMemory(Child, sizeof(Child));
    for (i = 0; i < Outputs; i++)
    {
        Child[i].Present = TRUE;
        Child[i].Descriptor.ChildDeviceType = TypeVideoOutput;
        Child[i].Descriptor.ChildUid = TARGET_BASE + i;
        InsertTailList(&Adapter.ChildListHead, &Child[i].ListEntry);
    }
    for (i = 0; DisplayOnly && i < Outputs; i++)
        DescribeMonitor(i);
    if (DisplayOnly)
    {
        /* The firmware left another size than the one of the monitor */
        Adapter.PostDisplayWidth = 800;
        Adapter.PostDisplayHeight = 600;
    }
    Connect(First, TRUE);
    if (Both)
        Connect(First ^ 1, TRUE);
    Rebuild();
}

static VOID
SetOffDesktop(LONG OffDesktop)
{
    Adapter.OffDesktopSourceMask = OffDesktop;
    Rebuild();
}

/* The output a source drives */
static ULONG
OutputOf(ULONG Source)
{
    PDXGKP_VIDPN v = Adapter.VidPn;
    ULONG i;

    for (i = 0; i < v->NumPaths; i++)
    {
        if (v->Paths[i].VidPnSourceId == Source)
            return v->Paths[i].VidPnTargetId - TARGET_BASE;
    }
    return MAXULONG;
}

/* A source keeps its monitor, and gets it again when it returns, also while the other source is off the desktop */
static VOID
KeepOutputs(VOID)
{
    ULONG First, HeldOff, Round, Shown;

    /* An output that the driver refuses is not part of a desktop that was in use */
    Kind = OneOutput;
    StartCard(0, TRUE, 0);
    HOST_CHECK(OutputOf(0) < OUTPUTS && OutputOf(1) == MAXULONG);
    HOST_CHECK_MSG(Adapter.OutputOrders[0].Count == 0, "an order with a refused output is remembered");
    StopOutputs("a refused output");

    Kind = AnySource;
    for (First = 0; First < OUTPUTS; First++)
    {
        for (HeldOff = 0; HeldOff < 2; HeldOff++)
        {
            StartCard(First, TRUE, HeldOff ? 2 : 0);
            Shown = OutputOf(0);
            HOST_CHECK(Shown < OUTPUTS && OutputOf(1) == (HeldOff ? MAXULONG : Shown ^ 1));
            SetOffDesktop(2);
            HOST_CHECK(OutputOf(0) == Shown && OutputOf(1) == MAXULONG);
            for (Round = 0; Round < 2; Round++)
            {
                Connect(Shown, FALSE);
                Rebuild();
                HOST_CHECK_MSG(OutputOf(0) == (Shown ^ 1), "without its monitor, source 0 is on output %d", OutputOf(0));
                Connect(Shown, TRUE);
                Rebuild();
                HOST_CHECK_MSG(OutputOf(0) == Shown, "held off %u, round %u: the monitor is back on output %u, source 0 is on output %d",
                               HeldOff, Round, Shown, OutputOf(0));
            }
            StopOutputs("a monitor returns");
        }

        StartCard(First, TRUE, 1);
        Shown = OutputOf(1);
        HOST_CHECK(Shown < OUTPUTS && OutputOf(0) == MAXULONG);
        for (Round = 0; Round < 3; Round++)
        {
            Rebuild();
            HOST_CHECK_MSG(OutputOf(1) == Shown, "round %u: nothing changed, source 1 went from output %u to %d", Round, Shown, OutputOf(1));
        }
        StopOutputs("the second source alone");
    }
}

static VOID
StopCard(PCSTR Case)
{
    StopOutputs(Case);
    HOST_CHECK_MSG(OpenKeys == 0, "%s: %u keys are open", Case, OpenKeys);
}

/* The other output is connected after the first one, which keeps the first source; returns the output of the second */
static ULONG
ConnectLater(ULONG First)
{
    StartCard(First, FALSE, 0);
    HOST_CHECK(OutputOf(0) == First);
    Connect(First ^ 1, TRUE);
    Rebuild();
    HOST_CHECK(OutputOf(0) == First && OutputOf(1) == (First ^ 1));
    return First ^ 1;
}

/* A new start gives each source the output it had, so that a display that was chosen alone is on its monitor */
static VOID
RestartWithOutputs(VOID)
{
    static const struct { ULONG Index, Value; } Damage[] =
    {
        { 0, 0 }, { 0, 2 }, { 1, 1 }, { 1, 17 }, { 1, MAXULONG }, { 3, TARGET_BASE }, { 1 + ORDER_ULONGS, 1 },
        { 1 + 2 * ORDER_ULONGS, 2 }
    };
    ULONG First, i, Second, Fresh, Writes;

    Kind = AnySource;
    HasRegistry = TRUE;
    for (First = 0; First < OUTPUTS; First++)
    {
        RtlZeroMemory(&Registry, sizeof(Registry));
        StartCard(First, TRUE, 0);
        Fresh = OutputOf(1);
        StopCard("without saved orders");

        RtlZeroMemory(&Registry, sizeof(Registry));
        Second = ConnectLater(First);
        HOST_CHECK(Second != Fresh);
        HOST_CHECK_MSG(Registry.Writes == 1, "%u writes for one order", Registry.Writes);
        Rebuild();
        SetOffDesktop(1);
        SetOffDesktop(0);
        HOST_CHECK_MSG(Registry.Writes == 1, "%u writes without a change", Registry.Writes);
        StopCard("the monitor is connected later");

        for (i = 0; i < 2; i++)
        {
            StartCard(First, TRUE, i ? 1 : 0);
            HOST_CHECK_MSG(OutputOf(1) == Second, "off %u: source 1 was on output %u and is on output %d after a new start", i, Second, OutputOf(1));
            HOST_CHECK(Registry.Writes == 1);
            StopCard("a new start");
        }

        /* A monitor drops out during the start and returns */
        StartCard(First, TRUE, 0);
        Connect(First, FALSE);
        Rebuild();
        Connect(First, TRUE);
        Rebuild();
        HOST_CHECK_MSG(OutputOf(0) == First && OutputOf(1) == Second, "the monitor dropped out: the sources are on outputs %d and %d", OutputOf(0), OutputOf(1));
        StopCard("a monitor drops out during the start");

        /* Anything dxgkrnl would not have written is ignored as a whole */
        for (i = 0; i < RTL_NUMBER_OF(Damage) + 3; i++)
        {
            RtlZeroMemory(&Registry, sizeof(Registry));
            (VOID)ConnectLater(First);
            StopCard("saved");
            if (i < RTL_NUMBER_OF(Damage))
                Registry.Data[Damage[i].Index] = Damage[i].Value;
            else if (i == RTL_NUMBER_OF(Damage))
                Registry.Size -= sizeof(ULONG);
            else if (i == RTL_NUMBER_OF(Damage) + 1)
                Registry.Type = REG_DWORD;
            else
                RtlCopyMemory(&Registry.Data[1 + ORDER_ULONGS], &Registry.Data[1], ORDER_ULONGS * sizeof(ULONG));
            if (i < RTL_NUMBER_OF(Damage) && Damage[i].Index == 3)
                Registry.Data[2] = TARGET_BASE;
            StartCard(First, TRUE, 0);
            HOST_CHECK_MSG(OutputOf(1) == Fresh, "damaged value %u: source 1 is on output %d", i, OutputOf(1));
            HOST_CHECK_MSG(Registry.Writes == 2, "damaged value %u: %u writes", i, Registry.Writes);
            StopCard("a damaged value");
        }

        /* What could not be saved is saved with the next rebuild */
        for (i = 0; i < 2; i++)
        {
            RtlZeroMemory(&Registry, sizeof(Registry));
            Registry.FailWrite = i == 0;
            Registry.FailOpen = i == 1;
            (VOID)ConnectLater(First);
            HOST_CHECK(Registry.Writes == 0);
            Registry.FailWrite = Registry.FailOpen = FALSE;
            Writes = Registry.Writes;
            Rebuild();
            HOST_CHECK_MSG(Registry.Writes == Writes + 1, "the orders are not saved after a failure");
            StopCard("a failed write");
        }

        /* Orders that cannot be read now are read with the next rebuild, and what was in use meanwhile is newer */
        for (i = 0; i < 2; i++)
        {
            RtlZeroMemory(&Registry, sizeof(Registry));
            Second = ConnectLater(First);
            StopCard("saved");
            Registry.FailRead = i == 0;
            Registry.FailOpen = i == 1;
            StartCard(First, FALSE, 0);
            HOST_CHECK_MSG(Registry.Writes == 1, "orders that could not be read are written over");
            Registry.FailRead = Registry.FailOpen = FALSE;
            Rebuild();
            Connect(First, FALSE);
            Connect(Second, TRUE);
            Rebuild();
            Connect(First, TRUE);
            Rebuild();
            HOST_CHECK_MSG(OutputOf(0) == First && OutputOf(1) == Second, "read later: the sources are on outputs %d and %d", OutputOf(0), OutputOf(1));
            StopCard("read later");

            Registry.FailRead = i == 0;
            Registry.FailOpen = i == 1;
            StartCard(First, TRUE, 0);
            Fresh = OutputOf(1);
            HOST_CHECK(Registry.Writes == 1 && Fresh == First);
            Registry.FailRead = Registry.FailOpen = FALSE;
            Rebuild();
            HOST_CHECK_MSG(OutputOf(1) == Fresh && Registry.Writes == 2, "the outputs in use changed when the saved orders were read");
            StopCard("read while other outputs are in use");
        }
    }
    HasRegistry = FALSE;
}

static VOID
CheckOrder(PCSTR Case, ULONG First, ULONG Second, ULONG Third)
{
    HOST_CHECK_MSG(OutputOf(0) == First && OutputOf(1) == Second && OutputOf(2) == Third,
                   "%s: the sources are on outputs %d, %d and %d, expected %d, %d and %d", Case,
                   OutputOf(0), OutputOf(1), OutputOf(2), First, Second, Third);
}

/* One monitor leaves; the others stay in order, and it returns to its source */
static VOID
LeaveAndReturn(PCSTR Case, const ULONG *Output)
{
    ULONG i;

    for (i = 0; i < CARD_OUTPUTS; i++)
    {
        Connect(Output[i], FALSE);
        Rebuild();
        CheckOrder(Case, Output[i == 0], Output[i == 2 ? 1 : 2], MAXULONG);
        Connect(Output[i], TRUE);
        Rebuild();
        CheckOrder(Case, Output[0], Output[1], Output[2]);
    }
}

/* The outputs in use keep their sources when every display is off the desktop, and when a larger desktop had them in another order */
static VOID
KeepOutputsInUse(VOID)
{
    static const ULONG Orders[][CARD_OUTPUTS] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };
    ULONG Order;

    Kind = AnySource;
    Outputs = CARD_OUTPUTS;
    HasRegistry = TRUE;
    for (Order = 0; Order < RTL_NUMBER_OF(Orders); Order++)
    {
        const ULONG *Output = Orders[Order];

        RtlZeroMemory(&Registry, sizeof(Registry));
        StartCard(Output[0], FALSE, 0);
        SetOffDesktop(1);
        Connect(Output[1], TRUE);
        Rebuild();
        CheckOrder("a second monitor while the first one is off", MAXULONG, Output[1], MAXULONG);
        SetOffDesktop(0);
        CheckOrder("the first one is on again", Output[0], Output[1], MAXULONG);
        SetOffDesktop(3);
        CheckOrder("both are off", MAXULONG, MAXULONG, MAXULONG);
        Connect(Output[2], TRUE);
        Rebuild();
        CheckOrder("a third monitor while both are off", MAXULONG, MAXULONG, Output[2]);
        SetOffDesktop(7);
        SetOffDesktop(0);
        CheckOrder("all are on again", Output[0], Output[1], Output[2]);
        StopCard("all displays off");

        RtlZeroMemory(&Registry, sizeof(Registry));
        StartCard(Output[0], FALSE, 0);
        Connect(Output[1], TRUE);
        Rebuild();
        Connect(Output[2], TRUE);
        Rebuild();
        Connect(Output[1], FALSE);
        Rebuild();
        Connect(Output[0], FALSE);
        Rebuild();
        CheckOrder("one monitor is left", Output[2], MAXULONG, MAXULONG);
        Connect(Output[1], TRUE);
        Rebuild();
        CheckOrder("another one joins it", Output[2], Output[1], MAXULONG);

        /* The desktop of all three has its order again, and the two that are left of it keep that one */
        Connect(Output[0], TRUE);
        Rebuild();
        CheckOrder("all three are back", Output[0], Output[1], Output[2]);
        Connect(Output[0], FALSE);
        Rebuild();
        CheckOrder("two of three are left", Output[1], Output[2], MAXULONG);
        StopCard("a larger desktop");
    }
    HasRegistry = FALSE;
    Outputs = OUTPUTS;
}

/* A monitor that goes is announced whatever the other sources show, or its display stays on the desktop */
static VOID
AnnounceLostOutput(VOID)
{
    ULONG First, Source;

    Kind = AnySource;
    for (First = 0; First < OUTPUTS; First++)
    {
        for (Source = 0; Source < OUTPUTS; Source++)
        {
            ULONG Output, Before;

            StartCard(First, TRUE, 0);
            SetOffDesktop(1 << (Source ^ 1));
            Output = OutputOf(Source);
            Before = MonitorEvents;
            Rebuild();
            HOST_CHECK(OutputOf(Source) == Output && MonitorEvents == Before);
            Connect(Output, FALSE);
            Rebuild();
            HOST_CHECK_MSG(MonitorEvents == Before + 1, "source %u alone on the desktop loses its monitor: %u events", Source, MonitorEvents - Before);
            Before = MonitorEvents;
            Rebuild();
            HOST_CHECK_MSG(MonitorEvents == Before, "nothing changed, %u events", MonitorEvents - Before);
            Connect(Output, TRUE);
            Rebuild();
            HOST_CHECK_MSG(MonitorEvents == Before + 1 && OutputOf(Source) == Output, "source %u has its monitor again: %u events", Source, MonitorEvents - Before);

            /* The desktop switches its last source off itself */
            Before = MonitorEvents;
            SetOffDesktop(3);
            HOST_CHECK_MSG(MonitorEvents == Before, "switched off: %u events", MonitorEvents - Before);
            StopOutputs("a lost output");
        }
    }
}

/* An adapter that is going has freed the path of its settings */
static VOID
RebuildWhileRemoved(VOID)
{
    ULONG Writes;

    Kind = AnySource;
    HasRegistry = TRUE;
    RtlZeroMemory(&Registry, sizeof(Registry));
    StartCard(0, TRUE, 0);
    Writes = Registry.Writes;
    Adapter.OutputOrdersLoaded = FALSE;
    Adapter.OutputOrdersChanged = TRUE;
    OpenedKeys = 0;
    RemovesAdapter = TRUE;
    HOST_CHECK(DxgkVidPnRebuildForHotPlug(&Adapter) == STATUS_DELETE_PENDING);
    Adapter.OutputOrdersLoaded = TRUE;
    HOST_CHECK(DxgkVidPnRebuildForHotPlug(&Adapter) == STATUS_DELETE_PENDING);
    RemovesAdapter = FALSE;
    HOST_CHECK_MSG(OpenedKeys == 0 && Registry.Writes == Writes, "the settings of a removed adapter were opened %u times", OpenedKeys);
    StopCard("removed");
    HasRegistry = FALSE;
}

/* A monitor that comes or goes does not make the others change places */
static VOID
ThreeOutputs(VOID)
{
    static const ULONG Orders[][CARD_OUTPUTS] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 } };
    ULONG Order, Return, i;
    LONG OffDesktop;

    Kind = AnySource;
    Outputs = CARD_OUTPUTS;
    HasRegistry = TRUE;
    for (Order = 0; Order < RTL_NUMBER_OF(Orders); Order++)
    {
        const ULONG *Output = Orders[Order];

        for (OffDesktop = 0; OffDesktop < 3; OffDesktop++)
        {
            RtlZeroMemory(&Registry, sizeof(Registry));
            StartCard(Output[0], FALSE, 0);
            Connect(Output[1], TRUE);
            Rebuild();
            CheckOrder("two monitors", Output[0], Output[1], MAXULONG);
            SetOffDesktop(OffDesktop);
            Connect(Output[2], TRUE);
            Rebuild();
            CheckOrder("a third monitor", OffDesktop == 1 ? MAXULONG : Output[0], OffDesktop == 2 ? MAXULONG : Output[1], Output[2]);
            SetOffDesktop(0);
            CheckOrder("all on", Output[0], Output[1], Output[2]);
            StopCard("a third monitor");
        }

        /* After a new start, whatever the order the monitors are found in */
        for (Return = 0; Return < RTL_NUMBER_OF(Orders); Return++)
        {
            StartCard(Orders[Return][0], FALSE, 0);
            for (i = 1; i < CARD_OUTPUTS; i++)
            {
                Connect(Orders[Return][i], TRUE);
                Rebuild();
            }
            CheckOrder("a new start", Output[0], Output[1], Output[2]);
            LeaveAndReturn("a new start", Output);
            for (i = 0; i < CARD_OUTPUTS; i++)
                Connect(i, FALSE);
            Rebuild();
            for (i = 0; i < CARD_OUTPUTS; i++)
            {
                Connect(Orders[Return][i], TRUE);
                Rebuild();
            }
            CheckOrder("all return", Output[0], Output[1], Output[2]);
            LeaveAndReturn("all return", Output);
            StopCard("a new start");
        }
    }
    HasRegistry = FALSE;
    Outputs = OUTPUTS;
}

static DXGK_HOTPLUG_OUTPUT_ORDER
MakeOrder(ULONG Count, ULONG First, ULONG Second, ULONG Third)
{
    DXGK_HOTPLUG_OUTPUT_ORDER Order = { Count, { First, Second, Third } };

    return Order;
}

static BOOLEAN
SameOrder(const DXGK_HOTPLUG_OUTPUT_ORDER *Order, DXGK_HOTPLUG_OUTPUT_ORDER Expected)
{
    return RtlEqualMemory(Order, &Expected, sizeof(Expected));
}

/* The rules for remembered orders, one by one */
static VOID
OutputOrderRules(VOID)
{
    static DXGKP_HOTPLUG_MONITOR_SNAPSHOT Snapshot;
    DXGK_HOTPLUG_OUTPUT_ORDER Orders[DXGK_HOTPLUG_MAX_OUTPUT_ORDERS], Before[DXGK_HOTPLUG_MAX_OUTPUT_ORDERS], InUse, Outputs, Order;
    DXGK_HOTPLUG_SAVED_ORDERS Saved;
    ULONG i;

    /* Outputs that were only together in a larger desktop take its order, and not that of a desktop without them */
    RtlZeroMemory(Orders, sizeof(Orders));
    Orders[0] = MakeOrder(2, 8, 9, 0);
    Orders[1] = MakeOrder(3, 2, 0, 1);
    InUse = MakeOrder(1, 7, 0, 0);
    Outputs = MakeOrder(2, 1, 2, 0);
    DxgkHotPlugWorkCoreOrderOutputs(Orders, &InUse, &Outputs, &Order);
    HOST_CHECK(SameOrder(&Order, MakeOrder(2, 2, 1, 0)));
    /* What is in use comes first */
    InUse = MakeOrder(2, 1, 5, 0);
    DxgkHotPlugWorkCoreOrderOutputs(Orders, &InUse, &Outputs, &Order);
    HOST_CHECK(SameOrder(&Order, MakeOrder(1, 1, 0, 0)));

    /* An order in between is forgotten only when a larger one with the same outputs has them the other way round */
    for (i = 0; i < DXGK_HOTPLUG_MAX_OUTPUT_ORDERS; i++)
        Orders[i] = MakeOrder(2, 10 + i, 20 + i, 0);
    Orders[2] = MakeOrder(2, 1, 0, 0);
    RtlCopyMemory(Before, Orders, sizeof(Orders));
#define CHECK_KEPT(Case, InUseOrder, NewOrder) \
    InUse = InUseOrder; Order = NewOrder; \
    DxgkHotPlugWorkCoreForgetOverruledOrder(Orders, &InUse, &Order); \
    HOST_CHECK_MSG(RtlEqualMemory(Orders, Before, sizeof(Orders)), Case)
    CHECK_KEPT("an order that agrees is forgotten", MakeOrder(2, 1, 0, 0), MakeOrder(3, 1, 2, 0));
    CHECK_KEPT("an order that is not remembered changes the others", MakeOrder(2, 3, 2, 0), MakeOrder(3, 2, 3, 4));
    CHECK_KEPT("an order of the same size is forgotten", MakeOrder(2, 1, 0, 0), MakeOrder(2, 0, 1, 0));
    CHECK_KEPT("an order with another output is forgotten", MakeOrder(2, 1, 0, 0), MakeOrder(3, 0, 2, 3));
#undef CHECK_KEPT
    InUse = MakeOrder(2, 1, 0, 0);
    Order = MakeOrder(3, 0, 1, 2);
    DxgkHotPlugWorkCoreForgetOverruledOrder(Orders, &InUse, &Order);
    HOST_CHECK(RtlEqualMemory(Orders, Before, 2 * sizeof(Orders[0])));
    HOST_CHECK(RtlEqualMemory(&Orders[2], &Before[3], 5 * sizeof(Orders[0])));
    HOST_CHECK(SameOrder(&Orders[7], MakeOrder(0, 0, 0, 0)));

    /* Saved orders */
#define CHECK_SAVED(Expected, Case) \
    HOST_CHECK_MSG(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)) == (Expected), Case)
    RtlZeroMemory(&Saved, sizeof(Saved));
    Saved.Version = DXGK_HOTPLUG_SAVED_ORDERS_VERSION;
    CHECK_SAVED(TRUE, "no order is refused");
    Saved.Orders[0] = MakeOrder(2, 1, 0, 0);
    Saved.Orders[1] = MakeOrder(3, 1, 0, 2);
    CHECK_SAVED(TRUE, "two orders are refused");
    Saved.Orders[0] = MakeOrder(1, 1, 0, 0);
    CHECK_SAVED(FALSE, "an order of one output is taken");
    RtlZeroMemory(&Saved.Orders[0], sizeof(Saved.Orders[0]));
    CHECK_SAVED(FALSE, "a gap is taken");
    Saved.Orders[0] = MakeOrder(3, 1, 0, 1);
    CHECK_SAVED(FALSE, "an output that comes twice is taken");
#undef CHECK_SAVED

    /* Without a monitor there is no output, whatever else the snapshot says */
    Snapshot.ChildUid = 5;
    Snapshot.ExtraCount = 1;
    Snapshot.Extra[0].ChildUid = 6;
    HOST_CHECK(!DxgkpSnapshotHasOutput(&Snapshot, 5) && !DxgkpSnapshotHasOutput(&Snapshot, 6));
    Snapshot.Connected = TRUE;
    HOST_CHECK(DxgkpSnapshotHasOutput(&Snapshot, 5) && DxgkpSnapshotHasOutput(&Snapshot, 6) && !DxgkpSnapshotHasOutput(&Snapshot, 7));
}

/* Monitors that nobody knows get the sources in the order they came, and what is saved survives a lack of memory */
static VOID
OutputOrderLimits(VOID)
{
    static WCHAR LongKey[300];
    ULONG Case, Before, Allocations;

    Kind = AnySource;
    Outputs = CARD_OUTPUTS;
    for (Case = 0; Case < 2; Case++)
    {
        StartCard(0, FALSE, 0);
        Connect(Case ? 2 : 1, TRUE);
        Connect(Case ? 1 : 2, TRUE);
        Rebuild();
        CheckOrder("two monitors at once", 0, Case ? 2 : 1, Case ? 1 : 2);
        StopCard("two monitors at once");
    }

    /* A monitor that comes while its source is off is announced, and no order is in use without a monitor */
    StartCard(0, FALSE, 2);
    Before = MonitorEvents;
    Connect(1, TRUE);
    Rebuild();
    HOST_CHECK_MSG(MonitorEvents == Before + 1, "a monitor that its source does not show: %u events", MonitorEvents - Before);
    HOST_CHECK(Adapter.OutputOrderInUse.Count == 2);
    Connect(0, FALSE);
    Connect(1, FALSE);
    Rebuild();
    HOST_CHECK_MSG(Adapter.OutputOrderInUse.Count == 0, "%u outputs are in use without a monitor", Adapter.OutputOrderInUse.Count);
    StopCard("no monitor");

    /* With every source off nothing is committed, and a monitor that comes or goes is announced all the same */
    StartCard(0, FALSE, 0);
    SetOffDesktop(7);
    Before = MonitorEvents;
    Rebuild();
    HOST_CHECK_MSG(MonitorEvents == Before, "all sources are off, nothing changed: %u events", MonitorEvents - Before);
    Connect(1, TRUE);
    Rebuild();
    HOST_CHECK_MSG(MonitorEvents == Before + 1, "a monitor comes while all sources are off: %u events", MonitorEvents - Before);
    HOST_CHECK_MSG(Adapter.OutputOrderInUse.Count == 2, "%u outputs are in use while all sources are off", Adapter.OutputOrderInUse.Count);
    Connect(0, FALSE);
    Connect(1, FALSE);
    Before = MonitorEvents;
    Rebuild();
    HOST_CHECK_MSG(MonitorEvents == Before + 1, "the monitors go while all sources are off: %u events", MonitorEvents - Before);
    StopCard("all sources off");

    HasRegistry = TRUE;
    RtlZeroMemory(&Registry, sizeof(Registry));
    StartCard(0, FALSE, 0);
    HOST_CHECK(Adapter.OutputOrdersLoaded && !Adapter.OutputOrdersChanged);
    (VOID)KeWaitForSingleObject(&Adapter.SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    Adapter.VidPnMutex.OwnerThread = NULL;

    /* What is loaded or unchanged needs no registry */
    OpenedKeys = 0;
    Allocations = HostPoolAllocations;
    DxgkDisplayLoadOutputOrders(&Adapter);
    DxgkDisplaySaveOutputOrders(&Adapter);
    HOST_CHECK_MSG(OpenedKeys == 0 && HostPoolAllocations == Allocations, "the registry is used for nothing");

    /* Without memory both are tried again */
    Adapter.OutputOrdersLoaded = FALSE;
    HostPoolFailAfter = 0;
    DxgkDisplayLoadOutputOrders(&Adapter);
    HOST_CHECK(!Adapter.OutputOrdersLoaded && OpenedKeys == 0);
    DxgkDisplayLoadOutputOrders(&Adapter);
    HOST_CHECK(Adapter.OutputOrdersLoaded && OpenedKeys == 1);
    Adapter.OutputOrders[0] = MakeOrder(2, TARGET_BASE, TARGET_BASE + 1, 0);
    Adapter.OutputOrdersChanged = TRUE;
    HostPoolFailAfter = 0;
    DxgkDisplaySaveOutputOrders(&Adapter);
    HOST_CHECK(Adapter.OutputOrdersChanged && Registry.Writes == 0);
    DxgkDisplaySaveOutputOrders(&Adapter);
    HOST_CHECK(!Adapter.OutputOrdersChanged && Registry.Writes == 1);

    /* A value that is too long is not one of ours: it is read once, and the next one replaces it */
    Registry.Size += sizeof(ULONG);
    Adapter.OutputOrdersLoaded = FALSE;
    DxgkDisplayLoadOutputOrders(&Adapter);
    HOST_CHECK_MSG(Adapter.OutputOrdersLoaded, "a value that is too long is read again and again");

    /* An adapter whose key has too long a name has no settings */
    for (Case = 0; Case < RTL_NUMBER_OF(LongKey) - 1; Case++)
        LongKey[Case] = L'a';
    RtlInitUnicodeString(&Adapter.DeviceRegistryPath, LongKey);
    Adapter.OutputOrdersLoaded = FALSE;
    OpenedKeys = 0;
    DxgkDisplayLoadOutputOrders(&Adapter);
    HOST_CHECK_MSG(!Adapter.OutputOrdersLoaded && OpenedKeys == 0, "a key that cannot be named was read");
    KeReleaseMutex(&Adapter.SharedPrimaryMutex, FALSE);
    StopCard("the limits of saved orders");
    HasRegistry = FALSE;
    Outputs = OUTPUTS;
}

/* What a source that is off the desktop lists, without a change to what is on */
static VOID
CheckOffDesktopModes(PCSTR Case, ULONG Source, ULONG Output)
{
    VIDEO_MODE_INFORMATION Modes[8];
    PDXGKP_VIDPN Before = Adapter.VidPn;
    ULONG Commits = TimingCalls, Paths = Before->NumPaths, Count = 0, Own = 0, Asked, i;

    HOST_CHECK_MSG(DxgkVidPnListsOffDesktopModes(&Adapter, Source), "%s, driver %d: source %u lists nothing", Case, Kind, Source);
    if (DxgkVidPnListsOffDesktopModes(&Adapter, Source))
    {
        HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, Source, NULL, 0, &Count, FALSE) == STATUS_SUCCESS && Count == 6);
        HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, Source, Modes, RTL_NUMBER_OF(Modes), &Count, FALSE) == STATUS_SUCCESS);
        for (i = 0; i < Count; i++)
            Own += Modes[i].VisScreenWidth == MonitorSize[Output].cx && Modes[i].VisScreenHeight == MonitorSize[Output].cy;
        HOST_CHECK_MSG(Count == 6 && Own == 2, "%s, driver %d: source %u lists %u modes, %u in the size of its monitor", Case, Kind,
                       Source, Count, Own);
    }
    Asked = Enumerations;
    (VOID)DxgkVidPnListsOffDesktopModes(&Adapter, Source);
    HOST_CHECK_MSG(Enumerations == Asked, "%s, driver %d: the driver is asked again without a change", Case, Kind);
    HOST_CHECK_MSG(Adapter.VidPn == Before && Before->NumPaths == Paths && TimingCalls == Commits,
                   "%s, driver %d: a query changed the outputs", Case, Kind);
}

/* The kept list of a source belongs to one monitor, and to what the others show */
static VOID
ForgetStaleModes(VOID)
{
    ULONG Off;

    Kind = AnySource;
    Outputs = CARD_OUTPUTS;
    for (Off = 0; Off < 2; Off++)
    {
        FirstTarget = 0;
        StartCard(0, FALSE, 0);
        Connect(1, TRUE);
        Rebuild();
        DxgkVidPnKeepOffDesktopModes(&Adapter, Off);
        SetOffDesktop(1L << Off);
        HOST_CHECK(DxgkVidPnListsOffDesktopModes(&Adapter, Off));

        /* The monitor leaves */
        Connect(Off, FALSE);
        Rebuild();
        if (Off == 0)
            CheckOffDesktopModes("the monitor that is left goes to the first source", 0, 1);
        else
            HOST_CHECK_MSG(!DxgkVidPnListsOffDesktopModes(&Adapter, Off), "source %u lists the modes of a monitor that left", Off);

        /* Another one comes, and the driver does not say what it can show */
        Connect(Off, TRUE);
        Rebuild();
        CheckOffDesktopModes("the monitor is back", Off, Off);
        Connect(Off, FALSE);
        Connect(Off, TRUE);
        Rebuild();
        RefusesQueries = TRUE;
        HOST_CHECK_MSG(!DxgkVidPnListsOffDesktopModes(&Adapter, Off), "source %u lists the modes of the monitor before", Off);
        RefusesQueries = FALSE;
        StopCard("a stale list");

        /* A third display goes off and on again: the driver is asked for what it allows then, once */
        StartCard(0, FALSE, 0);
        Connect(1, TRUE);
        Rebuild();
        Connect(2, TRUE);
        Rebuild();
        DxgkVidPnKeepOffDesktopModes(&Adapter, Off);
        SetOffDesktop(1L << Off);
        Enumerations = 0;
        CheckOffDesktopModes("only this one is off", Off, Off);
        HOST_CHECK(Enumerations == 0);
        SetOffDesktop((1L << Off) | 4);
        CheckOffDesktopModes("another one went off", Off, Off);
        HOST_CHECK_MSG(Enumerations != 0, "the driver is not asked again when another display goes off");
        SetOffDesktop(1L << Off);
        Enumerations = 0;
        CheckOffDesktopModes("another one is on again", Off, Off);
        HOST_CHECK_MSG(Enumerations != 0, "the driver is not asked again when another display is on again");

        /* Without memory the driver was not asked, so it has not refused */
        SetOffDesktop((1L << Off) | 4);
        DxgkVidPnForgetOffDesktopModes(&Adapter, Off);
        QueryFailure = STATUS_NO_MEMORY;
        HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, Off));
        QueryFailure = STATUS_SUCCESS;
        CheckOffDesktopModes("there is memory again", Off, Off);
        StopCard("another display");
    }
    Outputs = OUTPUTS;
}

/* A monitor that is off the desktop lists its modes, also when it was never on */
static VOID
ListModesOffDesktop(VOID)
{
    static const DRIVER_KIND Drivers[] = { AnySource, ListsOneOutput, TimesNextToFirst, PinnedPathOnly, FailsForSeveral };
    VIDEO_MODE_INFORMATION Modes[8];
    ULONG i, Off, Count, Own;

    Outputs = CARD_OUTPUTS;
    ChecksImportance = TRUE;
    for (i = 0; i < RTL_NUMBER_OF(Drivers); i++)
    {
        for (Off = 0; Off < 2; Off++)
        {
            Kind = AnySource;
            FirstTarget = Off ^ 1;
            StartCard(0, FALSE, 0);
            Connect(1, TRUE);
            Rebuild();
            SetOffDesktop(1L << Off);
            Kind = Drivers[i];
            CheckOffDesktopModes("never on", Off, Off);
            HOST_CHECK(OutputOf(Off ^ 1) == (Off ^ 1) && OutputOf(Off) == MAXULONG);

            /* Its monitor leaves and another output gets one: the source lists the modes of that one */
            Kind = AnySource;
            Connect(Off, FALSE);
            Connect(2, TRUE);
            Rebuild();
            SetOffDesktop(2);
            HOST_CHECK(OutputOf(0) == (Off ^ 1));
            Kind = Drivers[i];
            CheckOffDesktopModes("another monitor", 1, 2);
            StopCard("modes off the desktop");
        }
    }

    /* Two sources are off */
    Kind = AnySource;
    StartCard(0, FALSE, 0);
    Connect(1, TRUE);
    Rebuild();
    Connect(2, TRUE);
    Rebuild();
    SetOffDesktop(6);
    CheckOffDesktopModes("two are off", 1, 1);
    CheckOffDesktopModes("two are off", 2, 2);
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 0));
    SetOffDesktop(4);
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    CheckOffDesktopModes("one is on again", 2, 2);

    /* Between a monitor change and its rebuild the list stays, and the driver is asked after the rebuild */
    Connect(2, FALSE);
    Enumerations = 0;
    HOST_CHECK(DxgkVidPnListsOffDesktopModes(&Adapter, 2));
    HOST_CHECK_MSG(Enumerations == 0, "the driver is asked %u times for outputs that are not known yet", Enumerations);
    Connect(2, TRUE);
    HOST_CHECK(DxgkVidPnListsOffDesktopModes(&Adapter, 2));
    HOST_CHECK_MSG(Enumerations == 0, "the driver is asked %u times for outputs that are not known yet", Enumerations);
    Rebuild();
    CheckOffDesktopModes("after the rebuild", 2, 2);
    HOST_CHECK(Enumerations != 0);

    /* A list of another output is not used */
    Adapter.OffDesktopModeCaches[2]->TargetId = TARGET_BASE + 1;
    Enumerations = 0;
    CheckOffDesktopModes("the list of another output", 2, 2);
    HOST_CHECK(Enumerations != 0);

    /* Without a monitor there is nothing to ask for */
    Connect(2, FALSE);
    Rebuild();
    DxgkVidPnForgetOffDesktopModes(&Adapter, 2);
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 2));
    StopCard("two are off");

    /* The modes from when the source was on stay when the driver cannot be asked, and are used while nothing changed */
    StartCard(0, FALSE, 0);
    Connect(1, TRUE);
    Rebuild();
    DxgkVidPnKeepOffDesktopModes(&Adapter, 1);
    SetOffDesktop(2);
    Enumerations = 0;
    CheckOffDesktopModes("was on", 1, 1);
    HOST_CHECK_MSG(Enumerations == 0, "the driver is asked %u times for modes that are known", Enumerations);
    Connect(2, TRUE);
    Rebuild();
    RefusesQueries = TRUE;
    HOST_CHECK(DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, 1, Modes, RTL_NUMBER_OF(Modes), &Count, FALSE) == STATUS_SUCCESS && Count == 6);
    DxgkVidPnForgetOffDesktopModes(&Adapter, 1);
    Enumerations = 0;
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    HOST_CHECK_MSG(Enumerations == 0, "a driver that refused is asked %u times again", Enumerations);
    RefusesQueries = FALSE;
    Rebuild();
    CheckOffDesktopModes("the driver answers again", 1, 1);
    StopCard("a driver that does not answer");

    /* The first display of a card is asked for as the card */
    StartCard(0, FALSE, 0);
    Connect(1, TRUE);
    Rebuild();
    SetOffDesktop(1);
    HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, D3DDDI_ID_ALL, Modes, RTL_NUMBER_OF(Modes), &Count, FALSE) == STATUS_SUCCESS);
    for (i = 0, Own = 0; i < Count; i++)
        Own += Modes[i].VisScreenWidth == MonitorSize[0].cx && Modes[i].VisScreenHeight == MonitorSize[0].cy;
    HOST_CHECK_MSG(Count == 6 && Own == 2, "the first display lists %u modes, %u in the size of its monitor", Count, Own);
    SetOffDesktop(0);
    HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, D3DDDI_ID_ALL, Modes, RTL_NUMBER_OF(Modes), &Count, FALSE) == STATUS_SUCCESS && Count == 6);

    /* What a display could show depends on the modes of the others, a refusal as well */
    SetOffDesktop(2);
    CheckOffDesktopModes("before a mode change", 1, 1);
    HOST_CHECK(SetMode(0, 800, 60) == STATUS_SUCCESS);
    Enumerations = 0;
    HOST_CHECK(DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    HOST_CHECK_MSG(Enumerations != 0, "the driver is not asked again after a mode change");
    CheckOffDesktopModes("after a mode change", 1, 1);
    DxgkVidPnForgetOffDesktopModes(&Adapter, 1);
    RefusesQueries = TRUE;
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    RefusesQueries = FALSE;
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    HOST_CHECK(SetMode(0, 640, 60) == STATUS_SUCCESS);
    CheckOffDesktopModes("refused before a mode change", 1, 1);
    StopCard("the modes of the other displays");
    ChecksImportance = FALSE;
    Outputs = OUTPUTS;
}

/* The parts of a query for a source that is off, for answers the drivers above do not give */
static VOID
QueryOffDesktopParts(VOID)
{
    static const NTSTATUS NoAnswer[] = { STATUS_DELETE_PENDING, STATUS_RETRY, STATUS_INSUFFICIENT_RESOURCES, STATUS_NO_MEMORY };
    static DXGKP_HOTPLUG_MONITOR_SNAPSHOT Snapshot;
    VIDEO_MODE_INFORMATION Modes[8];
    ULONG64 Sequences[DXGKRNL_MAX_SOURCE_PRIMARIES] = { 0 };
    D3DKMDT_VIDPN_PRESENT_PATH Path;
    DXGKP_DISPLAY_MODE_CACHE *Cache, *Kept;
    PDXGKP_VIDPN Current, Extended;
    PVOID Set;
    SIZE_T Paths;
    ULONG Count, i, Own, Refused, Failed, Blocks;
    BOOLEAN Lists;

    /* A monitor has the connection of its own output */
    Snapshot.Connected = TRUE;
    Snapshot.ChildUid = 5;
    Snapshot.ChildConnectSequence = 7;
    Snapshot.ExtraCount = 1;
    Snapshot.Extra[0].ChildUid = 6;
    Snapshot.Extra[0].ChildConnectSequence = 8;
    Snapshot.Extra[1].ChildUid = 9;
    Snapshot.Extra[1].ChildConnectSequence = 10;
    HOST_CHECK(DxgkpSnapshotConnectSequence(&Snapshot, 5) == 7);
    HOST_CHECK(DxgkpSnapshotConnectSequence(&Snapshot, 6) == 8);
    HOST_CHECK(DxgkpSnapshotConnectSequence(&Snapshot, 9) == 0);
    HOST_CHECK(DxgkpSnapshotConnectSequence(&Snapshot, 4) == 0);
    Snapshot.Connected = FALSE;
    HOST_CHECK(DxgkpSnapshotConnectSequence(&Snapshot, 5) == 0);
    HOST_CHECK(DxgkpSnapshotConnectSequence(&Snapshot, 6) == 0);

    /* The first scaling that the driver supports is pinned */
    for (i = 0; i < 16; i++)
    {
        RtlZeroMemory(&Path, sizeof(Path));
        Path.ContentTransformation.Scaling = D3DKMDT_VPPS_UNPINNED;
        Path.ContentTransformation.ScalingSupport.Identity = (i & 1) != 0;
        Path.ContentTransformation.ScalingSupport.Centered = (i & 2) != 0;
        Path.ContentTransformation.ScalingSupport.Stretched = (i & 4) != 0;
        Path.ContentTransformation.ScalingSupport.AspectRatioCenteredMax = (i & 8) != 0;
        DxgkpPinOffDesktopPath(&Path);
        HOST_CHECK_MSG(Path.ContentTransformation.Scaling == ((i & 1) ? D3DKMDT_VPPS_IDENTITY : (i & 2) ? D3DKMDT_VPPS_CENTERED :
                                                              (i & 4) ? D3DKMDT_VPPS_STRETCHED :
                                                              (i & 8) ? D3DKMDT_VPPS_ASPECTRATIOCENTEREDMAX : D3DKMDT_VPPS_UNPINNED),
                       "scalings %x: %d is pinned", i, Path.ContentTransformation.Scaling);
    }

    Kind = AnySource;
    Outputs = CARD_OUTPUTS;
    FirstTarget = 0;
    StartCard(0, FALSE, 0);
    Connect(1, TRUE);
    Rebuild();
    SetOffDesktop(2);
    (VOID)KeWaitForSingleObject(&Adapter.SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);

    /* The output joins the topology without a mode of before; one that is in use or not there does not */
    Current = Adapter.VidPn;
    Paths = Current->NumPaths;
    HOST_CHECK(Paths == 1);
    Current->SourceModeSets[1]->PinnedModeId = Current->TargetModeSets[1]->PinnedModeId = 3;
    HOST_CHECK(DxgkpAddOffDesktopPath(&Adapter, Current, 1, &Extended) == STATUS_SUCCESS && Extended != NULL);
    HOST_CHECK(Extended->NumPaths == 2 && Extended->Paths[1].VidPnSourceId == 1 && Extended->Paths[1].VidPnTargetId == TARGET_BASE + 1);
    HOST_CHECK(Extended->Paths[1].ContentTransformation.Scaling == D3DKMDT_VPPS_UNPINNED);
    HOST_CHECK(!Extended->Paths[1].ContentTransformation.ScalingSupport.Identity);
    HOST_CHECK(Extended->SourceModeSets[1]->PinnedModeId == (UINT)-1 && Extended->TargetModeSets[1]->PinnedModeId == (UINT)-1);
    DxgkVidPnDestroy((D3DKMDT_HVIDPN)Extended);
    Current->SourceModeSets[1]->PinnedModeId = Current->TargetModeSets[1]->PinnedModeId = (UINT)-1;
#define CHECK_REFUSED(Case) \
    Extended = Current; \
    HOST_CHECK_MSG(DxgkpAddOffDesktopPath(&Adapter, Current, 1, &Extended) == STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY && Extended == NULL, Case)
    Adapter.OffDesktopTargets[1] = TARGET_BASE + 100;
    CHECK_REFUSED("an output that is not there");
    HOST_CHECK(DxgkpEnsureDisplayModeCacheLocked(&Adapter, 1, TRUE, &Cache) == STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY && Cache == NULL);
    Adapter.OffDesktopTargets[1] = TARGET_BASE;
    CHECK_REFUSED("the output of another source");
    Adapter.OffDesktopTargets[1] = TARGET_BASE + 1;
    Current->Paths[0].VidPnSourceId = 1;
    CHECK_REFUSED("a source that has an output");
    Current->Paths[0].VidPnSourceId = 0;
    for (i = 1; i < DXGKP_MAX_PATHS; i++)
    {
        Current->Paths[i] = Current->Paths[0];
        Current->Paths[i].VidPnSourceId = Current->Paths[i].VidPnTargetId = 1000 + i;
    }
    Current->NumPaths = DXGKP_MAX_PATHS;
    CHECK_REFUSED("no room for a path");
    Current->NumPaths = Paths;
    i = Current->NumSources;
    Current->NumSources = 1;
    CHECK_REFUSED("a source that the topology does not have");
    Current->NumSources = i;
    Set = Current->SourceModeSets[1];
    Current->SourceModeSets[1] = NULL;
    CHECK_REFUSED("no modes of the source");
    Current->SourceModeSets[1] = Set;
    Set = Current->TargetModeSets[1];
    Current->TargetModeSets[1] = NULL;
    CHECK_REFUSED("no modes of the output");
    Current->TargetModeSets[1] = Set;
#undef CHECK_REFUSED

    /* A list goes with its connection, and is asked for again once other sources went on or off */
    HOST_CHECK(DxgkpEnsureDisplayModeCacheLocked(&Adapter, 1, TRUE, &Kept) == STATUS_SUCCESS);
    HOST_CHECK(Kept == Adapter.OffDesktopModeCaches[1]);
    Sequences[1] = Adapter.SourceConnectSequences[1];
    HOST_CHECK(Sequences[1] != 0);
    Kept->HotPlugGeneration = 50;
    Adapter.OffDesktopRebuiltMask = 0;
    DxgkpRenewOffDesktopModesLocked(&Adapter, Sequences, 2);
    HOST_CHECK_MSG(Kept->HotPlugGeneration == 50, "the list is old because its own source went off");
    DxgkpRenewOffDesktopModesLocked(&Adapter, Sequences, 2);
    HOST_CHECK_MSG(Kept->HotPlugGeneration == 50, "the list is old although nothing went on or off");
    DxgkpRenewOffDesktopModesLocked(&Adapter, Sequences, 6);
    HOST_CHECK_MSG(Kept->HotPlugGeneration == -1, "the list stays although another source went off");
    Kept->HotPlugGeneration = 50;
    DxgkpRenewOffDesktopModesLocked(&Adapter, Sequences, 2);
    HOST_CHECK_MSG(Kept->HotPlugGeneration == -1, "the list stays although another source went on");
    Kept->HotPlugGeneration = 50;
    Adapter.OffDesktopRebuiltMask = 0;
    DxgkpRenewOffDesktopModesLocked(&Adapter, Sequences, 6);
    HOST_CHECK_MSG(Kept->HotPlugGeneration == -1, "the list stays although another source went off with this one");

    /* The lists of when a source was on are not those of a source that is off */
    Adapter.OffDesktopModeCaches[1] = NULL;
    Kept->HotPlugGeneration = Adapter.HotPlugGeneration;
    Adapter.SourceModeCaches[1] = Kept;
    HOST_CHECK(DxgkpEnsureDisplayModeCacheLocked(&Adapter, 1, TRUE, &Cache) == STATUS_SUCCESS && Cache != Kept);
    Adapter.SourceModeCaches[1] = NULL;
    HOST_CHECK(Cache == Adapter.OffDesktopModeCaches[1]);
    Adapter.OffDesktopModeCaches[1] = NULL;
    DxgkpFreeDisplayModeCache(Cache);
    Set = Adapter.DisplayModeCache;
    Adapter.DisplayModeCache = Kept;
    HOST_CHECK(DxgkpEnsureDisplayModeCacheLocked(&Adapter, 1, TRUE, &Cache) == STATUS_SUCCESS && Cache != Kept);
    HOST_CHECK(Adapter.DisplayModeCache == Kept);
    Adapter.DisplayModeCache = Set;

    /* A list without a connection goes */
    Adapter.SourceConnectSequences[1] = 0;
    RtlZeroMemory(Sequences, sizeof(Sequences));
    DxgkpFreeDisplayModeCache(Adapter.OffDesktopModeCaches[1]);
    Adapter.OffDesktopModeCaches[1] = Kept;
    DxgkpRenewOffDesktopModesLocked(&Adapter, Sequences, 2);
    HOST_CHECK_MSG(Adapter.OffDesktopModeCaches[1] == NULL, "a list stays without a connection");
    KeReleaseMutex(&Adapter.SharedPrimaryMutex, FALSE);
    StopCard("the parts of a query");

    /* An answer that says nothing about the modes is no refusal */
    StartCard(0, FALSE, 0);
    Connect(1, TRUE);
    Rebuild();
    SetOffDesktop(2);
    for (i = 0; i < RTL_NUMBER_OF(NoAnswer); i++)
    {
        QueryFailure = NoAnswer[i];
        HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 1));
        HOST_CHECK_MSG(!(Adapter.OffDesktopRefusedMask & 2), "0x%08X is taken for a refusal", NoAnswer[i]);
        QueryFailure = STATUS_SUCCESS;
        CheckOffDesktopModes("the driver can be asked again", 1, 1);
        DxgkVidPnForgetOffDesktopModes(&Adapter, 1);
    }

    /* A card that goes is not asked for the output alone, one that refuses several outputs is */
    Enumerations = 0;
    QueryFailure = STATUS_DELETE_PENDING;
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    QueryFailure = STATUS_SUCCESS;
    HOST_CHECK_MSG(Enumerations == 1, "a card that goes is asked %u times", Enumerations);
    Enumerations = 0;
    RefusesQueries = TRUE;
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    RefusesQueries = FALSE;
    Refused = Enumerations;
    HOST_CHECK_MSG(Refused == 2, "a driver that refuses is asked %u times", Refused);
    Adapter.OffDesktopRefusedMask = 0;

    /* A list that ends in a failure is not used */
    FailsAfterListing = TRUE;
    HOST_CHECK_MSG(!DxgkVidPnListsOffDesktopModes(&Adapter, 1), "a list that the driver did not finish is used");
    FailsAfterListing = FALSE;
    Adapter.OffDesktopRefusedMask = 0;

    /* A query that runs out of memory at any point changes nothing, and works the next time */
    for (Failed = 0, Lists = FALSE; !Lists && Failed < 200; Failed++)
    {
        Blocks = HostPoolAllocations - HostPoolFrees;
        HostPoolFailAfter = (LONG)Failed;
        Lists = DxgkVidPnListsOffDesktopModes(&Adapter, 1);
        if (Lists)
            break;
        HOST_CHECK_MSG(HostPoolFailAfter == -1, "allocation %u: nothing is listed although there is memory", Failed);
        HOST_CHECK_MSG(!(Adapter.OffDesktopRefusedMask & 2), "allocation %u: a lack of memory is taken for a refusal", Failed);
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Blocks, "allocation %u: %d blocks are left", Failed,
                       (int)(HostPoolAllocations - HostPoolFrees - Blocks));
    }
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Lists && Failed > 3, "%u allocations failed", Failed);

    /* A source that is on again is not asked for as one that is off, also before the rebuild */
    CheckOffDesktopModes("off", 1, 1);
    Adapter.OffDesktopSourceMask = 0;
    Enumerations = 0;
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    HOST_CHECK_MSG(Enumerations == 0, "a source that is on is asked for as one that is off");
    Adapter.OffDesktopSourceMask = 2;

    /* The card stands for its first display. While that is on, another one that is off answers only when the driver does not */
    HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, D3DDDI_ID_ALL, Modes, RTL_NUMBER_OF(Modes), &Count, FALSE) == STATUS_SUCCESS);
    for (i = 0, Own = 0; i < Count; i++)
        Own += Modes[i].VisScreenWidth == MonitorSize[0].cx && Modes[i].VisScreenHeight == MonitorSize[0].cy;
    HOST_CHECK_MSG(Count == 6 && Own == 2, "the card lists %u modes, %u in the size of its first monitor", Count, Own);
    HOST_CHECK(Adapter.DisplayModeCache != NULL);
    Adapter.DisplayModeCache->HotPlugGeneration--;
    Enumerations = 0;
    HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, D3DDDI_ID_ALL, NULL, 0, &Count, FALSE) == STATUS_SUCCESS && Count == 6);
    HOST_CHECK_MSG(Enumerations != 0, "an old list is used");
    Adapter.DisplayModeCache->HotPlugGeneration--;
    RefusesQueries = TRUE;
    HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, D3DDDI_ID_ALL, Modes, RTL_NUMBER_OF(Modes), &Count, FALSE) == STATUS_SUCCESS);
    for (i = 0, Own = 0; i < Count; i++)
        Own += Modes[i].VisScreenWidth == MonitorSize[1].cx && Modes[i].VisScreenHeight == MonitorSize[1].cy;
    HOST_CHECK_MSG(Count == 6 && Own == 2, "the card lists %u modes, %u in the size of the monitor that is off", Count, Own);
    RefusesQueries = FALSE;

    /* The first display is off and nothing is known about it: the card lists what is on */
    SetOffDesktop(1);
    DxgkVidPnForgetOffDesktopModes(&Adapter, 0);
    QueryFailure = STATUS_NO_MEMORY;
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 0));
    HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, D3DDDI_ID_ALL, NULL, 0, &Count, FALSE) != STATUS_SUCCESS);
    QueryFailure = STATUS_SUCCESS;

    /* A card that stops has no outputs to ask for */
    DxgkVidPnForgetOffDesktopModes(&Adapter, D3DDDI_ID_ALL);
    Enumerations = 0;
    HOST_CHECK(!DxgkVidPnListsOffDesktopModes(&Adapter, 0) && !DxgkVidPnListsOffDesktopModes(&Adapter, 1));
    HOST_CHECK_MSG(Enumerations == 0, "a card that stops is asked for its modes");
    StopCard("answers of the driver");

    /* For a source that is on, the failure of the driver counts */
    StartCard(0, FALSE, 0);
    Connect(1, TRUE);
    Rebuild();
    Kind = FailsForSeveral;
    (VOID)KeWaitForSingleObject(&Adapter.SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    DxgkpFreeSourceModeCachesLocked(&Adapter);
    HOST_CHECK(DxgkpEnsureDisplayModeCacheLocked(&Adapter, 1, FALSE, &Cache) == PinnedAnswer && Cache == NULL);
    KeReleaseMutex(&Adapter.SharedPrimaryMutex, FALSE);
    Kind = AnySource;
    StopCard("a source that is on");
    Outputs = OUTPUTS;
}

/* The rate of the desktop in use, and the ones listed for its size */
static VOID
CheckRates(PCSTR Case, D3DKMDT_2DREGION Size, ULONG Rate)
{
    VIDEO_MODE_INFORMATION Modes[64];
    D3DKMT_CURRENTDISPLAYMODE Current;
    ULONG i, Count = 0, Own = 0;

    RtlZeroMemory(&Current, sizeof(Current));
    HOST_CHECK(DxgkVidPnQueryCurrentDisplayMode(&Adapter, &Current) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Current.DisplayMode.Width == Size.cx && Current.DisplayMode.Height == Size.cy &&
                   Current.DisplayMode.IntegerRefreshRate == Rate, "%s, driver %d: %ux%u at %u is in use, expected %ux%u at %u",
                   Case, Kind, Current.DisplayMode.Width, Current.DisplayMode.Height, Current.DisplayMode.IntegerRefreshRate,
                   Size.cx, Size.cy, Rate);
    HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, 0, Modes, RTL_NUMBER_OF(Modes), &Count, FALSE) == STATUS_SUCCESS);
    for (i = 0; i < Count && i < RTL_NUMBER_OF(Modes); i++)
    {
        if (Modes[i].VisScreenWidth != Size.cx || Modes[i].VisScreenHeight != Size.cy)
            continue;
        Own++;
        HOST_CHECK_MSG(Modes[i].Frequency == Rate, "%s, driver %d: %ux%u is listed at %u, expected %u", Case, Kind, Size.cx, Size.cy,
                       Modes[i].Frequency, Rate);
    }
    HOST_CHECK_MSG(Own != 0, "%s, driver %d: the size in use is not listed", Case, Kind);
}

/* The output has the timing of its monitor alone, as before the driver is asked */
static VOID
SeedMonitorMode(VOID)
{
    PDXGKP_VIDPN_TARGET_MODESET Set = ((PDXGKP_VIDPN)Adapter.VidPn)->TargetModeSets[0];

    RtlZeroMemory(&Set->Modes[0], sizeof(Set->Modes[0]));
    SetTiming(&Set->Modes[0].VideoSignalInfo, MonitorSize[0], 75);
    Set->NumModes = Set->NextModeId = 1;
    Set->PinnedModeId = (UINT)-1;
}

static NTSTATUS
CommitDesktop(VOID)
{
    NTSTATUS Status;

    (VOID)KeWaitForSingleObject(&Adapter.SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    Status = DxgkpDisplayCommitVidPnWhileSharedPrimaryLocked(&Adapter);
    KeReleaseMutex(&Adapter.SharedPrimaryMutex, FALSE);
    return Status;
}

/* What D3DKMTQueryAdapterInfo reports for the mode in use */
static VOID
CheckReportedRate(PCSTR Case, UINT Numerator, UINT Denominator, UINT Integer)
{
    D3DKMT_CURRENTDISPLAYMODE Current;

    RtlZeroMemory(&Current, sizeof(Current));
    HOST_CHECK(DxgkVidPnQueryReportedDisplayMode(&Adapter, &Current) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Current.DisplayMode.RefreshRate.Numerator == Numerator && Current.DisplayMode.RefreshRate.Denominator == Denominator &&
                   Current.DisplayMode.IntegerRefreshRate == Integer, "%s: %u/%u, %u is reported", Case,
                   Current.DisplayMode.RefreshRate.Numerator, Current.DisplayMode.RefreshRate.Denominator,
                   Current.DisplayMode.IntegerRefreshRate);
}

/* The rate saved for a monitor that arrives for the first time, as measured on Windows 11 */
static VOID
NewMonitorRates(VOID)
{
    static const struct { UINT Wanted, First, Second, Preferred, Saved; } Cases[] =
    {
        { 75, 60, 90, 0, 90 }, { 75, 90, 60, 0, 90 }, { 75, 60, 89, 0, 89 }, { 75, 60, 76, 0, 76 }, { 75, 76, 60, 0, 76 },
        { 75, 70, 80, 0, 80 }, { 75, 80, 70, 0, 80 }, { 75, 100, 120, 0, 120 }, { 75, 30, 50, 0, 50 },
        { 75, 75, 90, 0, 75 }, { 75, 90, 75, 0, 75 },
        { 75, 60, 90, 1, 60 }, { 75, 90, 60, 2, 60 }, { 75, 60, 75, 1, 60 }, { 75, 90, 60, 1, 90 },
    };
    ULONG Width, Height, Rate, i;

    Kind = AnySource;
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        MonitorRate = Cases[i].Wanted;
        OwnRates[0] = Cases[i].First;
        OwnRates[1] = Cases[i].Second;
        PreferredOwnRate = Cases[i].Preferred;
        StartCard(0, FALSE, 0);
        HOST_CHECK(DxgkVidPnQueryMonitorPreferredMode(&Adapter, &Width, &Height, &Rate));
        HOST_CHECK_MSG(Width == MonitorSize[0].cx && Height == MonitorSize[0].cy && Rate == Cases[i].Saved,
                       "for %u Hz, with %u and %u Hz and mode %u preferred, %ux%u at %u is saved, expected %u", Cases[i].Wanted,
                       Cases[i].First, Cases[i].Second, Cases[i].Preferred, Width, Height, Rate, Cases[i].Saved);
        StopCard("a new monitor");
    }
    OwnRates[0] = OwnRates[1] = PreferredOwnRate = 0;
}

/* A display-only driver that names no refresh rate decides that none is known, whatever the monitor asks for */
static VOID
DisplayOnlyRates(VOID)
{
    const D3DKMDT_2DREGION Small = { 640, 480 };
    D3DKMT_CURRENTDISPLAYMODE Current;
    VIDEO_MODE_INFORMATION Mode;
    ULONG Width, Height, Rate, Count, i;

    MonitorRate = 75;
    Outputs = 1;
    DisplayOnly = TRUE;

    Kind = NamesNoRates;
    StartCard(0, FALSE, 0);
    CheckRates("the start", MonitorSize[0], 64);
    CheckReportedRate("the start", D3DKMDT_FREQUENCY_NOTSPECIFIED, D3DKMDT_FREQUENCY_NOTSPECIFIED, 1);
    HOST_CHECK(DxgkVidPnQueryMonitorPreferredMode(&Adapter, &Width, &Height, &Rate));
    HOST_CHECK_MSG(Width == MonitorSize[0].cx && Height == MonitorSize[0].cy && Rate == 64, "%ux%u at %u is saved", Width, Height, Rate);

    /* The driver times the size in use alone */
    HOST_CHECK(SetMode(0, Small.cx, 64) == STATUS_SUCCESS);
    CheckRates("a smaller size", Small, 64);
    HOST_CHECK(DxgkVidPnQueryMonitorPreferredMode(&Adapter, &Width, &Height, &Rate));
    HOST_CHECK_MSG(Width == MonitorSize[0].cx && Height == MonitorSize[0].cy && Rate == 64, "from a smaller size, %ux%u at %u is saved",
                   Width, Height, Rate);
    HOST_CHECK(SetMode(0, MonitorSize[0].cx, 64) == STATUS_SUCCESS);
    CheckRates("the way back", MonitorSize[0], 64);
    StopCard("a driver without rates");

    /* A query that fails leaves the modes for the next one */
    StartCard(0, FALSE, 0);
    Kind = ListsNoTimings;
    QueryFailure = STATUS_NO_MEMORY;
    Adapter.VidPnCommitted = FALSE;
    SeedMonitorMode();
    HOST_CHECK(CommitDesktop() == STATUS_NO_MEMORY);
    QueryFailure = STATUS_SUCCESS;
    HOST_CHECK(CommitDesktop() == STATUS_SUCCESS);
    RtlZeroMemory(&Current, sizeof(Current));
    HOST_CHECK(DxgkVidPnQueryCurrentDisplayMode(&Adapter, &Current) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Current.DisplayMode.IntegerRefreshRate == 75, "after a failed query, the rate %u is in use",
                   Current.DisplayMode.IntegerRefreshRate);
    StopCard("a failed query");

    /* The rate that a driver names is not replaced */
    Kind = AnySource;
    StartCard(0, FALSE, 0);
    RtlZeroMemory(&Current, sizeof(Current));
    HOST_CHECK(DxgkVidPnQueryCurrentDisplayMode(&Adapter, &Current) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Current.DisplayMode.Width == MonitorSize[0].cx && Current.DisplayMode.IntegerRefreshRate == 60,
                   "with named rates, %u wide at %u is in use", Current.DisplayMode.Width, Current.DisplayMode.IntegerRefreshRate);
    HOST_CHECK(DxgkVidPnQueryMonitorPreferredMode(&Adapter, &Width, &Height, &Rate));
    HOST_CHECK_MSG(Rate == 60, "with named rates, %u is saved", Rate);
    CheckReportedRate("with named rates", 60, 1, 60);
    StopCard("a driver with rates");
    NewMonitorRates();
    MonitorRate = 75;
    Kind = NamesNoRates;

    /* With two monitors of different sizes, each output gets what the driver lists for it */
    Outputs = OUTPUTS;
    StartCard(0, TRUE, 0);
    HOST_CHECK(OutputOf(0) < OUTPUTS && OutputOf(1) == (OutputOf(0) ^ 1));
    CheckRates("two monitors", MonitorSize[OutputOf(0)], 64);
    for (i = 0; i < OUTPUTS; i++)
    {
        HOST_CHECK(DxgkVidPnQueryVideoModes(&Adapter, i, &Mode, 1, &Count, TRUE) == STATUS_SUCCESS && Count == 1);
        HOST_CHECK_MSG(Mode.VisScreenWidth == MonitorSize[OutputOf(i)].cx && Mode.VisScreenHeight == MonitorSize[OutputOf(i)].cy &&
                       Mode.Frequency == 64, "source %u of two is in use as %ux%u at %u", i, Mode.VisScreenWidth, Mode.VisScreenHeight, Mode.Frequency);
    }
    StopCard("two monitors without rates");
    Outputs = 1;

    /* A driver that lists no timing at all gets the one of the monitor */
    Kind = ListsNoTimings;
    StartCard(0, FALSE, 0);
    RtlZeroMemory(&Current, sizeof(Current));
    HOST_CHECK(DxgkVidPnQueryCurrentDisplayMode(&Adapter, &Current) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Current.DisplayMode.IntegerRefreshRate == 74, "without timings, the rate %u is in use",
                   Current.DisplayMode.IntegerRefreshRate);
    StopCard("a driver without timings");

    /* The firmware set the mode of a basic display */
    BasicDisplay = TRUE;
    StartCard(0, FALSE, 0);
    RtlZeroMemory(&Current, sizeof(Current));
    HOST_CHECK(DxgkVidPnQueryCurrentDisplayMode(&Adapter, &Current) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Current.DisplayMode.IntegerRefreshRate == 64, "on a basic display, the rate %u is in use",
                   Current.DisplayMode.IntegerRefreshRate);
    StopCard("a basic display");
    BasicDisplay = FALSE;

    Kind = AnySource;
    DisplayOnly = FALSE;
    Outputs = OUTPUTS;
    MonitorRate = 60;
}

int
main(void)
{
    ULONG First;

    DisplayOnlyRates();

    PinFitting();
    ListDisplayModes();
    SetModes();
    TurnOutputs();
    SetFormats();
    LostLinks();
    KeepOutputs();
    RestartWithOutputs();
    ThreeOutputs();
    KeepOutputsInUse();
    AnnounceLostOutput();
    RebuildWhileRemoved();
    OutputOrderRules();
    OutputOrderLimits();
    ListModesOffDesktop();
    ForgetStaleModes();
    QueryOffDesktopParts();
    for (Kind = ListsOneOutput; Kind <= AnySource; Kind++)
    {
        for (Rasters = PlainFirst; Rasters <= BlankedOnly; Rasters++)
            Changes();
        Rasters = PlainFirst;
        Run("small and large monitor", Kind, 0, 2, FALSE, TRUE);
        Run("large and small monitor", Kind, 1, 2, FALSE, TRUE);
        Run("small and large monitor, pinned paths", Kind, 0, 2, TRUE, TRUE);
        Run("large and small monitor, pinned paths", Kind, 1, 2, TRUE, TRUE);
        Run("small monitor alone", Kind, 0, 1, FALSE, TRUE);
        Run("large monitor alone", Kind, 1, 1, FALSE, TRUE);
        Run("two monitors of unknown size", Kind, 0, 2, FALSE, FALSE);
    }
    for (First = 0; First < OUTPUTS; First++)
    {
        Run("second output refused", OneOutput, First, 2, FALSE, TRUE);
        PinnedAnswer = STATUS_DELETE_PENDING;
        Run("adapter going away", FailsWithPinnedTarget, First, 2, FALSE, TRUE);
        PinnedAnswer = STATUS_DEVICE_REMOVED;
        Run("adapter gone", FailsWithPinnedTarget, First, 2, FALSE, TRUE);
        PinnedAnswer = STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
    }
    Portrait = TRUE;
    Run("two turned monitors", AnySource, 0, 2, FALSE, TRUE);
    HOST_CHECK_MSG(TimedOutput[0].Scaling == D3DKMDT_VPPS_IDENTITY && TimedOutput[1].Scaling == D3DKMDT_VPPS_IDENTITY,
                   "a source as large as its turned output is scaled, %d and %d", TimedOutput[0].Scaling, TimedOutput[1].Scaling);
    Run("two turned monitors of unknown size", ListsOneOutput, 0, 2, FALSE, FALSE);
    Run("two turned monitors of unknown size", PinnedPathOnly, 0, 2, FALSE, FALSE);
    return HOST_CHECK_DONE();
}
