/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display-only test miniport with one source, one connected monitor and one 1024x768 mode
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <windef.h>
#include <initguid.h>
#include <dispmprt.h>
#include <d3dkmthk.h>
#include "DxgkPowerStart.h"

#define MODE_WIDTH  1024
#define MODE_HEIGHT 768

DRIVER_INITIALIZE DriverEntry;

static PKEVENT AdapterRemoved;
static HANDLE AdapterRemovedHandle;
static DXGKRNL_INTERFACE Dxgk;
static ULONG MiniportContext;

static ULONG PowerComponents;
static WCHAR ServicePath[260];
static PKEVENT SharedReached;
static HANDLE SharedReachedHandle;
static volatile LONG PowerSteps;
static volatile LONG SharedRequested;
static volatile LONG DriverCapsQueries;
static PIO_WORKITEM ActivateWork;
static KEVENT ActivateDone;

static VOID RecordValue(PCWSTR Name, ULONG Value)
{
    RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, ServicePath, Name, REG_DWORD, &Value, sizeof(Value));
}

static VOID ReadPowerRequest(PUNICODE_STRING RegistryPath)
{
    RTL_QUERY_REGISTRY_TABLE Table[2];
    ULONG Value = 0;

    if (RegistryPath->Length >= sizeof(ServicePath))
        return;
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;

    RtlZeroMemory(Table, sizeof(Table));
    Table[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
    Table[0].Name = POWER_VALUE_REQUEST;
    Table[0].EntryContext = &Value;
    Table[0].DefaultType = (REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_DWORD;
    Table[0].DefaultData = &Value;
    Table[0].DefaultLength = sizeof(Value);
    RtlQueryRegistryValues(RTL_REGISTRY_ABSOLUTE, ServicePath, Table, NULL, NULL);
    PowerComponents = Value;
}

static NTSTATUS DescribePowerComponent(IN_CONST_PDXGKARG_QUERYADAPTERINFO Query)
{
    DXGK_POWER_RUNTIME_COMPONENT *Component = Query->pOutputData;
    UINT Index;

    if (Query->InputDataSize < sizeof(UINT) || Query->OutputDataSize < sizeof(*Component))
        return STATUS_BUFFER_TOO_SMALL;
    Index = *(const UINT *)Query->pInputData;
    if (Index >= POWER_COMPONENT_COUNT)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Component, sizeof(*Component));
    Component->StateCount = 2;
    Component->States[0].NominalPower = 2;
    Component->States[1].NominalPower = 1;
    Component->States[1].TransitionLatency = 1;
    Component->ComponentGuid.Data1 = 0x4b4d5400 + Index;
    if (Index == POWER_COMPONENT_OTHER)
    {
        Component->ComponentMapping.ComponentType = DXGK_POWER_COMPONENT_OTHER;
        RtlCopyMemory(Component->ComponentName, "Kmtest other", sizeof("Kmtest other"));
    }
    else
    {
        Component->ComponentMapping.ComponentType = DXGK_POWER_COMPONENT_SHARED;
        Component->ComponentMapping.SharedDesc.SharedType = DXGKMT_POWER_SHARED_TYPE_AUDIO;
        RtlCopyMemory(Component->ComponentName, "Kmtest shared", sizeof("Kmtest shared"));
    }
    return STATUS_SUCCESS;
}

static IO_WORKITEM_ROUTINE ActivateShared;
static VOID NTAPI ActivateShared(_In_ PDEVICE_OBJECT DeviceObject, _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Context);

    Dxgk.DxgkCbSetPowerComponentActive(Dxgk.DeviceHandle, POWER_COMPONENT_SHARED);
    KeSetEvent(&ActivateDone, IO_NO_INCREMENT, FALSE);
}

/* The shared component has no user yet, so it goes idle once power management runs */
static NTSTATUS APIENTRY MpSetPowerComponentFState(IN_CONST_HANDLE hAdapter, UINT ComponentIndex, UINT FState)
{
    UNREFERENCED_PARAMETER(hAdapter);

    if (ComponentIndex != POWER_COMPONENT_SHARED || InterlockedCompareExchange(&PowerSteps, 0, 0) < 2)
        return STATUS_SUCCESS;
    if (FState != 0)
    {
        if (PowerComponents == POWER_REQUEST_LEAVE)
        {
            KeSetEvent(SharedReached, IO_NO_INCREMENT, FALSE);
        }
        else if (InterlockedExchange(&SharedRequested, 1) == 0)
        {
            KeClearEvent(&ActivateDone);
            IoQueueWorkItem(ActivateWork, ActivateShared, DelayedWorkQueue, NULL);
        }
    }
    else if (InterlockedCompareExchange(&SharedRequested, 0, 0) != 0)
    {
        KeSetEvent(SharedReached, IO_NO_INCREMENT, FALSE);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpPowerRuntimeControlRequest(IN_CONST_HANDLE hAdapter, IN LPCGUID PowerControlCode,
                                                      IN OPTIONAL PVOID InBuffer, IN SIZE_T InBufferSize,
                                                      OUT OPTIONAL PVOID OutBuffer, IN SIZE_T OutBufferSize,
                                                      OUT OPTIONAL PSIZE_T BytesReturned)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(InBuffer);
    UNREFERENCED_PARAMETER(InBufferSize);
    UNREFERENCED_PARAMETER(OutBuffer);
    UNREFERENCED_PARAMETER(OutBufferSize);
    UNREFERENCED_PARAMETER(BytesReturned);

    if (IsEqualGUID(PowerControlCode, &GUID_DXGKDDI_POWER_MANAGEMENT_PREPARE_TO_START))
    {
        RecordValue(POWER_VALUE_PREPARE, InterlockedIncrement(&PowerSteps));
        return STATUS_SUCCESS;
    }
    if (IsEqualGUID(PowerControlCode, &GUID_DXGKDDI_POWER_MANAGEMENT_STARTED))
    {
        RecordValue(POWER_VALUE_STARTED, InterlockedIncrement(&PowerSteps));
        return STATUS_SUCCESS;
    }
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY MpAddDevice(_In_ PDEVICE_OBJECT PhysicalDeviceObject, _Out_ PVOID *MiniportDeviceContext)
{
    if (PowerComponents)
    {
        ActivateWork = IoAllocateWorkItem(PhysicalDeviceObject);
        if (!ActivateWork)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    *MiniportDeviceContext = &MiniportContext;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpStartDevice(_In_ PVOID MiniportDeviceContext, _In_ PDXGK_START_INFO DxgkStartInfo,
                                       _In_ PDXGKRNL_INTERFACE DxgkInterface, _Out_ PULONG NumberOfVideoPresentSources,
                                       _Out_ PULONG NumberOfChildren)
{
    LONG Previous;

    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(DxgkStartInfo);

    Previous = InterlockedExchange(&DriverCapsQueries, 0);
    ASSERT(Previous >= 0);
    Dxgk = *DxgkInterface;
    *NumberOfVideoPresentSources = 1;
    *NumberOfChildren = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpStopDevice(_In_ PVOID MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);

    KeWaitForSingleObject(&ActivateDone, Executive, KernelMode, FALSE, NULL);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpRemoveDevice(_In_ PVOID MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);

    if (ActivateWork)
        IoFreeWorkItem(ActivateWork);
    ActivateWork = NULL;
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
    SharedReached = NULL;
    if (SharedReachedHandle)
        ZwClose(SharedReachedHandle);
    SharedReachedHandle = NULL;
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
            ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
            RecordValue(CAPS_VALUE_QUERIES, (ULONG)InterlockedIncrement(&DriverCapsQueries));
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
            Caps->SupportRuntimePowerManagement = PowerComponents != 0;
            return STATUS_SUCCESS;

        case DXGKQAITYPE_DISPLAY_DRIVERCAPS_EXTENSION:
            if (pQueryAdapterInfo->OutputDataSize < sizeof(DXGK_DISPLAY_DRIVERCAPS_EXTENSION))
                return STATUS_BUFFER_TOO_SMALL;
            RtlZeroMemory(pQueryAdapterInfo->pOutputData, sizeof(DXGK_DISPLAY_DRIVERCAPS_EXTENSION));
            return STATUS_SUCCESS;

        case DXGKQAITYPE_NUMPOWERCOMPONENTS:
            if (!PowerComponents)
                return STATUS_NOT_SUPPORTED;
            if (pQueryAdapterInfo->OutputDataSize < sizeof(UINT))
                return STATUS_BUFFER_TOO_SMALL;
            *(UINT *)pQueryAdapterInfo->pOutputData = POWER_COMPONENT_COUNT;
            return STATUS_SUCCESS;

        case DXGKQAITYPE_POWERCOMPONENTINFO:
            return PowerComponents ? DescribePowerComponent(pQueryAdapterInfo) : STATUS_NOT_SUPPORTED;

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
    if (!NT_SUCCESS(Status) &&
        !NT_SUCCESS(SetInterface->pfnReleaseModeInfo(pRecommendMonitorModes->hMonitorSourceModeSet, Mode)))
        DbgPrint("DxgkDisplay: the monitor source mode was not released\n");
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
    UNICODE_STRING SharedName = RTL_CONSTANT_STRING(L"\\BaseNamedObjects\\" POWER_EVENT_SHARED);
    KMDDOD_INITIALIZATION_DATA InitData;
    NTSTATUS Status;

    AdapterRemoved = IoCreateNotificationEvent(&EventName, &AdapterRemovedHandle);
    if (!AdapterRemoved)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeInitializeEvent(&ActivateDone, NotificationEvent, TRUE);
    ReadPowerRequest(RegistryPath);
    if (PowerComponents)
    {
        SharedReached = IoCreateNotificationEvent(&SharedName, &SharedReachedHandle);
        if (!SharedReached)
        {
            MpUnload();
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }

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
    if (PowerComponents)
    {
        InitData.Version = DXGKDDI_INTERFACE_VERSION_WDDM2_4;
        InitData.DxgkDdiSetPowerComponentFState = MpSetPowerComponentFState;
        InitData.DxgkDdiPowerRuntimeControlRequest = MpPowerRuntimeControlRequest;
    }
    Status = DxgkInitializeDisplayOnlyDriver(DriverObject, RegistryPath, &InitData);
    if (!NT_SUCCESS(Status))
        MpUnload();
    return Status;
}
