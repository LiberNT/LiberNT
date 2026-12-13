/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display-only test miniport with one source, one connected monitor and one 1024x768 mode
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <windef.h>
#include <dispmprt.h>

#define MODE_WIDTH  1024
#define MODE_HEIGHT 768

DRIVER_INITIALIZE DriverEntry;

static PKEVENT AdapterRemoved;
static HANDLE AdapterRemovedHandle;
static DXGKRNL_INTERFACE Dxgk;
static ULONG MiniportContext;

static NTSTATUS APIENTRY MpAddDevice(_In_ PDEVICE_OBJECT PhysicalDeviceObject, _Out_ PVOID *MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);

    *MiniportDeviceContext = &MiniportContext;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpStartDevice(_In_ PVOID MiniportDeviceContext, _In_ PDXGK_START_INFO DxgkStartInfo,
                                       _In_ PDXGKRNL_INTERFACE DxgkInterface, _Out_ PULONG NumberOfVideoPresentSources,
                                       _Out_ PULONG NumberOfChildren)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(DxgkStartInfo);

    Dxgk = *DxgkInterface;
    *NumberOfVideoPresentSources = 1;
    *NumberOfChildren = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpStopDevice(_In_ PVOID MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpRemoveDevice(_In_ PVOID MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);

    if (AdapterRemoved)
        KeSetEvent(AdapterRemoved, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpDispatchIoRequest(_In_ PVOID MiniportDeviceContext, _In_ ULONG VidPnSourceId,
                                             _In_ PVIDEO_REQUEST_PACKET VideoRequestPacket)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(VidPnSourceId);
    UNREFERENCED_PARAMETER(VideoRequestPacket);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY MpQueryChildRelations(_In_ PVOID MiniportDeviceContext,
                                               _Out_ PDXGK_CHILD_DESCRIPTOR ChildRelations,
                                               _In_ ULONG ChildRelationsSize)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);

    if (ChildRelationsSize < sizeof(DXGK_CHILD_DESCRIPTOR))
        return STATUS_BUFFER_TOO_SMALL;
    ChildRelations[0].ChildDeviceType = TypeVideoOutput;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.InterfaceTechnology = D3DKMDT_VOT_OTHER;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.MonitorOrientationAwareness = D3DKMDT_MOA_NONE;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.SupportsSdtvModes = FALSE;
    ChildRelations[0].ChildCapabilities.HpdAwareness = HpdAwarenessInterruptible;
    ChildRelations[0].AcpiUid = 0;
    ChildRelations[0].ChildUid = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpQueryChildStatus(_In_ PVOID MiniportDeviceContext, _Inout_ PDXGK_CHILD_STATUS ChildStatus,
                                            _In_ BOOLEAN NonDestructiveOnly)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(NonDestructiveOnly);

    if (ChildStatus->ChildUid != 0)
        return STATUS_INVALID_PARAMETER;
    switch (ChildStatus->Type)
    {
        case StatusConnection:
            ChildStatus->HotPlug.Connected = TRUE;
            return STATUS_SUCCESS;
        case StatusRotation:
            ChildStatus->Rotation.Angle = 0;
            return STATUS_SUCCESS;
        default:
            return STATUS_NOT_SUPPORTED;
    }
}

static NTSTATUS APIENTRY MpQueryDeviceDescriptor(_In_ PVOID MiniportDeviceContext, _In_ ULONG ChildUid,
                                                 _Inout_ PDXGK_DEVICE_DESCRIPTOR DeviceDescriptor)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(ChildUid);
    UNREFERENCED_PARAMETER(DeviceDescriptor);
    return STATUS_MONITOR_NO_MORE_DESCRIPTOR_DATA;
}

static NTSTATUS APIENTRY MpSetPowerState(_In_ PVOID MiniportDeviceContext, _In_ ULONG DeviceUid,
                                         _In_ DEVICE_POWER_STATE DevicePowerState, _In_ POWER_ACTION ActionType)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(DeviceUid);
    UNREFERENCED_PARAMETER(DevicePowerState);
    UNREFERENCED_PARAMETER(ActionType);
    return STATUS_SUCCESS;
}

static VOID APIENTRY MpResetDevice(_In_ PVOID MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
}

static VOID APIENTRY MpUnload(VOID)
{
    AdapterRemoved = NULL;
    if (AdapterRemovedHandle)
        ZwClose(AdapterRemovedHandle);
    AdapterRemovedHandle = NULL;
}

static NTSTATUS APIENTRY MpQueryAdapterInfo(IN_CONST_HANDLE hAdapter,
                                            IN_CONST_PDXGKARG_QUERYADAPTERINFO pQueryAdapterInfo)
{
    DXGK_DRIVERCAPS *Caps;

    UNREFERENCED_PARAMETER(hAdapter);

    switch (pQueryAdapterInfo->Type)
    {
        case DXGKQAITYPE_DRIVERCAPS:
            if (pQueryAdapterInfo->OutputDataSize < FIELD_OFFSET(DXGK_DRIVERCAPS, HybridDiscrete))
                return STATUS_BUFFER_TOO_SMALL;
            Caps = pQueryAdapterInfo->pOutputData;
            RtlZeroMemory(Caps, min(pQueryAdapterInfo->OutputDataSize, sizeof(*Caps)));
            Caps->HighestAcceptableAddress.QuadPart = -1;
            Caps->MaxPointerWidth = 64;
            Caps->MaxPointerHeight = 64;
            Caps->PointerCaps.Monochrome = 1;
            Caps->PointerCaps.Color = 1;
            Caps->PointerCaps.MaskedColor = 1;
            Caps->SupportNonVGA = TRUE;
            Caps->SupportSmoothRotation = TRUE;
            Caps->WDDMVersion = DXGKDDI_WDDMv2;
            return STATUS_SUCCESS;

        case DXGKQAITYPE_DISPLAY_DRIVERCAPS_EXTENSION:
            if (pQueryAdapterInfo->OutputDataSize < sizeof(DXGK_DISPLAY_DRIVERCAPS_EXTENSION))
                return STATUS_BUFFER_TOO_SMALL;
            RtlZeroMemory(pQueryAdapterInfo->pOutputData, sizeof(DXGK_DISPLAY_DRIVERCAPS_EXTENSION));
            return STATUS_SUCCESS;

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

static NTSTATUS APIENTRY MpSetPointerPosition(IN_CONST_HANDLE hAdapter,
                                              IN_CONST_PDXGKARG_SETPOINTERPOSITION pSetPointerPosition)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetPointerPosition);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpSetPointerShape(IN_CONST_HANDLE hAdapter,
                                           IN_CONST_PDXGKARG_SETPOINTERSHAPE pSetPointerShape)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetPointerShape);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY MpEscape(IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_ESCAPE pEscape)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pEscape);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY MpIsSupportedVidPn(IN_CONST_HANDLE hAdapter,
                                            INOUT_PDXGKARG_ISSUPPORTEDVIDPN pIsSupportedVidPn)
{
    UNREFERENCED_PARAMETER(hAdapter);

    pIsSupportedVidPn->IsVidPnSupported = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpRecommendFunctionalVidPn(
    IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_RECOMMENDFUNCTIONALVIDPN_CONST pRecommendFunctionalVidPn)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pRecommendFunctionalVidPn);
    return STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN;
}

static VOID FillSignal(D3DKMDT_VIDEO_SIGNAL_INFO *Signal)
{
    Signal->VideoStandard = D3DKMDT_VSS_OTHER;
    Signal->TotalSize.cx = MODE_WIDTH;
    Signal->TotalSize.cy = MODE_HEIGHT;
    Signal->ActiveSize = Signal->TotalSize;
    Signal->VSyncFreq.Numerator = 60;
    Signal->VSyncFreq.Denominator = 1;
    Signal->HSyncFreq.Numerator = 60 * MODE_HEIGHT;
    Signal->HSyncFreq.Denominator = 1;
    Signal->PixelRate = (SIZE_T)MODE_WIDTH * MODE_HEIGHT * 60;
    Signal->ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
}

static NTSTATUS AddSourceModeSet(CONST DXGK_VIDPN_INTERFACE *VidPn, D3DKMDT_HVIDPN hVidPn,
                                 D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId)
{
    CONST DXGK_VIDPNSOURCEMODESET_INTERFACE *SetInterface;
    D3DKMDT_HVIDPNSOURCEMODESET Set;
    D3DKMDT_VIDPN_SOURCE_MODE *Mode;
    NTSTATUS Status;

    Status = VidPn->pfnCreateNewSourceModeSet(hVidPn, SourceId, &Set, &SetInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = SetInterface->pfnCreateNewModeInfo(Set, &Mode);
    if (NT_SUCCESS(Status))
    {
        Mode->Type = D3DKMDT_RMT_GRAPHICS;
        Mode->Format.Graphics.PrimSurfSize.cx = MODE_WIDTH;
        Mode->Format.Graphics.PrimSurfSize.cy = MODE_HEIGHT;
        Mode->Format.Graphics.VisibleRegionSize = Mode->Format.Graphics.PrimSurfSize;
        Mode->Format.Graphics.Stride = MODE_WIDTH * 4;
        Mode->Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
        Mode->Format.Graphics.ColorBasis = D3DKMDT_CB_SCRGB;
        Mode->Format.Graphics.PixelValueAccessMode = D3DKMDT_PVAM_DIRECT;
        Status = SetInterface->pfnAddMode(Set, Mode);
        if (!NT_SUCCESS(Status))
            SetInterface->pfnReleaseModeInfo(Set, Mode);
    }
    if (NT_SUCCESS(Status))
        Status = VidPn->pfnAssignSourceModeSet(hVidPn, SourceId, Set);
    if (!NT_SUCCESS(Status))
        VidPn->pfnReleaseSourceModeSet(hVidPn, Set);
    return Status;
}

static NTSTATUS AddTargetModeSet(CONST DXGK_VIDPN_INTERFACE *VidPn, D3DKMDT_HVIDPN hVidPn,
                                 D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    CONST DXGK_VIDPNTARGETMODESET_INTERFACE *SetInterface;
    D3DKMDT_HVIDPNTARGETMODESET Set;
    D3DKMDT_VIDPN_TARGET_MODE *Mode;
    NTSTATUS Status;

    Status = VidPn->pfnCreateNewTargetModeSet(hVidPn, TargetId, &Set, &SetInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = SetInterface->pfnCreateNewModeInfo(Set, &Mode);
    if (NT_SUCCESS(Status))
    {
        FillSignal(&Mode->VideoSignalInfo);
        Mode->Preference = D3DKMDT_MP_PREFERRED;
        Status = SetInterface->pfnAddMode(Set, Mode);
        if (!NT_SUCCESS(Status))
            SetInterface->pfnReleaseModeInfo(Set, Mode);
    }
    if (NT_SUCCESS(Status))
        Status = VidPn->pfnAssignTargetModeSet(hVidPn, TargetId, Set);
    if (!NT_SUCCESS(Status))
        VidPn->pfnReleaseTargetModeSet(hVidPn, Set);
    return Status;
}

static BOOLEAN SourceIsPinned(CONST DXGK_VIDPN_INTERFACE *VidPn, D3DKMDT_HVIDPN hVidPn,
                              D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId)
{
    CONST DXGK_VIDPNSOURCEMODESET_INTERFACE *SetInterface;
    CONST D3DKMDT_VIDPN_SOURCE_MODE *Pinned = NULL;
    D3DKMDT_HVIDPNSOURCEMODESET Set;

    if (!NT_SUCCESS(VidPn->pfnAcquireSourceModeSet(hVidPn, SourceId, &Set, &SetInterface)))
        return FALSE;
    if (NT_SUCCESS(SetInterface->pfnAcquirePinnedModeInfo(Set, &Pinned)) && Pinned)
        SetInterface->pfnReleaseModeInfo(Set, Pinned);
    VidPn->pfnReleaseSourceModeSet(hVidPn, Set);
    return Pinned != NULL;
}

static BOOLEAN TargetIsPinned(CONST DXGK_VIDPN_INTERFACE *VidPn, D3DKMDT_HVIDPN hVidPn,
                              D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    CONST DXGK_VIDPNTARGETMODESET_INTERFACE *SetInterface;
    CONST D3DKMDT_VIDPN_TARGET_MODE *Pinned = NULL;
    D3DKMDT_HVIDPNTARGETMODESET Set;

    if (!NT_SUCCESS(VidPn->pfnAcquireTargetModeSet(hVidPn, TargetId, &Set, &SetInterface)))
        return FALSE;
    if (NT_SUCCESS(SetInterface->pfnAcquirePinnedModeInfo(Set, &Pinned)) && Pinned)
        SetInterface->pfnReleaseModeInfo(Set, Pinned);
    VidPn->pfnReleaseTargetModeSet(hVidPn, Set);
    return Pinned != NULL;
}

static NTSTATUS APIENTRY MpEnumVidPnCofuncModality(IN_CONST_HANDLE hAdapter,
                                                   IN_CONST_PDXGKARG_ENUMVIDPNCOFUNCMODALITY_CONST pEnumCofuncModality)
{
    D3DKMDT_HVIDPN hVidPn = pEnumCofuncModality->hConstrainingVidPn;
    CONST DXGK_VIDPNTOPOLOGY_INTERFACE *TopologyInterface;
    CONST D3DKMDT_VIDPN_PRESENT_PATH *Path, *Next;
    CONST DXGK_VIDPN_INTERFACE *VidPn;
    D3DKMDT_VIDPN_PRESENT_PATH Update;
    D3DKMDT_HVIDPNTOPOLOGY Topology;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(hAdapter);

    Status = Dxgk.DxgkCbQueryVidPnInterface(hVidPn, DXGK_VIDPN_INTERFACE_VERSION_V1, &VidPn);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = VidPn->pfnGetTopology(hVidPn, &Topology, &TopologyInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = TopologyInterface->pfnAcquireFirstPathInfo(Topology, &Path);
    if (Status == STATUS_GRAPHICS_DATASET_IS_EMPTY)
        return STATUS_SUCCESS;
    while (NT_SUCCESS(Status) && Status != STATUS_GRAPHICS_NO_MORE_ELEMENTS_IN_DATASET)
    {
        if (!SourceIsPinned(VidPn, hVidPn, Path->VidPnSourceId))
            Status = AddSourceModeSet(VidPn, hVidPn, Path->VidPnSourceId);
        if (NT_SUCCESS(Status) && !TargetIsPinned(VidPn, hVidPn, Path->VidPnTargetId))
            Status = AddTargetModeSet(VidPn, hVidPn, Path->VidPnTargetId);
        if (NT_SUCCESS(Status) && (Path->ContentTransformation.Scaling == D3DKMDT_VPPS_UNPINNED ||
                                   Path->ContentTransformation.Rotation == D3DKMDT_VPPR_UNPINNED))
        {
            Update = *Path;
            if (Path->ContentTransformation.Scaling == D3DKMDT_VPPS_UNPINNED)
            {
                RtlZeroMemory(&Update.ContentTransformation.ScalingSupport,
                              sizeof(Update.ContentTransformation.ScalingSupport));
                Update.ContentTransformation.ScalingSupport.Identity = 1;
            }
            if (Path->ContentTransformation.Rotation == D3DKMDT_VPPR_UNPINNED)
            {
                RtlZeroMemory(&Update.ContentTransformation.RotationSupport,
                              sizeof(Update.ContentTransformation.RotationSupport));
                Update.ContentTransformation.RotationSupport.Identity = 1;
            }
            Status = TopologyInterface->pfnUpdatePathSupportInfo(Topology, &Update);
        }
        if (!NT_SUCCESS(Status))
        {
            TopologyInterface->pfnReleasePathInfo(Topology, Path);
            return Status;
        }
        Status = TopologyInterface->pfnAcquireNextPathInfo(Topology, Path, &Next);
        TopologyInterface->pfnReleasePathInfo(Topology, Path);
        Path = Next;
    }
    return Status == STATUS_GRAPHICS_NO_MORE_ELEMENTS_IN_DATASET ? STATUS_SUCCESS : Status;
}

static NTSTATUS APIENTRY MpSetVidPnSourceVisibility(
    IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_SETVIDPNSOURCEVISIBILITY pSetVidPnSourceVisibility)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetVidPnSourceVisibility);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpCommitVidPn(IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_COMMITVIDPN_CONST pCommitVidPn)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pCommitVidPn);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpUpdateActiveVidPnPresentPath(
    IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_UPDATEACTIVEVIDPNPRESENTPATH_CONST pUpdateActiveVidPnPresentPath)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pUpdateActiveVidPnPresentPath);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpRecommendMonitorModes(IN_CONST_HANDLE hAdapter,
                                                 IN_CONST_PDXGKARG_RECOMMENDMONITORMODES_CONST pRecommendMonitorModes)
{
    CONST DXGK_MONITORSOURCEMODESET_INTERFACE *SetInterface = pRecommendMonitorModes->pMonitorSourceModeSetInterface;
    D3DKMDT_MONITOR_SOURCE_MODE *Mode;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(hAdapter);

    Status = SetInterface->pfnCreateNewModeInfo(pRecommendMonitorModes->hMonitorSourceModeSet, &Mode);
    if (!NT_SUCCESS(Status))
        return Status;
    FillSignal(&Mode->VideoSignalInfo);
    Mode->ColorBasis = D3DKMDT_CB_SRGB;
    Mode->ColorCoeffDynamicRanges.FirstChannel = 8;
    Mode->ColorCoeffDynamicRanges.SecondChannel = 8;
    Mode->ColorCoeffDynamicRanges.ThirdChannel = 8;
    Mode->ColorCoeffDynamicRanges.FourthChannel = 0;
    Mode->Origin = D3DKMDT_MCO_DRIVER;
    Mode->Preference = D3DKMDT_MP_PREFERRED;
    Status = SetInterface->pfnAddMode(pRecommendMonitorModes->hMonitorSourceModeSet, Mode);
    if (!NT_SUCCESS(Status))
        SetInterface->pfnReleaseModeInfo(pRecommendMonitorModes->hMonitorSourceModeSet, Mode);
    return Status;
}

static NTSTATUS APIENTRY MpQueryVidPnHWCapability(IN_CONST_HANDLE hAdapter,
                                                  INOUT_PDXGKARG_QUERYVIDPNHWCAPABILITY pVidPnHWCaps)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pVidPnHWCaps);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY MpPresentDisplayOnly(IN_CONST_HANDLE hAdapter,
                                              IN_CONST_PDXGKARG_PRESENT_DISPLAYONLY pPresentDisplayOnly)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pPresentDisplayOnly);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpStopDeviceAndReleasePostDisplayOwnership(_In_ PVOID MiniportDeviceContext,
                                                                    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
                                                                    _Out_ PDXGK_DISPLAY_INFORMATION DisplayInfo)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(TargetId);
    RtlZeroMemory(DisplayInfo, sizeof(*DisplayInfo));
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING EventName = RTL_CONSTANT_STRING(L"\\BaseNamedObjects\\KmtestDxgkDisplayRemoved");
    KMDDOD_INITIALIZATION_DATA InitData;

    AdapterRemoved = IoCreateNotificationEvent(&EventName, &AdapterRemovedHandle);
    if (!AdapterRemoved)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(&InitData, sizeof(InitData));
    InitData.Version = DXGKDDI_INTERFACE_VERSION_WDDM2_0;
    InitData.DxgkDdiAddDevice = MpAddDevice;
    InitData.DxgkDdiStartDevice = MpStartDevice;
    InitData.DxgkDdiStopDevice = MpStopDevice;
    InitData.DxgkDdiRemoveDevice = MpRemoveDevice;
    InitData.DxgkDdiDispatchIoRequest = MpDispatchIoRequest;
    InitData.DxgkDdiQueryChildRelations = MpQueryChildRelations;
    InitData.DxgkDdiQueryChildStatus = MpQueryChildStatus;
    InitData.DxgkDdiQueryDeviceDescriptor = MpQueryDeviceDescriptor;
    InitData.DxgkDdiSetPowerState = MpSetPowerState;
    InitData.DxgkDdiResetDevice = MpResetDevice;
    InitData.DxgkDdiUnload = MpUnload;
    InitData.DxgkDdiQueryAdapterInfo = MpQueryAdapterInfo;
    InitData.DxgkDdiSetPointerPosition = MpSetPointerPosition;
    InitData.DxgkDdiSetPointerShape = MpSetPointerShape;
    InitData.DxgkDdiEscape = MpEscape;
    InitData.DxgkDdiIsSupportedVidPn = MpIsSupportedVidPn;
    InitData.DxgkDdiRecommendFunctionalVidPn = MpRecommendFunctionalVidPn;
    InitData.DxgkDdiEnumVidPnCofuncModality = MpEnumVidPnCofuncModality;
    InitData.DxgkDdiSetVidPnSourceVisibility = MpSetVidPnSourceVisibility;
    InitData.DxgkDdiCommitVidPn = MpCommitVidPn;
    InitData.DxgkDdiUpdateActiveVidPnPresentPath = MpUpdateActiveVidPnPresentPath;
    InitData.DxgkDdiRecommendMonitorModes = MpRecommendMonitorModes;
    InitData.DxgkDdiQueryVidPnHWCapability = MpQueryVidPnHWCapability;
    InitData.DxgkDdiPresentDisplayOnly = MpPresentDisplayOnly;
    InitData.DxgkDdiStopDeviceAndReleasePostDisplayOwnership = MpStopDeviceAndReleasePostDisplayOwnership;
    return DxgkInitializeDisplayOnlyDriver(DriverObject, RegistryPath, &InitData);
}
