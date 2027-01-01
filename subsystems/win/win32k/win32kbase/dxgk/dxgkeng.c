/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The calls the graphics kernel makes into the session's window manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <windef.h>
#include <d3dkmthk.h>
#include <libernt/rddm/rxgkinterface.h>
#include <libernt/rddm/rxgkntgdi.h>
#include <pseh/pseh2.h>
#include "wddm_bridge.h"

#define NDEBUG
#include <debug.h>

ULONG_PTR
NTAPI
DxgkEngDispatchNtGdiDdDDI(
    _In_ ULONG NativeOrdinal,
    _In_ ULONG_PTR Argument0,
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);

    switch (NativeOrdinal)
    {
        case 111: return (ULONG_PTR)D3DKMTAbandonSwapChain((PVOID)Argument0);
        case 112: return (ULONG_PTR)D3DKMTAcquireKeyedMutex((PVOID)Argument0);
        case 113: return (ULONG_PTR)D3DKMTAcquireKeyedMutex2((PVOID)Argument0);
        case 114: return (ULONG_PTR)D3DKMTAcquireSwapChain((PVOID)Argument0);
        case 115: return (ULONG_PTR)D3DKMTAddSurfaceToSwapChain((PVOID)Argument0);
        case 116: return (ULONG_PTR)D3DKMTAdjustFullscreenGamma((PVOID)Argument0);
        case 118: return (ULONG_PTR)D3DKMTChangeVideoMemoryReservation((PVOID)Argument0);
        case 120: return (ULONG_PTR)D3DKMTCheckMonitorPowerState((PVOID)Argument0);
        case 124: return (ULONG_PTR)D3DKMTCheckOcclusion((PVOID)Argument0);
        case 125: return (ULONG_PTR)D3DKMTCheckSharedResourceAccess((PVOID)Argument0);
        case 126: return (ULONG_PTR)D3DKMTCheckVidPnExclusiveOwnership((PVOID)Argument0);
        case 127: return (ULONG_PTR)D3DKMTCloseAdapter((PVOID)Argument0);
        case 128: return (ULONG_PTR)D3DKMTConfigureSharedResource((PVOID)Argument0);
        case 129: return (ULONG_PTR)D3DKMTCreateAllocation((PVOID)Argument0);
        case 130: return (ULONG_PTR)D3DKMTCreateBundleObject((PVOID)Argument0);
        case 131: return (ULONG_PTR)D3DKMTCreateContext((PVOID)Argument0);
        case 132: return (ULONG_PTR)D3DKMTCreateContextVirtual((PVOID)Argument0);
        case 133: return (ULONG_PTR)D3DKMTCreateDevice((PVOID)Argument0);
        case 134: return (ULONG_PTR)D3DKMTCreateHwContext((PVOID)Argument0);
        case 135: return (ULONG_PTR)D3DKMTCreateHwQueue((PVOID)Argument0);
        case 136: return (ULONG_PTR)D3DKMTCreateKeyedMutex((PVOID)Argument0);
        case 137: return (ULONG_PTR)D3DKMTCreateKeyedMutex2((PVOID)Argument0);
        case 138: return (ULONG_PTR)D3DKMTCreateOutputDupl((PVOID)Argument0);
        case 139: return (ULONG_PTR)D3DKMTCreateOverlay((PVOID)Argument0);
        case 140: return (ULONG_PTR)D3DKMTCreatePagingQueue((PVOID)Argument0);
        case 141: return (ULONG_PTR)D3DKMTCreateProtectedSession((PVOID)Argument0);
        case 142: return (ULONG_PTR)D3DKMTCreateSwapChain((PVOID)Argument0);
        case 143: return (ULONG_PTR)D3DKMTCreateSynchronizationObject((PVOID)Argument0);
        case 145: return (ULONG_PTR)D3DKMTDestroyAllocation((PVOID)Argument0);
        case 146: return (ULONG_PTR)D3DKMTDestroyAllocation2((PVOID)Argument0);
        case 147: return (ULONG_PTR)D3DKMTDestroyContext((PVOID)Argument0);
        case 148: return (ULONG_PTR)D3DKMTDestroyDevice((PVOID)Argument0);
        case 149: return (ULONG_PTR)D3DKMTDestroyHwContext((PVOID)Argument0);
        case 150: return (ULONG_PTR)D3DKMTDestroyHwQueue((PVOID)Argument0);
        case 151: return (ULONG_PTR)D3DKMTDestroyKeyedMutex((PVOID)Argument0);
        case 152: return (ULONG_PTR)D3DKMTDestroyOutputDupl((PVOID)Argument0);
        case 153: return (ULONG_PTR)D3DKMTDestroyOverlay((PVOID)Argument0);
        case 154: return (ULONG_PTR)D3DKMTDestroyPagingQueue((PVOID)Argument0);
        case 155: return (ULONG_PTR)D3DKMTDestroyProtectedSession((PVOID)Argument0);
        case 156: return (ULONG_PTR)D3DKMTDestroySynchronizationObject((PVOID)Argument0);
        case 160: return (ULONG_PTR)D3DKMTEnumAdapters((PVOID)Argument0);
        case 161: return (ULONG_PTR)D3DKMTEnumAdapters2((PVOID)Argument0);
        case 162: return (ULONG_PTR)D3DKMTEscape((PVOID)Argument0);
        case 163: return (ULONG_PTR)D3DKMTEvict((PVOID)Argument0);
        case 164: return (ULONG_PTR)D3DKMTExtractBundleObject((PVOID)Argument0);
        case 165: return (ULONG_PTR)D3DKMTFlipOverlay((PVOID)Argument0);
        case 166: return (ULONG_PTR)D3DKMTFlushHeapTransitions((PVOID)Argument0);
        case 167: return (ULONG_PTR)D3DKMTFreeGpuVirtualAddress((PVOID)Argument0);
        case 168: return (ULONG_PTR)D3DKMTGetAllocationPriority((PVOID)Argument0);
        case 170: return (ULONG_PTR)D3DKMTGetContextInProcessSchedulingPriority((PVOID)Argument0);
        case 171: return (ULONG_PTR)D3DKMTGetContextSchedulingPriority((PVOID)Argument0);
        case 172: return (ULONG_PTR)D3DKMTGetDWMVerticalBlankEvent((PVOID)Argument0);
        case 173: return (ULONG_PTR)D3DKMTGetDeviceState((PVOID)Argument0);
        case 174: return (ULONG_PTR)D3DKMTGetDisplayModeList((PVOID)Argument0);
        case 177: return (ULONG_PTR)D3DKMTGetMultisampleMethodList((PVOID)Argument0);
        case 178: return (ULONG_PTR)D3DKMTGetOverlayState((PVOID)Argument0);
        case 179: return (ULONG_PTR)D3DKMTGetPostCompositionCaps((PVOID)Argument0);
        case 180: return (ULONG_PTR)D3DKMTGetPresentHistory((PVOID)Argument0);
        case 181: return (ULONG_PTR)D3DKMTGetProcessDeviceRemovalSupport((PVOID)Argument0);
        case 184: return (ULONG_PTR)D3DKMTGetResourcePresentPrivateDriverData((PVOID)Argument0);
        case 185: return (ULONG_PTR)D3DKMTGetRuntimeData((PVOID)Argument0);
        case 186: return (ULONG_PTR)D3DKMTGetScanLine((PVOID)Argument0);
        case 187: return (ULONG_PTR)D3DKMTGetSetSwapChainMetadata((PVOID)Argument0);
        case 188: return (ULONG_PTR)D3DKMTGetSharedPrimaryHandle((PVOID)Argument0);
        case 189: return (ULONG_PTR)D3DKMTGetSharedResourceAdapterLuid((PVOID)Argument0);
        case 193: return (ULONG_PTR)D3DKMTInvalidateActiveVidPn((PVOID)Argument0);
        case 194: return (ULONG_PTR)D3DKMTInvalidateCache((PVOID)Argument0);
        case 195: return (ULONG_PTR)D3DKMTLock((PVOID)Argument0);
        case 196: return (ULONG_PTR)D3DKMTLock2((PVOID)Argument0);
        case 197: return (ULONG_PTR)D3DKMTMakeResident((PVOID)Argument0);
        case 198: return (ULONG_PTR)D3DKMTMapGpuVirtualAddress((PVOID)Argument0);
        case 199: return (ULONG_PTR)D3DKMTMarkDeviceAsError((PVOID)Argument0);
        case 205: return (ULONG_PTR)D3DKMTOfferAllocations((PVOID)Argument0);
        case 206: return (ULONG_PTR)D3DKMTOpenAdapterFromDeviceName((PVOID)Argument0);
        case 207: return (ULONG_PTR)D3DKMTOpenAdapterFromHdc((PVOID)Argument0);
        case 208: return (ULONG_PTR)D3DKMTOpenAdapterFromLuid((PVOID)Argument0);
        case 210: return (ULONG_PTR)D3DKMTOpenKeyedMutex((PVOID)Argument0);
        case 211: return (ULONG_PTR)D3DKMTOpenKeyedMutex2((PVOID)Argument0);
        case 212: return (ULONG_PTR)D3DKMTOpenKeyedMutexFromNtHandle((PVOID)Argument0);
        case 213: return (ULONG_PTR)D3DKMTOpenNtHandleFromName((PVOID)Argument0);
        case 214: return (ULONG_PTR)D3DKMTOpenProtectedSessionFromNtHandle((PVOID)Argument0);
        case 215: return (ULONG_PTR)D3DKMTOpenResource((PVOID)Argument0);
        case 217: return (ULONG_PTR)D3DKMTOpenSwapChain((PVOID)Argument0);
        case 218: return (ULONG_PTR)D3DKMTOpenSyncObjectFromNtHandle((PVOID)Argument0);
        case 219: return (ULONG_PTR)D3DKMTOpenSyncObjectFromNtHandle2((PVOID)Argument0);
        case 220: return (ULONG_PTR)D3DKMTOpenSyncObjectNtHandleFromName((PVOID)Argument0);
        case 221: return (ULONG_PTR)D3DKMTOpenSynchronizationObject((PVOID)Argument0);
        case 227: return (ULONG_PTR)D3DKMTPollDisplayChildren((PVOID)Argument0);
        case 228: return (ULONG_PTR)D3DKMTPresent((PVOID)Argument0);
        case 229: return (ULONG_PTR)D3DKMTPresentMultiPlaneOverlay((PVOID)Argument0);
        case 230: return (ULONG_PTR)D3DKMTPresentMultiPlaneOverlay2((PVOID)Argument0);
        case 231: return (ULONG_PTR)D3DKMTPresentMultiPlaneOverlay3((PVOID)Argument0);
        case 232: return (ULONG_PTR)D3DKMTPresentRedirected((PVOID)Argument0);
        case 233: return (ULONG_PTR)D3DKMTQueryAdapterInfo((PVOID)Argument0);
        case 234: return (ULONG_PTR)D3DKMTQueryAllocationResidency((PVOID)Argument0);
        case 235: return (ULONG_PTR)D3DKMTQueryClockCalibration((PVOID)Argument0);
        case 236: return (ULONG_PTR)D3DKMTQueryFSEBlock((PVOID)Argument0);
        case 237: return (ULONG_PTR)D3DKMTQueryProcessOfferInfo((PVOID)Argument0);
        case 238: return (ULONG_PTR)D3DKMTQueryProtectedSessionInfoFromNtHandle((PVOID)Argument0);
        case 239: return (ULONG_PTR)D3DKMTQueryProtectedSessionStatus((PVOID)Argument0);
        case 240: return (ULONG_PTR)D3DKMTQueryRemoteVidPnSourceFromGdiDisplayName((PVOID)Argument0);
        case 241: return (ULONG_PTR)D3DKMTQueryResourceInfo((PVOID)Argument0);
        case 243: return (ULONG_PTR)D3DKMTQueryStatistics((PVOID)Argument0);
        case 245: return (ULONG_PTR)D3DKMTQueryVideoMemoryInfo((PVOID)Argument0);
        case 246: return (ULONG_PTR)D3DKMTReclaimAllocations((PVOID)Argument0);
        case 247: return (ULONG_PTR)D3DKMTReclaimAllocations2((PVOID)Argument0);
        case 248: return (ULONG_PTR)D3DKMTReleaseKeyedMutex((PVOID)Argument0);
        case 249: return (ULONG_PTR)D3DKMTReleaseKeyedMutex2((PVOID)Argument0);
        case 250: return (ULONG_PTR)D3DKMTReleaseProcessVidPnSourceOwners((PVOID)Argument0);
        case 251: return (ULONG_PTR)D3DKMTReleaseSwapChain((PVOID)Argument0);
        case 252: return (ULONG_PTR)D3DKMTRemoveSurfaceFromSwapChain((PVOID)Argument0);
        case 253: return (ULONG_PTR)D3DKMTRender((PVOID)Argument0);
        case 254: return (ULONG_PTR)D3DKMTReserveGpuVirtualAddress((PVOID)Argument0);
        case 255: return (ULONG_PTR)D3DKMTSetAllocationPriority((PVOID)Argument0);
        case 256: return (ULONG_PTR)D3DKMTSetContextInProcessSchedulingPriority((PVOID)Argument0);
        case 257: return (ULONG_PTR)D3DKMTSetContextSchedulingPriority((PVOID)Argument0);
        case 258: return (ULONG_PTR)D3DKMTSetDisplayMode((PVOID)Argument0);
        case 259: return (ULONG_PTR)D3DKMTSetDodIndirectSwapchain((PVOID)Argument0);
        case 260: return (ULONG_PTR)D3DKMTSetFSEBlock((PVOID)Argument0);
        case 261: return (ULONG_PTR)D3DKMTSetGammaRamp((PVOID)Argument0);
        case 262: return (ULONG_PTR)D3DKMTSetHwProtectionTeardownRecovery((PVOID)Argument0);
        case 264: return (ULONG_PTR)D3DKMTSetMonitorColorSpaceTransform((PVOID)Argument0);
        case 268: return (ULONG_PTR)D3DKMTSetQueuedLimit((PVOID)Argument0);
        case 269: return (ULONG_PTR)D3DKMTSetStablePowerState((PVOID)Argument0);
        case 271: return (ULONG_PTR)D3DKMTSetSyncRefreshCountWaitTarget((PVOID)Argument0);
        case 272: return (ULONG_PTR)D3DKMTSetVidPnSourceHwProtection((PVOID)Argument0);
        case 273: return (ULONG_PTR)D3DKMTSetVidPnSourceOwner((PVOID)Argument0);
        case 276: return (ULONG_PTR)D3DKMTSignalSynchronizationObject((PVOID)Argument0);
        case 277: return (ULONG_PTR)D3DKMTSignalSynchronizationObjectFromCpu((PVOID)Argument0);
        case 278: return (ULONG_PTR)D3DKMTSignalSynchronizationObjectFromGpu((PVOID)Argument0);
        case 279: return (ULONG_PTR)D3DKMTSignalSynchronizationObjectFromGpu2((PVOID)Argument0);
        case 280: return (ULONG_PTR)D3DKMTSubmitCommand((PVOID)Argument0);
        case 281: return (ULONG_PTR)D3DKMTSubmitCommandToHwQueue((PVOID)Argument0);
        case 282: return (ULONG_PTR)D3DKMTSubmitSignalSyncObjectsToHwQueue((PVOID)Argument0);
        case 283: return (ULONG_PTR)D3DKMTSubmitWaitForSyncObjectsToHwQueue((PVOID)Argument0);
        case 284: return (ULONG_PTR)D3DKMTTrimProcessCommitment((PVOID)Argument0);
        case 285: return (ULONG_PTR)D3DKMTUnOrderedPresentSwapChain((PVOID)Argument0);
        case 286: return (ULONG_PTR)D3DKMTUnlock((PVOID)Argument0);
        case 287: return (ULONG_PTR)D3DKMTUnlock2((PVOID)Argument0);
        case 288: return (ULONG_PTR)D3DKMTUpdateAllocationProperty((PVOID)Argument0);
        case 289: return (ULONG_PTR)D3DKMTUpdateGpuVirtualAddress((PVOID)Argument0);
        case 290: return (ULONG_PTR)D3DKMTUpdateOverlay((PVOID)Argument0);
        case 291: return (ULONG_PTR)D3DKMTWaitForIdle((PVOID)Argument0);
        case 292: return (ULONG_PTR)D3DKMTWaitForSynchronizationObject((PVOID)Argument0);
        case 293: return (ULONG_PTR)D3DKMTWaitForSynchronizationObjectFromCpu((PVOID)Argument0);
        case 294: return (ULONG_PTR)D3DKMTWaitForSynchronizationObjectFromGpu((PVOID)Argument0);
        case 295: return (ULONG_PTR)D3DKMTWaitForVerticalBlankEvent((PVOID)Argument0);
        case 296: return (ULONG_PTR)D3DKMTWaitForVerticalBlankEvent2((PVOID)Argument0);
        case 183: return (ULONG_PTR)D3DKMTGetProcessSchedulingPriorityClass((HANDLE)Argument0, (D3DKMT_SCHEDULINGPRIORITYCLASS *)Argument1);
        case 267: return (ULONG_PTR)D3DKMTSetProcessSchedulingPriorityClass((HANDLE)Argument0, (D3DKMT_SCHEDULINGPRIORITYCLASS)Argument1);
        case 119: return (ULONG_PTR)WddmBridgeCheckExclusiveOwnership();
        case 121: return (ULONG_PTR)D3DKMTCheckMultiPlaneOverlaySupport((PVOID)Argument0);
        case 122: return (ULONG_PTR)D3DKMTCheckMultiPlaneOverlaySupport2((PVOID)Argument0);
        case 123: return (ULONG_PTR)D3DKMTCheckMultiPlaneOverlaySupport3((PVOID)Argument0);
        case 176: return (ULONG_PTR)D3DKMTGetMultiPlaneOverlayCaps((PVOID)Argument0);
        case 216: return (ULONG_PTR)D3DKMTOpenResourceFromNtHandle((PVOID)Argument0);
        case 222: return (ULONG_PTR)D3DKMTOutputDuplGetFrameInfo((PVOID)Argument0);
        case 223: return (ULONG_PTR)D3DKMTOutputDuplGetMetaData((PVOID)Argument0);
        case 224: return (ULONG_PTR)D3DKMTOutputDuplGetPointerShapeData((PVOID)Argument0);
        case 226: return (ULONG_PTR)D3DKMTOutputDuplReleaseFrame((PVOID)Argument0);
        case 242: return (ULONG_PTR)D3DKMTQueryResourceInfoFromNtHandle((PVOID)Argument0);
        case 244: return (ULONG_PTR)D3DKMTQueryVidPnExclusiveOwnership((PVOID)Argument0);
        case 275: return (ULONG_PTR)D3DKMTShareObjects((UINT)Argument0, (CONST D3DKMT_HANDLE *)Argument1, (POBJECT_ATTRIBUTES)Argument2, (DWORD)Argument3, (HANDLE *)Argument4);

        default:
            /* TODO: OutputDuplPresent */
            DPRINT1("DxgkEngDispatchNtGdiDdDDI: operation %lu is not implemented\n", NativeOrdinal);
            return (ULONG_PTR)STATUS_NOT_IMPLEMENTED;
    }
}

/* TODO: window redirection: the dirty regions, BLT presents and BLT targets of redirected windows */
BOOLEAN
NTAPI
DxgkEngAddRedirBitmapD3DDirtyRgn(
    _In_ ULONG_PTR SurfaceHandle,
    _In_reads_(DirtyRectCount) const RECT *DirtyRects,
    _In_ UINT DirtyRectCount,
    _In_reads_(ContextCount) const HANDLE *Contexts,
    _In_ UINT ContextCount)
{
    UNREFERENCED_PARAMETER(SurfaceHandle);
    UNREFERENCED_PARAMETER(DirtyRects);
    UNREFERENCED_PARAMETER(DirtyRectCount);
    UNREFERENCED_PARAMETER(Contexts);
    UNREFERENCED_PARAMETER(ContextCount);
    return FALSE;
}

NTSTATUS
NTAPI
DxgkEngQueryWindowPresentState(
    _In_ ULONG_PTR WindowHandle)
{
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;
    return W32kGetWindowPresentState((HWND)WindowHandle);
}

VOID
NTAPI
DxgkEngRefreshComposition(VOID)
{
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return;
    W32kRefreshComposition();
}

NTSTATUS
NTAPI
DxgkEngAdmitRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present)
{
    UNREFERENCED_PARAMETER(Present);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
DxgkEngIssueWindowBltTarget(
    _In_ ULONG_PTR WindowHandle,
    _Out_ PDXGKRNL_WINDOW_BLT_TARGET Target)
{
    UNREFERENCED_PARAMETER(WindowHandle);
    RtlZeroMemory(Target, sizeof(*Target));
    return STATUS_INVALID_HANDLE;
}

NTSTATUS
NTAPI
DxgkEngCancelWindowBltTarget(
    _In_ ULONG_PTR WindowHandle,
    _In_ ULONGLONG UpdateId)
{
    UNREFERENCED_PARAMETER(WindowHandle);
    UNREFERENCED_PARAMETER(UpdateId);
    return STATUS_INVALID_HANDLE;
}

NTSTATUS
NTAPI
DxgkEngQueryRedirectedBltClient(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _Out_ RECT *ClientRect)
{
    UNREFERENCED_PARAMETER(Present);
    RtlZeroMemory(ClientRect, sizeof(*ClientRect));
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
DxgkEngCancelRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present)
{
    UNREFERENCED_PARAMETER(Present);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
DxgkEngCompleteRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _In_reads_(DirtyRectCount) const RECT *DirtyRects,
    _In_ UINT DirtyRectCount,
    _In_reads_(ContextCount) const HANDLE *Contexts,
    _In_ UINT ContextCount)
{
    UNREFERENCED_PARAMETER(Present);
    UNREFERENCED_PARAMETER(DirtyRects);
    UNREFERENCED_PARAMETER(DirtyRectCount);
    UNREFERENCED_PARAMETER(Contexts);
    UNREFERENCED_PARAMETER(ContextCount);
    return STATUS_NOT_SUPPORTED;
}

BOOL
IntCompositionIsAttachedProcess(VOID)
{
    /* TODO: compositor attach: tell the attached composition process apart */
    return FALSE;
}

LONG
__cdecl
D3dkmtHandOverOpenAdapterFromHdc(
    _Inout_ D3DKMT_OPENADAPTERFROMHDC *Open)
{
    D3DKMT_OPENADAPTERFROMHDC Captured;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Open == NULL)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (ExGetPreviousMode() != KernelMode)
            ProbeForRead(Open, sizeof(*Open), 1);
        Captured = *Open;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return STATUS_INVALID_PARAMETER);
    }
    _SEH2_END;

    if (Captured.hDc == NULL)
        return STATUS_INVALID_PARAMETER;

    /* TODO: resolve the display device of the DC and open it with WddmHandOverOpenAdapter once kernel DCs exist */
    return STATUS_INVALID_PARAMETER;
}
