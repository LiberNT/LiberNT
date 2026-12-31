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

#define W32K_TAG_DXG_ARGUMENT 'aGXD'
#define W32K_DXG_STACK_ARGUMENT 512

#define W32K_DXG_SERVICE(Name) \
    NTSTATUS NTAPI NtGdiDdDDI##Name(_Inout_opt_ PVOID Data) \
    { \
        PAGED_CODE(); \
        return D3DKMT##Name(Data); \
    }

typedef NTSTATUS (APIENTRY *PW32K_DXG_CALL)(_Inout_ PVOID Data);

/* Runs a graphics call on a kernel copy of its argument and gives back what the call changed in it */
static
NTSTATUS
W32kCallDxgCaptured(
    _Inout_updates_bytes_opt_(Size) PVOID Data,
    _In_ ULONG Size,
    _In_ PW32K_DXG_CALL Call,
    _In_ BOOLEAN ZeroUnreadable)
{
    WDDM_BRIDGE_TRUSTED_BUFFER Trusted;
    UCHAR Stack[2 * W32K_DXG_STACK_ARGUMENT];
    PUCHAR Captured = Stack;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Size != 0);
    ASSERT(Call != NULL);

    if (Data == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeRequireReady();
    if (!NT_SUCCESS(Status))
        return Status;
    if (ExGetPreviousMode() == KernelMode)
        return Call(Data);

    if (Size > W32K_DXG_STACK_ARGUMENT)
    {
        Captured = ExAllocatePoolWithTag(PagedPool, 2 * (SIZE_T)Size, W32K_TAG_DXG_ARGUMENT);
        if (Captured == NULL)
            return STATUS_NO_MEMORY;
    }
    _SEH2_TRY
    {
        ProbeForRead(Data, Size, 1);
        RtlCopyMemory(Captured, Data, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status) && ZeroUnreadable)
    {
        RtlZeroMemory(Captured, Size);
        Status = STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Captured + Size, Captured, Size);
        WddmBridgeTrustKernelBuffer(&Trusted, Captured, Size);
        Status = Call(Captured);
        WddmBridgeDistrustKernelBuffer(&Trusted);
        if (RtlCompareMemory(Captured, Captured + Size, Size) != Size)
        {
            _SEH2_TRY
            {
                ProbeForWrite(Data, Size, 1);
                RtlCopyMemory(Data, Captured, Size);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            _SEH2_END;
        }
    }
    if (Captured != Stack)
        ExFreePoolWithTag(Captured, W32K_TAG_DXG_ARGUMENT);
    return Status;
}

#define W32K_DXG_SERVICE_OF(Name, Type, Target) \
    NTSTATUS NTAPI NtGdiDdDDI##Name(_Inout_opt_ PVOID Data) \
    { \
        PAGED_CODE(); \
        return W32kCallDxgCaptured(Data, sizeof(Type), (PW32K_DXG_CALL)D3DKMT##Target, FALSE); \
    }

static
NTSTATUS
APIENTRY
W32kOpenDcAdapter(
    _Inout_ D3DKMT_OPENADAPTERFROMHDC *Data)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    WDDM_BRIDGE_TRUSTED_BUFFER Trusted;
    NTSTATUS Status;

    PAGED_CODE();

    if (Data->hDc == NULL)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(&Open, sizeof(Open));
    Status = W32kGetDcDisplayName(Data->hDc, Open.DeviceName, RTL_NUMBER_OF(Open.DeviceName));
    if (!NT_SUCCESS(Status))
        return Status;
    WddmBridgeTrustKernelBuffer(&Trusted, &Open, sizeof(Open));
    Status = D3DKMTOpenAdapterFromGdiDisplayName(&Open);
    WddmBridgeDistrustKernelBuffer(&Trusted);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Open.hAdapter != 0);
    Data->hAdapter = Open.hAdapter;
    Data->AdapterLuid = Open.AdapterLuid;
    Data->VidPnSourceId = Open.VidPnSourceId;
    return STATUS_SUCCESS;
}

static
NTSTATUS
APIENTRY
W32kCheckWindowOcclusion(
    _In_ D3DKMT_CHECKOCCLUSION *Data)
{
    PAGED_CODE();

    if (Data->hWindow == NULL)
        return STATUS_INVALID_PARAMETER;
    if (W32kGetWindowPresentState(Data->hWindow) == STATUS_INVALID_HANDLE)
        return STATUS_INVALID_HANDLE;
    return D3DKMTCheckOcclusion(Data);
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
W32K_DXG_SERVICE_OF(CheckMonitorPowerState, D3DKMT_CHECKMONITORPOWERSTATE, CheckMonitorPowerState)

NTSTATUS
NTAPI
NtGdiDdDDICheckOcclusion(
    _In_opt_ PVOID Data)
{
    PAGED_CODE();
    return W32kCallDxgCaptured(Data, sizeof(D3DKMT_CHECKOCCLUSION), (PW32K_DXG_CALL)W32kCheckWindowOcclusion, FALSE);
}

W32K_DXG_SERVICE(CheckSharedResourceAccess)
W32K_DXG_SERVICE(CheckVidPnExclusiveOwnership)
W32K_DXG_SERVICE_OF(CloseAdapter, D3DKMT_CLOSEADAPTER, CloseAdapter)
W32K_DXG_SERVICE(ConfigureSharedResource)
W32K_DXG_SERVICE_OF(CreateAllocation, D3DKMT_CREATEALLOCATION, CreateAllocation2)
W32K_DXG_SERVICE(CreateBundleObject)
W32K_DXG_SERVICE_OF(CreateContext, D3DKMT_CREATECONTEXT, CreateContext)
W32K_DXG_SERVICE_OF(CreateContextVirtual, D3DKMT_CREATECONTEXTVIRTUAL, CreateContextVirtual)
W32K_DXG_SERVICE_OF(CreateDevice, D3DKMT_CREATEDEVICE, CreateDevice)
W32K_DXG_SERVICE(CreateHwContext)
W32K_DXG_SERVICE(CreateHwQueue)
W32K_DXG_SERVICE(CreateKeyedMutex)
W32K_DXG_SERVICE(CreateKeyedMutex2)
W32K_DXG_SERVICE(CreateOutputDupl)
W32K_DXG_SERVICE_OF(CreateOverlay, D3DKMT_CREATEOVERLAY, CreateOverlay)
W32K_DXG_SERVICE_OF(CreatePagingQueue, D3DKMT_CREATEPAGINGQUEUE, CreatePagingQueue)
W32K_DXG_SERVICE(CreateProtectedSession)
W32K_DXG_SERVICE(CreateSwapChain)
W32K_DXG_SERVICE_OF(CreateSynchronizationObject, D3DKMT_CREATESYNCHRONIZATIONOBJECT2, CreateSynchronizationObject2)
W32K_DXG_SERVICE_OF(DestroyAllocation, D3DKMT_DESTROYALLOCATION, DestroyAllocation)
W32K_DXG_SERVICE(DestroyAllocation2)
W32K_DXG_SERVICE_OF(DestroyContext, D3DKMT_DESTROYCONTEXT, DestroyContext)
W32K_DXG_SERVICE_OF(DestroyDevice, D3DKMT_DESTROYDEVICE, DestroyDevice)
W32K_DXG_SERVICE(DestroyHwContext)
W32K_DXG_SERVICE(DestroyHwQueue)
W32K_DXG_SERVICE(DestroyKeyedMutex)
W32K_DXG_SERVICE(DestroyOutputDupl)
W32K_DXG_SERVICE_OF(DestroyOverlay, D3DKMT_DESTROYOVERLAY, DestroyOverlay)
W32K_DXG_SERVICE_OF(DestroyPagingQueue, D3DDDI_DESTROYPAGINGQUEUE, DestroyPagingQueue)
W32K_DXG_SERVICE(DestroyProtectedSession)
W32K_DXG_SERVICE_OF(DestroySynchronizationObject, D3DKMT_DESTROYSYNCHRONIZATIONOBJECT, DestroySynchronizationObject)
W32K_DXG_SERVICE(EnumAdapters)
W32K_DXG_SERVICE(EnumAdapters2)
W32K_DXG_SERVICE_OF(Escape, D3DKMT_ESCAPE, Escape)
W32K_DXG_SERVICE_OF(Evict, D3DKMT_EVICT, Evict)
W32K_DXG_SERVICE(ExtractBundleObject)
W32K_DXG_SERVICE_OF(FlipOverlay, D3DKMT_FLIPOVERLAY, FlipOverlay)
W32K_DXG_SERVICE(FlushHeapTransitions)
W32K_DXG_SERVICE_OF(FreeGpuVirtualAddress, D3DKMT_FREEGPUVIRTUALADDRESS, FreeGpuVirtualAddress)
W32K_DXG_SERVICE_OF(GetAllocationPriority, D3DKMT_GETALLOCATIONPRIORITY, GetAllocationPriority)
W32K_DXG_SERVICE(GetContextInProcessSchedulingPriority)
W32K_DXG_SERVICE_OF(GetContextSchedulingPriority, D3DKMT_GETCONTEXTSCHEDULINGPRIORITY, GetContextSchedulingPriority)
W32K_DXG_SERVICE_OF(GetDWMVerticalBlankEvent, D3DKMT_GETVERTICALBLANKEVENT, GetDWMVerticalBlankEvent)
W32K_DXG_SERVICE_OF(GetDeviceState, D3DKMT_GETDEVICESTATE, GetDeviceState)
W32K_DXG_SERVICE_OF(GetDisplayModeList, D3DKMT_GETDISPLAYMODELIST, GetDisplayModeList)
W32K_DXG_SERVICE_OF(GetMultisampleMethodList, D3DKMT_GETMULTISAMPLEMETHODLIST, GetMultisampleMethodList)
W32K_DXG_SERVICE(GetOverlayState)
W32K_DXG_SERVICE(GetPostCompositionCaps)

/* The caller's rights are checked before its argument, so an unreadable argument is refused like any other */
NTSTATUS
NTAPI
NtGdiDdDDIGetPresentHistory(
    _Inout_opt_ PVOID Data)
{
    PAGED_CODE();
    return W32kCallDxgCaptured(Data, sizeof(D3DKMT_GETPRESENTHISTORY), (PW32K_DXG_CALL)D3DKMTGetPresentHistory, TRUE);
}

W32K_DXG_SERVICE(GetProcessDeviceRemovalSupport)
W32K_DXG_SERVICE(GetResourcePresentPrivateDriverData)

/* Windows 11 retired this service */
NTSTATUS
NTAPI
NtGdiDdDDIGetRuntimeData(
    _In_opt_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Data);
    return STATUS_NOT_IMPLEMENTED;
}

W32K_DXG_SERVICE_OF(GetScanLine, D3DKMT_GETSCANLINE, GetScanLine)
W32K_DXG_SERVICE(GetSetSwapChainMetadata)
W32K_DXG_SERVICE_OF(GetSharedPrimaryHandle, D3DKMT_GETSHAREDPRIMARYHANDLE, GetSharedPrimaryHandle)
W32K_DXG_SERVICE(GetSharedResourceAdapterLuid)
W32K_DXG_SERVICE_OF(InvalidateActiveVidPn, D3DKMT_INVALIDATEACTIVEVIDPN, InvalidateActiveVidPn)
W32K_DXG_SERVICE(InvalidateCache)
W32K_DXG_SERVICE_OF(Lock, D3DKMT_LOCK, Lock)
W32K_DXG_SERVICE(Lock2)
W32K_DXG_SERVICE_OF(MakeResident, D3DDDI_MAKERESIDENT, MakeResident)
W32K_DXG_SERVICE_OF(MapGpuVirtualAddress, D3DDDI_MAPGPUVIRTUALADDRESS, MapGpuVirtualAddress)
W32K_DXG_SERVICE(MarkDeviceAsError)
W32K_DXG_SERVICE_OF(OfferAllocations, D3DKMT_OFFERALLOCATIONS, OfferAllocations)
W32K_DXG_SERVICE(OpenAdapterFromDeviceName)

NTSTATUS
NTAPI
NtGdiDdDDIOpenAdapterFromHdc(
    _Inout_opt_ PVOID Data)
{
    PAGED_CODE();
    return W32kCallDxgCaptured(Data, sizeof(D3DKMT_OPENADAPTERFROMHDC), (PW32K_DXG_CALL)W32kOpenDcAdapter, FALSE);
}

W32K_DXG_SERVICE(OpenAdapterFromLuid)
W32K_DXG_SERVICE(OpenKeyedMutex)
W32K_DXG_SERVICE(OpenKeyedMutex2)
W32K_DXG_SERVICE(OpenKeyedMutexFromNtHandle)
W32K_DXG_SERVICE(OpenNtHandleFromName)
W32K_DXG_SERVICE(OpenProtectedSessionFromNtHandle)

NTSTATUS
NTAPI
NtGdiDdDDIOpenResource(
    _Inout_opt_ PVOID Data)
{
    PAGED_CODE();
    return W32kCallDxgCaptured(Data, sizeof(D3DKMT_OPENRESOURCE), (PW32K_DXG_CALL)D3dkmtBridgeOpenResourceEntries2, FALSE);
}

W32K_DXG_SERVICE(OpenSwapChain)
W32K_DXG_SERVICE(OpenSyncObjectFromNtHandle)
W32K_DXG_SERVICE(OpenSyncObjectFromNtHandle2)
W32K_DXG_SERVICE(OpenSyncObjectNtHandleFromName)
W32K_DXG_SERVICE_OF(OpenSynchronizationObject, D3DKMT_OPENSYNCHRONIZATIONOBJECT, OpenSynchronizationObject)
W32K_DXG_SERVICE_OF(PollDisplayChildren, D3DKMT_POLLDISPLAYCHILDREN, PollDisplayChildren)

/* A blt of the compositor that covers its whole output becomes a flip on the source of that output, so the picture is scanned out without a copy */
static
NTSTATUS
APIENTRY
W32kPresentCaptured(
    _Inout_ D3DKMT_PRESENT *Data)
{
    HWND Window = Data->hWindow;
    RECT Destination = Data->DstRect;
    D3DKMT_PRESENTFLAGS Flags = Data->Flags;
    UINT VidPnSourceId = Data->VidPnSourceId;
    ULONG Source;
    NTSTATUS Status;

    PAGED_CODE();

    if (!Flags.Blt || Flags.Flip || Data->hSource == 0 || Data->hDestination != 0 || Data->SubRectCnt != 0 || !Flags.SrcRectValid ||
        !Flags.DstRectValid || Window == NULL || !W32kIsCompositorOutputPresent(&Window, &Data->SrcRect, &Data->DstRect, &Source))
    {
        return D3DKMTPresent(Data);
    }
    ASSERT(Window == Data->hWindow);
    Data->Flags.Blt = 0;
    Data->Flags.Flip = 1;
    Data->Flags.RestrictVidPnSource = 1;
    Data->VidPnSourceId = Source;
    Data->DstRect = Data->SrcRect;
    Status = D3DKMTPresent(Data);
    Data->Flags = Flags;
    Data->VidPnSourceId = VidPnSourceId;
    Data->DstRect = Destination;
    return Status;
}

NTSTATUS
NTAPI
NtGdiDdDDIPresent(
    _Inout_opt_ PVOID Data)
{
    PAGED_CODE();
    return W32kCallDxgCaptured(Data, RXGK_D3DKMT_PRESENT_WIRE_SIZE, (PW32K_DXG_CALL)W32kPresentCaptured, FALSE);
}

W32K_DXG_SERVICE(PresentRedirected)
W32K_DXG_SERVICE_OF(QueryAdapterInfo, D3DKMT_QUERYADAPTERINFO, QueryAdapterInfo)
W32K_DXG_SERVICE_OF(QueryAllocationResidency, D3DKMT_QUERYALLOCATIONRESIDENCY, QueryAllocationResidency)
W32K_DXG_SERVICE(QueryClockCalibration)
W32K_DXG_SERVICE(QueryFSEBlock)
W32K_DXG_SERVICE(QueryProcessOfferInfo)
W32K_DXG_SERVICE(QueryProtectedSessionInfoFromNtHandle)
W32K_DXG_SERVICE(QueryProtectedSessionStatus)
W32K_DXG_SERVICE(QueryRemoteVidPnSourceFromGdiDisplayName)
W32K_DXG_SERVICE_OF(QueryResourceInfo, D3DKMT_QUERYRESOURCEINFO, QueryResourceInfo)
W32K_DXG_SERVICE_OF(QueryStatistics, D3DKMT_QUERYSTATISTICS, QueryStatistics)
W32K_DXG_SERVICE_OF(QueryVideoMemoryInfo, D3DKMT_QUERYVIDEOMEMORYINFO, QueryVideoMemoryInfo)
W32K_DXG_SERVICE_OF(ReclaimAllocations, D3DKMT_RECLAIMALLOCATIONS, ReclaimAllocations)
W32K_DXG_SERVICE(ReclaimAllocations2)
W32K_DXG_SERVICE(ReleaseKeyedMutex)
W32K_DXG_SERVICE(ReleaseKeyedMutex2)
W32K_DXG_SERVICE(ReleaseProcessVidPnSourceOwners)
W32K_DXG_SERVICE(ReleaseSwapChain)
W32K_DXG_SERVICE(RemoveSurfaceFromSwapChain)
W32K_DXG_SERVICE_OF(Render, D3DKMT_RENDER, Render)
W32K_DXG_SERVICE_OF(ReserveGpuVirtualAddress, D3DDDI_RESERVEGPUVIRTUALADDRESS, ReserveGpuVirtualAddress)
W32K_DXG_SERVICE_OF(SetAllocationPriority, D3DKMT_SETALLOCATIONPRIORITY, SetAllocationPriority)
W32K_DXG_SERVICE(SetContextInProcessSchedulingPriority)
W32K_DXG_SERVICE_OF(SetContextSchedulingPriority, D3DKMT_SETCONTEXTSCHEDULINGPRIORITY, SetContextSchedulingPriority)
W32K_DXG_SERVICE_OF(SetDisplayMode, D3DKMT_SETDISPLAYMODE, SetDisplayMode)
W32K_DXG_SERVICE(SetDodIndirectSwapchain)
W32K_DXG_SERVICE(SetFSEBlock)
W32K_DXG_SERVICE_OF(SetGammaRamp, D3DKMT_SETGAMMARAMP, SetGammaRamp)
W32K_DXG_SERVICE(SetHwProtectionTeardownRecovery)
W32K_DXG_SERVICE(SetMonitorColorSpaceTransform)
W32K_DXG_SERVICE_OF(SetQueuedLimit, D3DKMT_SETQUEUEDLIMIT, SetQueuedLimit)
W32K_DXG_SERVICE(SetStablePowerState)
W32K_DXG_SERVICE_OF(SetSyncRefreshCountWaitTarget, D3DKMT_SETSYNCREFRESHCOUNTWAITTARGET, SetSyncRefreshCountWaitTarget)
W32K_DXG_SERVICE(SetVidPnSourceHwProtection)
W32K_DXG_SERVICE_OF(SetVidPnSourceOwner, D3DKMT_SETVIDPNSOURCEOWNER2, SetVidPnSourceOwner2)
W32K_DXG_SERVICE_OF(SignalSynchronizationObject, D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2, SignalSynchronizationObject2)
W32K_DXG_SERVICE_OF(SignalSynchronizationObjectFromCpu, D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU, SignalSynchronizationObjectFromCpu)
W32K_DXG_SERVICE_OF(SignalSynchronizationObjectFromGpu, D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU, SignalSynchronizationObjectFromGpu)
W32K_DXG_SERVICE_OF(SignalSynchronizationObjectFromGpu2, D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2, SignalSynchronizationObjectFromGpu2)
W32K_DXG_SERVICE_OF(SubmitCommand, D3DKMT_SUBMITCOMMAND, SubmitCommand)
W32K_DXG_SERVICE(SubmitCommandToHwQueue)
W32K_DXG_SERVICE(SubmitSignalSyncObjectsToHwQueue)
W32K_DXG_SERVICE(SubmitWaitForSyncObjectsToHwQueue)
W32K_DXG_SERVICE(TrimProcessCommitment)
W32K_DXG_SERVICE(UnOrderedPresentSwapChain)
W32K_DXG_SERVICE_OF(Unlock, D3DKMT_UNLOCK, Unlock)
W32K_DXG_SERVICE(Unlock2)
W32K_DXG_SERVICE(UpdateAllocationProperty)
W32K_DXG_SERVICE_OF(UpdateGpuVirtualAddress, D3DKMT_UPDATEGPUVIRTUALADDRESS, UpdateGpuVirtualAddress)
W32K_DXG_SERVICE_OF(UpdateOverlay, D3DKMT_UPDATEOVERLAY, UpdateOverlay)
W32K_DXG_SERVICE_OF(WaitForIdle, D3DKMT_WAITFORIDLE, WaitForIdle)
W32K_DXG_SERVICE_OF(WaitForSynchronizationObject, D3DKMT_WAITFORSYNCHRONIZATIONOBJECT2, WaitForSynchronizationObject2)
W32K_DXG_SERVICE_OF(WaitForSynchronizationObjectFromCpu, D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU, WaitForSynchronizationObjectFromCpu)
W32K_DXG_SERVICE_OF(WaitForSynchronizationObjectFromGpu, D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU, WaitForSynchronizationObjectFromGpu)
W32K_DXG_SERVICE_OF(WaitForVerticalBlankEvent, D3DKMT_WAITFORVERTICALBLANKEVENT, WaitForVerticalBlankEvent)
W32K_DXG_SERVICE_OF(WaitForVerticalBlankEvent2, D3DKMT_WAITFORVERTICALBLANKEVENT2, WaitForVerticalBlankEvent2)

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

static
NTSTATUS
APIENTRY
W32kLockSharedPrimary(
    _In_ D3DKMT_SHAREDPRIMARYLOCKNOTIFICATION *Data)
{
    /* FIXME: no shared primary exists, so the lock is acknowledged without a notification */
    W32kNoteSharedPrimaryLock(Data->AdapterLuid, Data->VidPnSourceId, TRUE);
    return STATUS_SUCCESS;
}

/* Once a process has locked a source, every later unlock of that source by it succeeds */
static
NTSTATUS
APIENTRY
W32kUnlockSharedPrimary(
    _In_ D3DKMT_SHAREDPRIMARYUNLOCKNOTIFICATION *Data)
{
    BOOLEAN IsSource;
    NTSTATUS Status;

    if (W32kNoteSharedPrimaryLock(Data->AdapterLuid, Data->VidPnSourceId, FALSE))
        return STATUS_SUCCESS;
    if (!WddmHandOverIsActive())
        return D3DKMTSharedPrimaryUnLockNotification(Data);
    Status = WddmHandOverIsPresentSource(Data->AdapterLuid, Data->VidPnSourceId, &IsSource);
    if (!NT_SUCCESS(Status))
        return Status;
    return IsSource ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtGdiDdDDISharedPrimaryLockNotification(
    _In_ CONST D3DKMT_SHAREDPRIMARYLOCKNOTIFICATION *Data)
{
    PAGED_CODE();
    return W32kCallDxgCaptured((PVOID)Data, sizeof(*Data), (PW32K_DXG_CALL)W32kLockSharedPrimary, FALSE);
}

NTSTATUS
NTAPI
NtGdiDdDDISharedPrimaryUnLockNotification(
    _In_opt_ PVOID Data)
{
    PAGED_CODE();
    return W32kCallDxgCaptured(Data, sizeof(D3DKMT_SHAREDPRIMARYUNLOCKNOTIFICATION), (PW32K_DXG_CALL)W32kUnlockSharedPrimary, FALSE);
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
W32K_DXG_SERVICE(PresentMultiPlaneOverlay)
W32K_DXG_SERVICE(PresentMultiPlaneOverlay2)
W32K_DXG_SERVICE(PresentMultiPlaneOverlay3)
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
