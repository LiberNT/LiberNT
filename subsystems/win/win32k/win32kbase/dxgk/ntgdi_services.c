/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The D3DKMT system services, each one entering its bridge call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <windef.h>
#include <d3dkmthk.h>
#include <libernt/rddm/rxgkinterface.h>
#include "wddm_bridge.h"

#define W32K_DXG_SERVICE(Name) \
    NTSTATUS NTAPI NtGdiDdDDI##Name(_Inout_opt_ PVOID Data) \
    { \
        PAGED_CODE(); \
        return D3DKMT##Name(Data); \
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
W32K_DXG_SERVICE(CreateAllocation)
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
W32K_DXG_SERVICE(CreateSynchronizationObject)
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
W32K_DXG_SERVICE(SetVidPnSourceOwner)
W32K_DXG_SERVICE(SharedPrimaryUnLockNotification)
W32K_DXG_SERVICE(SignalSynchronizationObject)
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
W32K_DXG_SERVICE(WaitForSynchronizationObject)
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
