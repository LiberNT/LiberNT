/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The D3DKMT system services, each one entering its bridge call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <ndk/pstypes.h>
#include <windef.h>
#include <pseh/pseh2.h>
#include <d3dkmthk.h>
#include <libernt/rddm/rxgkinterface.h>
#include <libernt/rddm/rxgkioctl.h>
#include "wddm_bridge.h"

#define W32K_DXG_SERVICE(Name) \
    NTSTATUS NTAPI NtGdiDdDDI##Name(_Inout_opt_ PVOID Data) \
    { \
        PAGED_CODE(); \
        return D3DKMT##Name(Data); \
    }

#define W32K_DXG_SERVICE_AS(Name, Target) \
    NTSTATUS NTAPI NtGdiDdDDI##Name(_Inout_opt_ PVOID Data) \
    { \
        PAGED_CODE(); \
        return D3DKMT##Target(Data); \
    }

NTSTATUS
NTAPI
NtGdiDdDDIGetProcessSchedulingPriorityClass(
    _In_ HANDLE Process,
    _Out_ D3DKMT_SCHEDULINGPRIORITYCLASS *PriorityClass)
{
    PAGED_CODE();
    return D3DKMTGetProcessSchedulingPriorityClass(Process, PriorityClass);
}

NTSTATUS
NTAPI
NtGdiDdDDISetProcessSchedulingPriorityClass(
    _In_ HANDLE Process,
    _In_ D3DKMT_SCHEDULINGPRIORITYCLASS PriorityClass)
{
    PAGED_CODE();
    return D3DKMTSetProcessSchedulingPriorityClass(Process, PriorityClass);
}

W32K_DXG_SERVICE(AbandonSwapChain)
W32K_DXG_SERVICE(AcquireKeyedMutex)
W32K_DXG_SERVICE(AcquireKeyedMutex2)
W32K_DXG_SERVICE(AcquireSwapChain)
W32K_DXG_SERVICE(AddSurfaceToSwapChain)
W32K_DXG_SERVICE(AdjustFullscreenGamma)
W32K_DXG_SERVICE(ChangeVideoMemoryReservation)
W32K_DXG_SERVICE(CheckMonitorPowerState)
W32K_DXG_SERVICE(CheckOcclusion)
W32K_DXG_SERVICE(CheckSharedResourceAccess)
W32K_DXG_SERVICE(CheckVidPnExclusiveOwnership)
W32K_DXG_SERVICE(CloseAdapter)
W32K_DXG_SERVICE(ConfigureSharedResource)
W32K_DXG_SERVICE_AS(CreateAllocation, CreateAllocation2)
W32K_DXG_SERVICE(CreateBundleObject)
W32K_DXG_SERVICE(CreateContext)
W32K_DXG_SERVICE(CreateContextVirtual)
W32K_DXG_SERVICE(CreateDevice)
W32K_DXG_SERVICE(CreateHwContext)
W32K_DXG_SERVICE(CreateHwQueue)
W32K_DXG_SERVICE(CreateKeyedMutex)
W32K_DXG_SERVICE(CreateKeyedMutex2)
W32K_DXG_SERVICE(CreateOutputDupl)
W32K_DXG_SERVICE(CreateOverlay)
W32K_DXG_SERVICE(CreatePagingQueue)
W32K_DXG_SERVICE(CreateProtectedSession)
W32K_DXG_SERVICE(CreateSwapChain)
W32K_DXG_SERVICE_AS(CreateSynchronizationObject, CreateSynchronizationObject2)
W32K_DXG_SERVICE(DestroyAllocation)
W32K_DXG_SERVICE(DestroyAllocation2)
W32K_DXG_SERVICE(DestroyContext)
W32K_DXG_SERVICE(DestroyDevice)
W32K_DXG_SERVICE(DestroyHwContext)
W32K_DXG_SERVICE(DestroyHwQueue)
W32K_DXG_SERVICE(DestroyKeyedMutex)
W32K_DXG_SERVICE(DestroyOutputDupl)
W32K_DXG_SERVICE(DestroyOverlay)
W32K_DXG_SERVICE(DestroyPagingQueue)
W32K_DXG_SERVICE(DestroyProtectedSession)
W32K_DXG_SERVICE(DestroySynchronizationObject)
W32K_DXG_SERVICE(EnumAdapters)
W32K_DXG_SERVICE(EnumAdapters2)
W32K_DXG_SERVICE(Escape)
W32K_DXG_SERVICE(Evict)
W32K_DXG_SERVICE(ExtractBundleObject)
W32K_DXG_SERVICE(FlipOverlay)
W32K_DXG_SERVICE(FlushHeapTransitions)
W32K_DXG_SERVICE(FreeGpuVirtualAddress)
W32K_DXG_SERVICE(GetAllocationPriority)
W32K_DXG_SERVICE(GetContextInProcessSchedulingPriority)
W32K_DXG_SERVICE(GetContextSchedulingPriority)
W32K_DXG_SERVICE(GetDWMVerticalBlankEvent)
W32K_DXG_SERVICE(GetDeviceState)
W32K_DXG_SERVICE(GetDisplayModeList)
W32K_DXG_SERVICE(GetMultisampleMethodList)
W32K_DXG_SERVICE(GetOverlayState)
W32K_DXG_SERVICE(GetPostCompositionCaps)
W32K_DXG_SERVICE(GetPresentHistory)
W32K_DXG_SERVICE(GetProcessDeviceRemovalSupport)
W32K_DXG_SERVICE(GetResourcePresentPrivateDriverData)
W32K_DXG_SERVICE(GetRuntimeData)
W32K_DXG_SERVICE(GetScanLine)
W32K_DXG_SERVICE(GetSetSwapChainMetadata)
W32K_DXG_SERVICE(GetSharedPrimaryHandle)
W32K_DXG_SERVICE(GetSharedResourceAdapterLuid)
W32K_DXG_SERVICE(InvalidateActiveVidPn)
W32K_DXG_SERVICE(InvalidateCache)
W32K_DXG_SERVICE(Lock)
W32K_DXG_SERVICE(Lock2)
W32K_DXG_SERVICE(MakeResident)
W32K_DXG_SERVICE(MapGpuVirtualAddress)
W32K_DXG_SERVICE(MarkDeviceAsError)
W32K_DXG_SERVICE(OfferAllocations)
W32K_DXG_SERVICE(OpenAdapterFromDeviceName)
W32K_DXG_SERVICE(OpenAdapterFromHdc)
W32K_DXG_SERVICE(OpenAdapterFromLuid)
W32K_DXG_SERVICE(OpenKeyedMutex)
W32K_DXG_SERVICE(OpenKeyedMutex2)
W32K_DXG_SERVICE(OpenKeyedMutexFromNtHandle)
W32K_DXG_SERVICE(OpenNtHandleFromName)
W32K_DXG_SERVICE(OpenProtectedSessionFromNtHandle)
W32K_DXG_SERVICE(OpenResource)
W32K_DXG_SERVICE(OpenSwapChain)
W32K_DXG_SERVICE(OpenSyncObjectFromNtHandle)
W32K_DXG_SERVICE(OpenSyncObjectFromNtHandle2)
W32K_DXG_SERVICE(OpenSyncObjectNtHandleFromName)
W32K_DXG_SERVICE(OpenSynchronizationObject)
W32K_DXG_SERVICE(PollDisplayChildren)
W32K_DXG_SERVICE(Present)
W32K_DXG_SERVICE(PresentRedirected)
W32K_DXG_SERVICE(QueryAdapterInfo)
W32K_DXG_SERVICE(QueryAllocationResidency)
W32K_DXG_SERVICE(QueryClockCalibration)
W32K_DXG_SERVICE(QueryFSEBlock)
W32K_DXG_SERVICE(QueryProcessOfferInfo)
W32K_DXG_SERVICE(QueryProtectedSessionInfoFromNtHandle)
W32K_DXG_SERVICE(QueryProtectedSessionStatus)
W32K_DXG_SERVICE(QueryRemoteVidPnSourceFromGdiDisplayName)
W32K_DXG_SERVICE(QueryResourceInfo)
W32K_DXG_SERVICE(QueryStatistics)
W32K_DXG_SERVICE(QueryVideoMemoryInfo)
W32K_DXG_SERVICE(ReclaimAllocations)
W32K_DXG_SERVICE(ReclaimAllocations2)
W32K_DXG_SERVICE(ReleaseKeyedMutex)
W32K_DXG_SERVICE(ReleaseKeyedMutex2)
W32K_DXG_SERVICE(ReleaseProcessVidPnSourceOwners)
W32K_DXG_SERVICE(ReleaseSwapChain)
W32K_DXG_SERVICE(RemoveSurfaceFromSwapChain)
W32K_DXG_SERVICE(Render)
W32K_DXG_SERVICE(ReserveGpuVirtualAddress)
W32K_DXG_SERVICE(SetAllocationPriority)
W32K_DXG_SERVICE(SetContextInProcessSchedulingPriority)
W32K_DXG_SERVICE(SetContextSchedulingPriority)
W32K_DXG_SERVICE(SetDisplayMode)
W32K_DXG_SERVICE(SetDodIndirectSwapchain)
W32K_DXG_SERVICE(SetFSEBlock)
W32K_DXG_SERVICE(SetGammaRamp)
W32K_DXG_SERVICE(SetHwProtectionTeardownRecovery)
W32K_DXG_SERVICE(SetMonitorColorSpaceTransform)
W32K_DXG_SERVICE(SetQueuedLimit)
W32K_DXG_SERVICE(SetStablePowerState)
W32K_DXG_SERVICE(SetSyncRefreshCountWaitTarget)
W32K_DXG_SERVICE(SetVidPnSourceHwProtection)
W32K_DXG_SERVICE_AS(SetVidPnSourceOwner, SetVidPnSourceOwner2)
W32K_DXG_SERVICE(SharedPrimaryUnLockNotification)
W32K_DXG_SERVICE_AS(SignalSynchronizationObject, SignalSynchronizationObject2)
W32K_DXG_SERVICE(SignalSynchronizationObjectFromCpu)
W32K_DXG_SERVICE(SignalSynchronizationObjectFromGpu)
W32K_DXG_SERVICE(SignalSynchronizationObjectFromGpu2)
W32K_DXG_SERVICE(SubmitCommand)
W32K_DXG_SERVICE(SubmitCommandToHwQueue)
W32K_DXG_SERVICE(SubmitSignalSyncObjectsToHwQueue)
W32K_DXG_SERVICE(SubmitWaitForSyncObjectsToHwQueue)
W32K_DXG_SERVICE(TrimProcessCommitment)
W32K_DXG_SERVICE(UnOrderedPresentSwapChain)
W32K_DXG_SERVICE(Unlock)
W32K_DXG_SERVICE(Unlock2)
W32K_DXG_SERVICE(UpdateAllocationProperty)
W32K_DXG_SERVICE(UpdateGpuVirtualAddress)
W32K_DXG_SERVICE(UpdateOverlay)
W32K_DXG_SERVICE(WaitForIdle)
W32K_DXG_SERVICE_AS(WaitForSynchronizationObject, WaitForSynchronizationObject2)
W32K_DXG_SERVICE(WaitForSynchronizationObjectFromCpu)
W32K_DXG_SERVICE(WaitForSynchronizationObjectFromGpu)
W32K_DXG_SERVICE(WaitForVerticalBlankEvent)
W32K_DXG_SERVICE(WaitForVerticalBlankEvent2)

#define W32K_DXGK_SERVICE(Name) \
    NTSTATUS NTAPI NtDxgk##Name(_Inout_opt_ PVOID Data) \
    { \
        PAGED_CODE(); \
        return D3DKMT##Name(Data); \
    }

W32K_DXGK_SERVICE(CancelPresents)
W32K_DXGK_SERVICE(ConnectDoorbell)
W32K_DXGK_SERVICE(CreateDoorbell)
W32K_DXGK_SERVICE(CreateNativeFence)
W32K_DXGK_SERVICE(DestroyDoorbell)
W32K_DXGK_SERVICE(EnumAdapters3)
W32K_DXGK_SERVICE(GetNativeFenceLogDetail)
W32K_DXGK_SERVICE(IsFeatureEnabled)
W32K_DXGK_SERVICE(NotifyWorkSubmission)
W32K_DXGK_SERVICE(OpenNativeFenceFromNtHandle)
W32K_DXGK_SERVICE(OutputDuplPresentToHwQueue)
W32K_DXGK_SERVICE(RegisterVailProcess)
W32K_DXGK_SERVICE(SubmitPresentBltToHwQueue)
W32K_DXGK_SERVICE(SubmitPresentToHwQueue)

/* TODO: the services below wait for their shape to be measured, or for the dxgkrnl feature behind them */

NTSTATUS
NTAPI
NtGdiDdDDICacheHybridQueryValue(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the hybrid query value cache is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIGetCachedHybridQueryValue(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the hybrid query value cache is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIDDisplayEnum(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the DDisplay enumeration is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIDispMgrCreate(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the display manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIDispMgrSourceOperation(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the display manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIDispMgrTargetOperation(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the display manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIGetMemoryBudgetTarget(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; memory budget targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDISetMemoryBudgetTarget(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; memory budget targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIGetProcessSchedulingPriorityBand(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; scheduling priority bands are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDISetProcessSchedulingPriorityBand(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; scheduling priority bands are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIGetYieldPercentage(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the yield percentage is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDISetYieldPercentage(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the yield percentage is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIGetSharedResourceAdapterLuidFlipManager(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the flip manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIGetSwapChainSurfacePhysicalAddress(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; swap chain surface addresses are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDINetDispGetNextChunkInfo(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6,
    _In_ ULONG_PTR Argument7)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    UNREFERENCED_PARAMETER(Argument7);
    /* TODO: measure the shape; Miracast is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDINetDispQueryMiracastDisplayDeviceStatus(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; Miracast is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDINetDispQueryMiracastDisplayDeviceSupport(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; Miracast is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDINetDispStartMiracastDisplayDevice(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; Miracast is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDINetDispStopMiracastDisplayDevice(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; Miracast is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIOpenBundleObjectNtHandleFromName(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; bundle objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDISetProcessDeviceRemovalSupport(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; device removal support is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDIGetPresentQueueEvent(
    _In_ D3DKMT_HANDLE Adapter,
    _Inout_ HANDLE *Event)
{
    /* TODO: the present queue events of the legacy presentation model */
    UNREFERENCED_PARAMETER(Adapter);
    UNREFERENCED_PARAMETER(Event);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtGdiDdDDISharedPrimaryLockNotification(
    _In_ CONST D3DKMT_SHAREDPRIMARYLOCKNOTIFICATION *UserData)
{
    D3DKMT_SHAREDPRIMARYLOCKNOTIFICATION Data;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserData == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForRead(UserData, sizeof(*UserData), sizeof(ULONG));
        RtlCopyMemory(&Data, UserData, sizeof(Data));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    /* FIXME: no shared primary exists, so the lock is acknowledged without a notification */
    return Status;
}

NTSTATUS
NTAPI
NtGdiDdDDISetStereoEnabled(
    _In_ BOOL Enabled)
{
    /* FIXME: stereo presentation is not driven; the setting is accepted and dropped */
    UNREFERENCED_PARAMETER(Enabled);
    return STATUS_SUCCESS;
}

W32K_DXG_SERVICE(OpenResourceFromNtHandle)
W32K_DXG_SERVICE(QueryResourceInfoFromNtHandle)
W32K_DXG_SERVICE(OutputDuplGetFrameInfo)
W32K_DXG_SERVICE(OutputDuplGetMetaData)
W32K_DXG_SERVICE(OutputDuplGetPointerShapeData)
W32K_DXG_SERVICE(OutputDuplReleaseFrame)

#define W32K_DXG_SERVICE_ABSENT(Name) \
    NTSTATUS NTAPI NtGdiDdDDI##Name(_Inout_opt_ PVOID Data) \
    { \
        PAGED_CODE(); \
        UNREFERENCED_PARAMETER(Data); \
        return STATUS_NOT_SUPPORTED; \
    }

W32K_DXG_SERVICE(CheckMultiPlaneOverlaySupport)
W32K_DXG_SERVICE(CheckMultiPlaneOverlaySupport2)
W32K_DXG_SERVICE(CheckMultiPlaneOverlaySupport3)
W32K_DXG_SERVICE(GetMultiPlaneOverlayCaps)
/* TODO: the multiplane overlay presents, once the compositor registers its output window: the layer 0 plane is that output, flipped with the planes above it */
W32K_DXG_SERVICE_ABSENT(PresentMultiPlaneOverlay)
W32K_DXG_SERVICE_ABSENT(PresentMultiPlaneOverlay2)
W32K_DXG_SERVICE_ABSENT(PresentMultiPlaneOverlay3)
/* TODO: the bridge request of the output duplication present */
W32K_DXG_SERVICE_ABSENT(OutputDuplPresent)
C_ASSERT(sizeof(RXGK_QUERYVIDPNEXCLUSIVEOWNERSHIP_PACKET) == RXGK_QUERYVIDPNEXCLUSIVEOWNERSHIP_PACKET_V1_SIZE);

static
NTSTATUS
W32kQueryDisplayExclusiveOwner(
    _In_ PEPROCESS Process,
    _Inout_ D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *Open,
    _Inout_ D3DKMT_QUERYVIDPNEXCLUSIVEOWNERSHIP *Data)
{
    RXGK_QUERYVIDPNEXCLUSIVEOWNERSHIP_PACKET Packet;
    D3DKMT_CLOSEADAPTER Close;
    WDDM_BRIDGE_TRUSTED_BUFFER Trusted;
    ULONG_PTR Information = 0;
    NTSTATUS CloseStatus;
    NTSTATUS Status;

    ASSERT(Open->DeviceName[0] != UNICODE_NULL);

    WddmBridgeTrustKernelBuffer(&Trusted, Open, sizeof(*Open));
    Status = D3DKMTOpenAdapterFromGdiDisplayName(Open);
    WddmBridgeDistrustKernelBuffer(&Trusted);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Open->hAdapter != 0);

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = RXGK_QUERYVIDPNEXCLUSIVEOWNERSHIP_PACKET_V1_SIZE;
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.ProcessId = (ULONGLONG)(ULONG_PTR)PsGetProcessId(Process);
    Packet.QueryVidPnSourceId = Open->VidPnSourceId;
    Packet.QueryAdapterLuidLowPart = Open->AdapterLuid.LowPart;
    Packet.QueryAdapterLuidHighPart = Open->AdapterLuid.HighPart;
    Packet.ResultVidPnSourceId = D3DDDI_ID_UNINITIALIZED;
    Packet.OwnerType = D3DKMT_VIDPNSOURCEOWNER_UNOWNED;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_QUERYVIDPNEXCLUSIVEOWNERSHIP, &Packet, sizeof(Packet), &Packet, sizeof(Packet), &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(Packet))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status))
    {
        Data->VidPnSourceId = Packet.ResultVidPnSourceId;
        Data->AdapterLuid.LowPart = Packet.ResultAdapterLuidLowPart;
        Data->AdapterLuid.HighPart = Packet.ResultAdapterLuidHighPart;
        Data->OwnerType = (D3DKMT_VIDPNSOURCEOWNER_TYPE)Packet.OwnerType;
    }

    Close.hAdapter = Open->hAdapter;
    WddmBridgeTrustKernelBuffer(&Trusted, &Close, sizeof(Close));
    CloseStatus = D3DKMTCloseAdapter(&Close);
    WddmBridgeDistrustKernelBuffer(&Trusted);
    ASSERT(NT_SUCCESS(CloseStatus));
    return Status;
}

/* A handle that names no window succeeds and leaves the outputs as they were; a window no display holds reports no owner */
NTSTATUS
APIENTRY
D3DKMTQueryVidPnExclusiveOwnership(
    _Inout_ D3DKMT_QUERYVIDPNEXCLUSIVEOWNERSHIP *UserData)
{
    D3DKMT_QUERYVIDPNEXCLUSIVEOWNERSHIP Data;
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PEPROCESS Process;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserData == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(UserData, sizeof(*UserData), sizeof(ULONG));
        RtlCopyMemory(&Data, UserData, sizeof(Data));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(Data.hProcess, PROCESS_QUERY_LIMITED_INFORMATION, *PsProcessType, PreviousMode, (PVOID *)&Process, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlZeroMemory(&Open, sizeof(Open));
    if (!W32kGetWindowDisplayName(Data.hWindow, Open.DeviceName, RTL_NUMBER_OF(Open.DeviceName)))
    {
        ObDereferenceObject(Process);
        return STATUS_SUCCESS;
    }

    Data.VidPnSourceId = D3DDDI_ID_UNINITIALIZED;
    RtlZeroMemory(&Data.AdapterLuid, sizeof(Data.AdapterLuid));
    Data.OwnerType = D3DKMT_VIDPNSOURCEOWNER_UNOWNED;
    if (Open.DeviceName[0] != UNICODE_NULL)
        Status = W32kQueryDisplayExclusiveOwner(Process, &Open, &Data);
    ObDereferenceObject(Process);
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForWrite(UserData, sizeof(*UserData), sizeof(ULONG));
        UserData->VidPnSourceId = Data.VidPnSourceId;
        UserData->AdapterLuid = Data.AdapterLuid;
        UserData->OwnerType = Data.OwnerType;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

W32K_DXG_SERVICE(QueryVidPnExclusiveOwnership)

BOOLEAN
NTAPI
NtGdiDdDDICheckExclusiveOwnership(VOID)
{
    PAGED_CODE();
    return WddmBridgeCheckExclusiveOwnership();
}

NTSTATUS
NTAPI
NtGdiDdDDIShareObjects(
    _In_ UINT ObjectCount,
    _In_reads_(ObjectCount) const D3DKMT_HANDLE *Objects,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ DWORD DesiredAccess,
    _Out_ HANDLE *SharedNtHandle)
{
    PAGED_CODE();
    return D3DKMTShareObjects(ObjectCount, Objects, ObjectAttributes, DesiredAccess, SharedNtHandle);
}
