/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display-only miniport whose adapter start waits until the test releases it, then fails
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <windef.h>
#include <dispmprt.h>

DRIVER_INITIALIZE DriverEntry;

static PKEVENT StartEntered, StartRelease, StartReturned, AdapterRemoved;
static HANDLE StartEnteredHandle, StartReleaseHandle, StartReturnedHandle, AdapterRemovedHandle;
static ULONG MiniportContext;
static WCHAR ServicePath[260];

static VOID CloseEvent(PKEVENT *Event, PHANDLE Handle)
{
    *Event = NULL;
    if (*Handle)
        ZwClose(*Handle);
    *Handle = NULL;
}

static VOID CloseEvents(VOID)
{
    CloseEvent(&StartEntered, &StartEnteredHandle);
    CloseEvent(&StartRelease, &StartReleaseHandle);
    CloseEvent(&StartReturned, &StartReturnedHandle);
    CloseEvent(&AdapterRemoved, &AdapterRemovedHandle);
}

static NTSTATUS OpenEvent(PCWSTR Name, PKEVENT *Event, PHANDLE Handle)
{
    UNICODE_STRING EventName;

    RtlInitUnicodeString(&EventName, Name);
    *Event = IoCreateNotificationEvent(&EventName, Handle);
    return *Event ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

static NTSTATUS APIENTRY MpAddDevice(_In_ PDEVICE_OBJECT PhysicalDeviceObject, _Out_ PVOID *MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);

    *MiniportDeviceContext = &MiniportContext;
    return STATUS_SUCCESS;
}

static VOID RecordStatus(PCWSTR Name, NTSTATUS Status)
{
    ULONG Value = (ULONG)Status;

    RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, ServicePath, Name, REG_DWORD, &Value, sizeof(Value));
}

static NTSTATUS EvaluateAcpi(PDXGK_INTERFACE DxgkInterface, ULONG InputLength)
{
    ACPI_EVAL_INPUT_BUFFER_COMPLEX Input;
    ACPI_EVAL_OUTPUT_BUFFER Output;

    RtlZeroMemory(&Input, sizeof(Input));
    RtlZeroMemory(&Output, sizeof(Output));
    Input.Signature = ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE;
    Input.MethodNameAsUlong = 'SOD_';
    Input.Size = InputLength;
    return DxgkInterface->DxgkCbEvalAcpiMethod(DxgkInterface->DeviceHandle, DISPLAY_ADAPTER_HW_ID, &Input, InputLength,
                                               &Output, sizeof(Output));
}

static NTSTATUS APIENTRY MpStartDevice(_In_ PVOID MiniportDeviceContext, _In_ PDXGK_START_INFO DxgkStartInfo,
                                       _In_ PDXGK_INTERFACE DxgkInterface, _Out_ PULONG NumberOfVideoPresentSources,
                                       _Out_ PULONG NumberOfChildren)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(DxgkStartInfo);

    RecordStatus(L"AcpiHeaderStatus", EvaluateAcpi(DxgkInterface, FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX, Argument)));
    RecordStatus(L"AcpiFullStatus", EvaluateAcpi(DxgkInterface, sizeof(ACPI_EVAL_INPUT_BUFFER_COMPLEX)));

    *NumberOfVideoPresentSources = 0;
    *NumberOfChildren = 0;
    if (!StartEntered || !StartRelease || !StartReturned)
        return STATUS_UNSUCCESSFUL;

    KeSetEvent(StartEntered, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(StartRelease, Executive, KernelMode, FALSE, NULL);
    KeSetEvent(StartReturned, IO_NO_INCREMENT, FALSE);
    return STATUS_UNSUCCESSFUL;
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
    UNREFERENCED_PARAMETER(ChildRelations);
    UNREFERENCED_PARAMETER(ChildRelationsSize);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpQueryChildStatus(_In_ PVOID MiniportDeviceContext, _Inout_ PDXGK_CHILD_STATUS ChildStatus,
                                            _In_ BOOLEAN NonDestructiveOnly)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(ChildStatus);
    UNREFERENCED_PARAMETER(NonDestructiveOnly);
    return STATUS_INVALID_PARAMETER;
}

static NTSTATUS APIENTRY MpQueryDeviceDescriptor(_In_ PVOID MiniportDeviceContext, _In_ ULONG ChildUid,
                                                 _Inout_ PDXGK_DEVICE_DESCRIPTOR DeviceDescriptor)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(ChildUid);
    UNREFERENCED_PARAMETER(DeviceDescriptor);
    return STATUS_MONITOR_NO_DESCRIPTOR;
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
    CloseEvents();
}

static NTSTATUS APIENTRY MpQueryAdapterInfo(IN_CONST_HANDLE hAdapter,
                                            IN_CONST_PDXGKARG_QUERYADAPTERINFO pQueryAdapterInfo)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pQueryAdapterInfo);
    return STATUS_NOT_SUPPORTED;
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
    pIsSupportedVidPn->IsVidPnSupported = FALSE;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpRecommendFunctionalVidPn(
    IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_RECOMMENDFUNCTIONALVIDPN_CONST pRecommendFunctionalVidPn)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pRecommendFunctionalVidPn);
    return STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN;
}

static NTSTATUS APIENTRY MpEnumVidPnCofuncModality(IN_CONST_HANDLE hAdapter,
                                                   IN_CONST_PDXGKARG_ENUMVIDPNCOFUNCMODALITY_CONST pEnumCofuncModality)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pEnumCofuncModality);
    return STATUS_SUCCESS;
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
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pRecommendMonitorModes);
    return STATUS_SUCCESS;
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

static NTSTATUS APIENTRY MpSystemDisplayEnable(_In_ PVOID MiniportDeviceContext,
                                               _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
                                               _In_ PDXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS Flags, _Out_ PUINT Width,
                                               _Out_ PUINT Height, _Out_ D3DDDIFORMAT *ColorFormat)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(TargetId);
    UNREFERENCED_PARAMETER(Flags);
    *Width = 0;
    *Height = 0;
    *ColorFormat = D3DDDIFMT_UNKNOWN;
    return STATUS_NOT_SUPPORTED;
}

static VOID APIENTRY MpSystemDisplayWrite(_In_ PVOID MiniportDeviceContext, _In_ PVOID Source, _In_ UINT SourceWidth,
                                          _In_ UINT SourceHeight, _In_ UINT SourceStride, _In_ UINT PositionX,
                                          _In_ UINT PositionY)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(Source);
    UNREFERENCED_PARAMETER(SourceWidth);
    UNREFERENCED_PARAMETER(SourceHeight);
    UNREFERENCED_PARAMETER(SourceStride);
    UNREFERENCED_PARAMETER(PositionX);
    UNREFERENCED_PARAMETER(PositionY);
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    KMDDOD_INITIALIZATION_DATA InitData;
    NTSTATUS Status;

    if (RegistryPath->Length >= sizeof(ServicePath))
        return STATUS_NAME_TOO_LONG;
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);

    Status = OpenEvent(L"\\BaseNamedObjects\\KmtestDxgkStartEntered", &StartEntered, &StartEnteredHandle);
    if (NT_SUCCESS(Status))
        Status = OpenEvent(L"\\BaseNamedObjects\\KmtestDxgkStartRelease", &StartRelease, &StartReleaseHandle);
    if (NT_SUCCESS(Status))
        Status = OpenEvent(L"\\BaseNamedObjects\\KmtestDxgkStartReturned", &StartReturned, &StartReturnedHandle);
    if (NT_SUCCESS(Status))
        Status = OpenEvent(L"\\BaseNamedObjects\\KmtestDxgkStartRemoved", &AdapterRemoved, &AdapterRemovedHandle);
    if (!NT_SUCCESS(Status))
    {
        CloseEvents();
        RecordStatus(L"InitStatus", Status);
        return Status;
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
    InitData.DxgkDdiSystemDisplayEnable = MpSystemDisplayEnable;
    InitData.DxgkDdiSystemDisplayWrite = MpSystemDisplayWrite;

    Status = DxgkInitializeDisplayOnlyDriver(DriverObject, RegistryPath, &InitData);
    if (!NT_SUCCESS(Status))
        CloseEvents();
    RecordStatus(L"InitStatus", Status);
    return Status;
}
