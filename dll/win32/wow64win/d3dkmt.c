/*
 * ReactOS WoW64 D3DKMT functions
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>
#include <string.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"

/*
 * gdi.c uses Wine's D3DKMT declarations.  Keep ReactOS additions in a
 * separate translation unit so that the current native WDDM structures can
 * be used without changing the Wine-synced source.
 */
#undef DXGKDDI_INTERFACE_VERSION
#define DXGKDDI_INTERFACE_VERSION 0x11007
#include "../../../sdk/include/ddk/d3dkmthk.h"

#include "wow64win_private.h"

W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateContext(D3DKMT_CREATECONTEXT *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyContext(const D3DKMT_DESTROYCONTEXT *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetSharedPrimaryHandle(D3DKMT_GETSHAREDPRIMARYHANDLE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDILock(D3DKMT_LOCK *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIPresent(D3DKMT_PRESENT *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIUnlock(const D3DKMT_UNLOCK *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIPresentMultiPlaneOverlay(const D3DKMT_PRESENT_MULTIPLANE_OVERLAY *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIPresentMultiPlaneOverlay2(const D3DKMT_PRESENT_MULTIPLANE_OVERLAY2 *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIPresentMultiPlaneOverlay3(const D3DKMT_PRESENT_MULTIPLANE_OVERLAY3 *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICheckMultiPlaneOverlaySupport(D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICheckMultiPlaneOverlaySupport2(D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT2 *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICheckMultiPlaneOverlaySupport3(D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT3 *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIConfigureSharedResource(const D3DKMT_CONFIGURESHAREDRESOURCE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateOutputDupl(const D3DKMT_CREATE_OUTPUTDUPL *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateProtectedSession(D3DKMT_CREATEPROTECTEDSESSION *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyOutputDupl(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetDWMVerticalBlankEvent(const D3DKMT_GETVERTICALBLANKEVENT *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetMultiPlaneOverlayCaps(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetPostCompositionCaps(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetPresentHistory(D3DKMT_GETPRESENTHISTORY *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetPresentQueueEvent(D3DKMT_HANDLE adapter, HANDLE *event);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetProcessDeviceRemovalSupport(D3DKMT_GETPROCESSDEVICEREMOVALSUPPORT *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIInvalidateActiveVidPn(const D3DKMT_INVALIDATEACTIVEVIDPN *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenProtectedSessionFromNtHandle(D3DKMT_OPENPROTECTEDSESSIONFROMNTHANDLE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOutputDuplGetFrameInfo(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOutputDuplGetMetaData(D3DKMT_OUTPUTDUPL_METADATA *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOutputDuplGetPointerShapeData(D3DKMT_OUTPUTDUPL_GET_POINTER_SHAPE_DATA *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOutputDuplPresent(const D3DKMT_OUTPUTDUPLPRESENT *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOutputDuplReleaseFrame(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIPresentRedirected(D3DKMT_PRESENT_REDIRECTED *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryClockCalibration(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryProcessOfferInfo(D3DKMT_QUERYPROCESSOFFERINFO *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryProtectedSessionInfoFromNtHandle(D3DKMT_QUERYPROTECTEDSESSIONINFOFROMNTHANDLE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryStatistics(D3DKMT_QUERYSTATISTICS *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryVidPnExclusiveOwnership(D3DKMT_QUERYVIDPNEXCLUSIVEOWNERSHIP *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetMonitorColorSpaceTransform(const D3DKMT_SET_COLORSPACE_TRANSFORM *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDITrimProcessCommitment(D3DKMT_TRIMPROCESSCOMMITMENT *desc);
W32KAPI NTSTATUS WINAPI NtDxgkCancelPresents(const D3DKMT_CANCEL_PRESENTS *desc);
W32KAPI NTSTATUS WINAPI NtDxgkConnectDoorbell(void *desc);
W32KAPI NTSTATUS WINAPI NtDxgkCreateDoorbell(D3DKMT_CREATE_DOORBELL *desc);
W32KAPI NTSTATUS WINAPI NtDxgkCreateNativeFence(D3DKMT_CREATENATIVEFENCE *desc);
W32KAPI NTSTATUS WINAPI NtDxgkDestroyDoorbell(void *desc);
W32KAPI NTSTATUS WINAPI NtDxgkNotifyWorkSubmission(void *desc);
W32KAPI NTSTATUS WINAPI NtDxgkOpenNativeFenceFromNtHandle(D3DKMT_OPENNATIVEFENCEFROMNTHANDLE *desc);
W32KAPI NTSTATUS WINAPI NtDxgkOutputDuplPresentToHwQueue(const D3DKMT_OUTPUTDUPLPRESENTTOHWQUEUE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIChangeVideoMemoryReservation(const D3DKMT_CHANGEVIDEOMEMORYRESERVATION *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreatePagingQueue(D3DKMT_CREATEPAGINGQUEUE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyPagingQueue(D3DDDI_DESTROYPAGINGQUEUE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIMapGpuVirtualAddress(D3DDDI_MAPGPUVIRTUALADDRESS *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIFreeGpuVirtualAddress(const D3DKMT_FREEGPUVIRTUALADDRESS *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIInvalidateCache(const D3DKMT_INVALIDATECACHE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIWaitForSynchronizationObjectFromGpu(const D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateAllocation(D3DKMT_CREATEALLOCATION *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetVidPnSourceOwner(const D3DKMT_SETVIDPNSOURCEOWNER2 *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenResource(D3DKMT_OPENRESOURCE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenResourceFromNtHandle(D3DKMT_OPENRESOURCEFROMNTHANDLE *desc);
W32KAPI BOOLEAN WINAPI NtGdiDdDDICheckExclusiveOwnership(void);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetProcessSchedulingPriorityClass(HANDLE process, D3DKMT_SCHEDULINGPRIORITYCLASS *priority);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetProcessSchedulingPriorityClass(HANDLE process, D3DKMT_SCHEDULINGPRIORITYCLASS priority);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIReleaseProcessVidPnSourceOwners(HANDLE process);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateContextVirtual(D3DKMT_CREATECONTEXTVIRTUAL *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDILock2(D3DKMT_LOCK2 *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIMakeResident(D3DDDI_MAKERESIDENT *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIEvict(D3DKMT_EVICT *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIUpdateGpuVirtualAddress(const D3DKMT_UPDATEGPUVIRTUALADDRESS *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISubmitCommand(const D3DKMT_SUBMITCOMMAND *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIRender(D3DKMT_RENDER *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryAllocationResidency(const D3DKMT_QUERYALLOCATIONRESIDENCY *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetAllocationPriority(const D3DKMT_SETALLOCATIONPRIORITY *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetAllocationPriority(const D3DKMT_GETALLOCATIONPRIORITY *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOfferAllocations(const D3DKMT_OFFERALLOCATIONS *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIReclaimAllocations(D3DKMT_RECLAIMALLOCATIONS *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIReclaimAllocations2(D3DKMT_RECLAIMALLOCATIONS2 *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetResourcePresentPrivateDriverData(D3DDDI_GETRESOURCEPRESENTPRIVATEDRIVERDATA *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIRegisterTrimNotification(D3DKMT_REGISTERTRIMNOTIFICATION *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIUnregisterTrimNotification(D3DKMT_UNREGISTERTRIMNOTIFICATION *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISignalSynchronizationObjectFromGpu(const D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISignalSynchronizationObjectFromGpu2(const D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateHwContext(D3DKMT_CREATEHWCONTEXT *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateHwQueue(D3DKMT_CREATEHWQUEUE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISubmitCommandToHwQueue(const D3DKMT_SUBMITCOMMANDTOHWQUEUE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISubmitWaitForSyncObjectsToHwQueue(const D3DKMT_SUBMITWAITFORSYNCOBJECTSTOHWQUEUE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISubmitSignalSyncObjectsToHwQueue(const D3DKMT_SUBMITSIGNALSYNCOBJECTSTOHWQUEUE *desc);
W32KAPI NTSTATUS WINAPI NtDxgkSubmitPresentToHwQueue(D3DKMT_SUBMITPRESENTTOHWQUEUE *desc);
W32KAPI NTSTATUS WINAPI NtDxgkSubmitPresentBltToHwQueue(const D3DKMT_SUBMITPRESENTBLTTOHWQUEUE *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateOverlay(D3DKMT_CREATEOVERLAY *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIUpdateOverlay(const D3DKMT_UPDATEOVERLAY *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIFlipOverlay(const D3DKMT_FLIPOVERLAY *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetDisplayModeList(D3DKMT_GETDISPLAYMODELIST *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetMultisampleMethodList(D3DKMT_GETMULTISAMPLEMETHODLIST *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetRuntimeData(const D3DKMT_GETRUNTIMEDATA *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetGammaRamp(const D3DKMT_SETGAMMARAMP *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIWaitForVerticalBlankEvent2(const D3DKMT_WAITFORVERTICALBLANKEVENT2 *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetSharedResourceAdapterLuid(D3DKMT_GETSHAREDRESOURCEADAPTERLUID *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICheckMonitorPowerState(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIWaitForVerticalBlankEvent(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIWaitForIdle(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyOverlay(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetContextSchedulingPriority(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetContextSchedulingPriority(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetDeviceState(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetScanLine(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIPollDisplayChildren(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetDisplayMode(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetDisplayPrivateDriverFormat(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISharedPrimaryLockNotification(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISharedPrimaryUnLockNotification(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISignalSynchronizationObject(const D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2 *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIWaitForSynchronizationObject(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIReserveGpuVirtualAddress(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetOverlayState(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICheckSharedResourceAccess(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIUnlock2(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyHwQueue(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyHwContext(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIUpdateAllocationProperty(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetStablePowerState(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetContextInProcessSchedulingPriority(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetContextInProcessSchedulingPriority(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetSyncRefreshCountWaitTarget(void *desc);
W32KAPI NTSTATUS WINAPI NtDxgkEnumAdapters3(D3DKMT_ENUMADAPTERS3 *desc);
W32KAPI NTSTATUS WINAPI NtDxgkIsFeatureEnabled(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetFSEBlock(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryFSEBlock(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIAdjustFullscreenGamma(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIDestroyProtectedSession(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIFlushHeapTransitions(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIMarkDeviceAsError(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryProtectedSessionStatus(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIQueryRemoteVidPnSourceFromGdiDisplayName(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetHwProtectionTeardownRecovery(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetVidPnSourceHwProtection(void *desc);
W32KAPI NTSTATUS WINAPI NtDxgkGetNativeFenceLogDetail(void *desc);
W32KAPI NTSTATUS WINAPI NtDxgkRegisterVailProcess(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateSwapChain(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIOpenSwapChain(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIAddSurfaceToSwapChain(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIRemoveSurfaceFromSwapChain(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIAbandonSwapChain(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIUnOrderedPresentSwapChain(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIAcquireSwapChain(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIReleaseSwapChain(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIGetSetSwapChainMetadata(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDISetDodIndirectSwapchain(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDICreateBundleObject(void *desc);
W32KAPI NTSTATUS WINAPI NtGdiDdDDIExtractBundleObject(void *desc);
W32KAPI NTSTATUS WINAPI NtCloseCompositionInputSink(HANDLE sink);

#define COMPOSITION_INPUT_KINDS 5

typedef struct
{
    ULONG type;
    HWND window;
    ULONGLONG reserved[5];
} COMPOSITION_INPUT_TARGET;

typedef struct
{
    ULONG size;
    COMPOSITION_INPUT_TARGET targets[COMPOSITION_INPUT_KINDS];
    ULONGLONG reserved;
} COMPOSITION_INPUT_SINK_DESC;

typedef struct
{
    ULONG type;
    ULONG window;
    ULONGLONG reserved[5];
} COMPOSITION_INPUT_TARGET32;

typedef struct
{
    ULONG size;
    COMPOSITION_INPUT_TARGET32 targets[COMPOSITION_INPUT_KINDS];
    ULONGLONG reserved;
} COMPOSITION_INPUT_SINK_DESC32;

C_ASSERT(FIELD_OFFSET(COMPOSITION_INPUT_SINK_DESC, targets[4]) == 0xe8);
C_ASSERT(FIELD_OFFSET(COMPOSITION_INPUT_SINK_DESC32, targets[4]) == 0xc8);

W32KAPI NTSTATUS WINAPI NtCreateCompositionInputSink(const COMPOSITION_INPUT_SINK_DESC *desc, HANDLE *sink);
W32KAPI NTSTATUS WINAPI NtCreateCompositionSurfaceHandle(OBJECT_ATTRIBUTES *attr, ACCESS_MASK access, HANDLE *handle);
W32KAPI NTSTATUS WINAPI NtDCompositionCreateConnection(BOOL flag, HANDLE event, HANDLE *connection);
W32KAPI NTSTATUS WINAPI NtDCompositionDestroyConnection(HANDLE connection);
W32KAPI NTSTATUS WINAPI NtDCompositionCreateChannel(UINT *channel, UINT *size, void **base);
W32KAPI NTSTATUS WINAPI NtDCompositionDestroyChannel(UINT channel);
W32KAPI NTSTATUS WINAPI NtDCompositionProcessChannelBatchBuffer(UINT channel, UINT size, UINT *count, BOOLEAN *state);
W32KAPI NTSTATUS WINAPI NtDCompositionCommitChannel(UINT channel, UINT *commit, BOOLEAN *state, ULONG flags, HANDLE sync, const void *commands, const UINT *resources, UINT count);

typedef struct
{
    D3DKMT_HANDLE hDevice;
    UINT NodeOrdinal;
    UINT EngineAffinity;
    D3DDDI_CREATECONTEXTFLAGS Flags;
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
    D3DKMT_CLIENTHINT ClientHint;
    D3DKMT_HANDLE hContext;
    ULONG pCommandBuffer;
    UINT CommandBufferSize;
    ULONG pAllocationList;
    UINT AllocationListSize;
    ULONG pPatchLocationList;
    UINT PatchLocationListSize;
    UINT64 CommandBuffer;
} D3DKMT_CREATECONTEXT32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DDDI_PAGINGQUEUE_PRIORITY Priority;
    D3DKMT_HANDLE hPagingQueue;
    D3DKMT_HANDLE hSyncObject;
    ULONG FenceValueCPUVirtualAddress;
    UINT PhysicalAdapterIndex;
} D3DKMT_CREATEPAGINGQUEUE32;

typedef struct
{
    D3DKMT_HANDLE hPagingQueue;
    UINT64 BaseAddress;
    UINT64 MinimumAddress;
    UINT64 MaximumAddress;
    D3DKMT_HANDLE hAllocation;
    UINT64 OffsetInPages;
    UINT64 SizeInPages;
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection;
    UINT64 DriverProtection;
    UINT Reserved0;
    UINT64 Reserved1;
    UINT64 VirtualAddress;
    UINT64 PagingFenceValue;
} D3DDDI_MAPGPUVIRTUALADDRESS32;

typedef struct
{
    D3DKMT_HANDLE hAdapter;
    UINT64 BaseAddress;
    UINT64 Size;
} D3DKMT_FREEGPUVIRTUALADDRESS32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hAllocation;
    UINT PrivateDriverData;
    UINT NumPages;
    ULONG pPages;
    ULONG pData;
    D3DDDICB_LOCKFLAGS Flags;
    UINT64 GpuVirtualAddress;
} D3DKMT_LOCK32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    UINT NumAllocations;
    ULONG phAllocations;
} D3DKMT_UNLOCK32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hAllocation;
    ULONG Offset;
    ULONG Length;
} D3DKMT_INVALIDATECACHE32;

typedef struct
{
    D3DKMT_HANDLE hContext;
    UINT ObjectCount;
    ULONG ObjectHandleArray;
    union
    {
        ULONG MonitoredFenceValueArray;
        UINT64 FenceValue;
        UINT64 Reserved[8];
    };
} D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU32;

typedef union
{
    struct
    {
        D3DKMT_PRESENT_MODEL Model;
        UINT TokenSize;
        BYTE Payload[1072];
    };
    UINT64 Alignment;
    BYTE Bytes[1080];
} D3DKMT_PRESENTHISTORYTOKEN32;

typedef struct
{
    UINT DirtyRectCount;
    ULONG pDirtyRects;
    UINT MoveRectCount;
    ULONG pMoveRects;
} D3DKMT_PRESENT_RGNS32;

typedef struct
{
    D3DKMT_HANDLE hContext;
    ULONG hWindow;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    D3DKMT_HANDLE hSource;
    D3DKMT_HANDLE hDestination;
    UINT Color;
    RECT DstRect;
    RECT SrcRect;
    UINT SubRectCnt;
    ULONG pSrcSubRects;
    UINT PresentCount;
    D3DDDI_FLIPINTERVAL_TYPE FlipInterval;
    D3DKMT_PRESENTFLAGS Flags;
    ULONG BroadcastContextCount;
    D3DKMT_HANDLE BroadcastContext[D3DDDI_MAX_BROADCAST_CONTEXT];
    ULONG PresentLimitSemaphore;
    D3DKMT_PRESENTHISTORYTOKEN32 PresentHistoryToken;
    ULONG pPresentRegions;
    D3DKMT_HANDLE hAdapter;
    UINT Duration;
    ULONG BroadcastSrcAllocation;
    ULONG BroadcastDstAllocation;
    UINT PrivateDriverDataSize;
    ULONG pPrivateDriverData;
    BOOLEAN bOptimizeForComposition;
} D3DKMT_PRESENT32;

typedef struct
{
    D3DKMT_HANDLE hAllocation;
    ULONG pSystemMem;
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    UINT Flags;
} D3DDDI_ALLOCATIONINFO32;

typedef struct
{
    D3DKMT_HANDLE hAllocation;
    ULONG pSystemMem;
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    UINT Flags;
    UINT64 GpuVirtualAddress;
    ULONG Priority;
    ULONG Reserved[5];
} D3DDDI_ALLOCATIONINFO2_32;

typedef struct
{
    D3DKMT_STANDARDALLOCATIONTYPE Type;
    ULONG Size;
    D3DKMT_CREATESTANDARDALLOCATIONFLAGS Flags;
} D3DKMT_CREATESTANDARDALLOCATION32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hResource;
    D3DKMT_HANDLE hGlobalShare;
    ULONG pPrivateRuntimeData;
    UINT PrivateRuntimeDataSize;
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
    UINT NumAllocations;
    ULONG pAllocationInfo;
    D3DKMT_CREATEALLOCATIONFLAGS Flags;
    ULONG hPrivateRuntimeResourceHandle;
} D3DKMT_CREATEALLOCATION32;

typedef struct
{
    D3DKMT_HANDLE hAllocation;
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
} D3DDDI_OPENALLOCATIONINFO32;

typedef struct
{
    D3DKMT_HANDLE hAllocation;
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
    UINT64 GpuVirtualAddress;
    ULONG Reserved[6];
} D3DDDI_OPENALLOCATIONINFO2_32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hGlobalShare;
    UINT NumAllocations;
    ULONG pOpenAllocationInfo;
    ULONG pPrivateRuntimeData;
    UINT PrivateRuntimeDataSize;
    ULONG pResourcePrivateDriverData;
    UINT ResourcePrivateDriverDataSize;
    ULONG pTotalPrivateDriverDataBuffer;
    UINT TotalPrivateDriverDataBufferSize;
    D3DKMT_HANDLE hResource;
} D3DKMT_OPENRESOURCE32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    ULONG hNtHandle;
    UINT NumAllocations;
    ULONG pOpenAllocationInfo2;
    UINT PrivateRuntimeDataSize;
    ULONG pPrivateRuntimeData;
    UINT ResourcePrivateDriverDataSize;
    ULONG pResourcePrivateDriverData;
    UINT TotalPrivateDriverDataBufferSize;
    ULONG pTotalPrivateDriverDataBuffer;
    D3DKMT_HANDLE hResource;
    D3DKMT_HANDLE hKeyedMutex;
    ULONG pKeyedMutexPrivateRuntimeData;
    UINT KeyedMutexPrivateRuntimeDataSize;
    D3DKMT_HANDLE hSyncObject;
} D3DKMT_OPENRESOURCEFROMNTHANDLE32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    UINT NodeOrdinal;
    UINT EngineAffinity;
    D3DDDI_CREATECONTEXTFLAGS Flags;
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
    D3DKMT_CLIENTHINT ClientHint;
    D3DKMT_HANDLE hContext;
} D3DKMT_CREATECONTEXTVIRTUAL32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hAllocation;
    D3DDDICB_LOCK2FLAGS Flags;
    ULONG pData;
} D3DKMT_LOCK2_32;

typedef struct
{
    D3DKMT_HANDLE hPagingQueue;
    UINT NumAllocations;
    ULONG AllocationList;
    ULONG PriorityList;
    D3DDDI_MAKERESIDENT_FLAGS Flags;
    UINT64 PagingFenceValue;
    UINT64 NumBytesToTrim;
} D3DDDI_MAKERESIDENT32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    UINT NumAllocations;
    ULONG AllocationList;
    D3DDDI_EVICT_FLAGS Flags;
    UINT64 NumBytesToTrim;
} D3DKMT_EVICT32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hContext;
    D3DKMT_HANDLE hFenceObject;
    UINT NumOperations;
    ULONG Operations;
    ULONG Reserved0;
    UINT64 Reserved1;
    UINT64 FenceValue;
    UINT Flags;
} D3DKMT_UPDATEGPUVIRTUALADDRESS32;

typedef struct
{
    UINT64 Commands;
    UINT CommandLength;
    D3DKMT_SUBMITCOMMANDFLAGS Flags;
    UINT64 PresentHistoryToken;
    UINT BroadcastContextCount;
    D3DKMT_HANDLE BroadcastContext[D3DDDI_MAX_BROADCAST_CONTEXT];
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
    UINT NumPrimaries;
    D3DKMT_HANDLE WrittenPrimaries[D3DDDI_MAX_WRITTEN_PRIMARIES];
    UINT NumHistoryBuffers;
    ULONG HistoryBufferArray;
} D3DKMT_SUBMITCOMMAND32;

typedef struct
{
    D3DKMT_HANDLE hContext;
    UINT CommandOffset;
    UINT CommandLength;
    UINT AllocationCount;
    UINT PatchLocationCount;
    ULONG pNewCommandBuffer;
    UINT NewCommandBufferSize;
    ULONG pNewAllocationList;
    UINT NewAllocationListSize;
    ULONG pNewPatchLocationList;
    UINT NewPatchLocationListSize;
    D3DKMT_RENDERFLAGS Flags;
    UINT64 PresentHistoryToken;
    ULONG BroadcastContextCount;
    D3DKMT_HANDLE BroadcastContext[D3DDDI_MAX_BROADCAST_CONTEXT];
    ULONG QueuedBufferCount;
    UINT64 NewCommandBuffer;
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
} D3DKMT_RENDER32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hResource;
    ULONG phAllocationList;
    UINT AllocationCount;
    ULONG pResidencyStatus;
} D3DKMT_QUERYALLOCATIONRESIDENCY32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hResource;
    ULONG phAllocationList;
    UINT AllocationCount;
    ULONG pPriorities;
} D3DKMT_ALLOCATIONPRIORITY32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    ULONG pResources;
    ULONG HandleList;
    UINT NumAllocations;
    D3DKMT_OFFER_PRIORITY Priority;
    D3DKMT_OFFER_FLAGS Flags;
} D3DKMT_OFFERALLOCATIONS32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    ULONG pResources;
    ULONG HandleList;
    ULONG pDiscarded;
    UINT NumAllocations;
} D3DKMT_RECLAIMALLOCATIONS32;

typedef struct
{
    D3DKMT_HANDLE hPagingQueue;
    UINT NumAllocations;
    ULONG pResources;
    ULONG HandleList;
    ULONG pResults;
    UINT64 PagingFenceValue;
} D3DKMT_RECLAIMALLOCATIONS2_32;

typedef struct
{
    D3DKMT_HANDLE hResource;
    UINT PrivateDriverDataSize;
    ULONG pPrivateDriverData;
} D3DDDI_GETRESOURCEPRESENTPRIVATEDRIVERDATA32;

typedef struct
{
    LUID AdapterLuid;
    D3DKMT_HANDLE hDevice;
    ULONG Callback;
    ULONG Context;
    ULONG Handle;
} D3DKMT_REGISTERTRIMNOTIFICATION32;

typedef struct
{
    ULONG Handle;
    ULONG Callback;
} D3DKMT_UNREGISTERTRIMNOTIFICATION32;

typedef struct
{
    D3DKMT_HANDLE hContext;
    UINT ObjectCount;
    D3DKMT_HANDLE ObjectHandleArray[D3DDDI_MAX_OBJECT_SIGNALED];
    D3DDDICB_SIGNALFLAGS Flags;
    ULONG BroadcastContextCount;
    D3DKMT_HANDLE BroadcastContext[D3DDDI_MAX_BROADCAST_CONTEXT];
    union
    {
        UINT64 FenceValue;
        ULONG CpuEventHandle;
        UINT64 Reserved[8];
    };
} D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2_32;

typedef struct
{
    D3DKMT_HANDLE hContext;
    UINT ObjectCount;
    ULONG ObjectHandleArray;
    union
    {
        ULONG MonitoredFenceValueArray;
        UINT64 Reserved[8];
    };
} D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU32;

typedef struct
{
    UINT ObjectCount;
    ULONG ObjectHandleArray;
    D3DDDICB_SIGNALFLAGS Flags;
    ULONG BroadcastContextCount;
    ULONG BroadcastContextArray;
    union
    {
        ULONG CpuEventHandle;
        ULONG MonitoredFenceValueArray;
        UINT64 Reserved[8];
    };
} D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2_32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    UINT NodeOrdinal;
    UINT EngineAffinity;
    D3DDDI_CREATEHWCONTEXTFLAGS Flags;
    UINT PrivateDriverDataSize;
    ULONG pPrivateDriverData;
    D3DKMT_HANDLE hHwContext;
} D3DKMT_CREATEHWCONTEXT32;

typedef struct
{
    D3DKMT_HANDLE hHwContext;
    D3DDDI_CREATEHWQUEUEFLAGS Flags;
    UINT PrivateDriverDataSize;
    ULONG pPrivateDriverData;
    D3DKMT_HANDLE hHwQueue;
    D3DKMT_HANDLE hHwQueueProgressFence;
    ULONG HwQueueProgressFenceCPUVirtualAddress;
    UINT64 HwQueueProgressFenceGPUVirtualAddress;
} D3DKMT_CREATEHWQUEUE32;

typedef struct
{
    D3DKMT_HANDLE hHwQueue;
    UINT64 HwQueueProgressFenceId;
    UINT64 CommandBuffer;
    UINT CommandLength;
    UINT PrivateDriverDataSize;
    ULONG pPrivateDriverData;
    UINT NumPrimaries;
    ULONG WrittenPrimaries;
} D3DKMT_SUBMITCOMMANDTOHWQUEUE32;

typedef struct
{
    D3DKMT_HANDLE hHwQueue;
    UINT ObjectCount;
    ULONG ObjectHandleArray;
    ULONG FenceValueArray;
} D3DKMT_SUBMITWAITFORSYNCOBJECTSTOHWQUEUE32;

typedef struct
{
    D3DDDICB_SIGNALFLAGS Flags;
    ULONG BroadcastHwQueueCount;
    ULONG BroadcastHwQueueArray;
    UINT ObjectCount;
    ULONG ObjectHandleArray;
    ULONG FenceValueArray;
} D3DKMT_SUBMITSIGNALSYNCOBJECTSTOHWQUEUE32;

typedef struct
{
    ULONG hHwQueues;
    D3DKMT_PRESENT32 PrivatePresentData;
} D3DKMT_SUBMITPRESENTTOHWQUEUE32;

typedef struct
{
    D3DKMT_HANDLE hHwQueue;
    UINT64 HwQueueProgressFenceId;
    D3DKMT_PRESENT32 PrivatePresentData;
} D3DKMT_SUBMITPRESENTBLTTOHWQUEUE32;

typedef struct
{
    D3DKMT_HANDLE hAllocation;
    D3DDDIRECT DstRect;
    D3DDDIRECT SrcRect;
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
} D3DDDI_KERNELOVERLAYINFO32;

typedef struct
{
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    D3DKMT_HANDLE hDevice;
    D3DDDI_KERNELOVERLAYINFO32 OverlayInfo;
    D3DKMT_HANDLE hOverlay;
} D3DKMT_CREATEOVERLAY32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hOverlay;
    D3DDDI_KERNELOVERLAYINFO32 OverlayInfo;
} D3DKMT_UPDATEOVERLAY32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DKMT_HANDLE hOverlay;
    D3DKMT_HANDLE hSource;
    ULONG pPrivateDriverData;
    UINT PrivateDriverDataSize;
} D3DKMT_FLIPOVERLAY32;

typedef struct
{
    D3DKMT_HANDLE hAdapter;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    ULONG pModeList;
    UINT ModeCount;
} D3DKMT_GETDISPLAYMODELIST32;

typedef struct
{
    D3DKMT_HANDLE hAdapter;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    UINT Width;
    UINT Height;
    D3DDDIFORMAT Format;
    ULONG pMethodList;
    UINT MethodCount;
} D3DKMT_GETMULTISAMPLEMETHODLIST32;

typedef struct
{
    D3DKMT_HANDLE hAdapter;
    D3DKMT_HANDLE hGlobalShare;
    ULONG pRuntimeData;
    UINT RuntimeDataSize;
} D3DKMT_GETRUNTIMEDATA32;

typedef struct
{
    D3DKMT_HANDLE hDevice;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    D3DDDI_GAMMARAMP_TYPE Type;
    ULONG pGammaRamp;
    UINT Size;
} D3DKMT_SETGAMMARAMP32;

typedef struct
{
    D3DKMT_HANDLE hAdapter;
    D3DKMT_HANDLE hDevice;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    UINT NumObjects;
    ULONG ObjectHandleArray[D3DKMT_MAX_WAITFORVERTICALBLANK_OBJECTS];
} D3DKMT_WAITFORVERTICALBLANKEVENT2_32;

typedef struct
{
    D3DKMT_HANDLE hGlobalShare;
    ULONG hNtHandle;
    LUID AdapterLuid;
} D3DKMT_GETSHAREDRESOURCEADAPTERLUID32;

C_ASSERT(sizeof(D3DKMT_CREATECONTEXT32) == 64);
C_ASSERT(FIELD_OFFSET(D3DKMT_CREATECONTEXT32, CommandBuffer) == 56);
C_ASSERT(sizeof(D3DKMT_CREATEPAGINGQUEUE32) == 24);
C_ASSERT(FIELD_OFFSET(D3DKMT_CREATEPAGINGQUEUE32, PhysicalAdapterIndex) == 20);
C_ASSERT(sizeof(D3DDDI_MAPGPUVIRTUALADDRESS32) == 104);
C_ASSERT(FIELD_OFFSET(D3DDDI_MAPGPUVIRTUALADDRESS32, hAllocation) == 32);
C_ASSERT(FIELD_OFFSET(D3DDDI_MAPGPUVIRTUALADDRESS32, VirtualAddress) == 88);
C_ASSERT(sizeof(D3DKMT_FREEGPUVIRTUALADDRESS32) == 24);
C_ASSERT(sizeof(D3DKMT_LOCK32) == 40);
C_ASSERT(FIELD_OFFSET(D3DKMT_LOCK32, GpuVirtualAddress) == 32);
C_ASSERT(sizeof(D3DKMT_UNLOCK32) == 12);
C_ASSERT(sizeof(D3DKMT_INVALIDATECACHE32) == 16);
C_ASSERT(sizeof(D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU32) == 80);
C_ASSERT(FIELD_OFFSET(D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU32, Reserved) == 16);
C_ASSERT(sizeof(D3DKMT_PRESENTHISTORYTOKEN32) == 1080);
C_ASSERT(sizeof(D3DKMT_PRESENT_RGNS32) == 16);
C_ASSERT(sizeof(D3DKMT_PRESENT32) == 1456);
C_ASSERT(FIELD_OFFSET(D3DKMT_PRESENT32, PresentHistoryToken) == 344);
C_ASSERT(sizeof(D3DKMT_PRESENTHISTORYTOKEN32) == sizeof(D3DKMT_PRESENTHISTORYTOKEN));
C_ASSERT(FIELD_OFFSET(D3DKMT_PRESENTHISTORYTOKEN, Token.Blt) == 16);
C_ASSERT(FIELD_OFFSET(D3DKMT_PRESENT32, pPresentRegions) == 1424);
C_ASSERT(FIELD_OFFSET(D3DKMT_PRESENT32, bOptimizeForComposition) == 1452);
C_ASSERT(sizeof(D3DDDI_ALLOCATIONINFO32) == 24);
C_ASSERT(sizeof(D3DDDI_ALLOCATIONINFO) == 40);
C_ASSERT(sizeof(D3DDDI_ALLOCATIONINFO2_32) == 56);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2_32, GpuVirtualAddress) == 24);
C_ASSERT(sizeof(D3DDDI_ALLOCATIONINFO2) == 96);
C_ASSERT(sizeof(D3DKMT_CREATESTANDARDALLOCATION32) == 12);
C_ASSERT(sizeof(D3DKMT_CREATESTANDARDALLOCATION) == 24);
C_ASSERT(sizeof(D3DKMT_CREATEALLOCATION32) == 44);
C_ASSERT(sizeof(D3DKMT_CREATEALLOCATION) == 72);
C_ASSERT(sizeof(D3DDDI_OPENALLOCATIONINFO32) == 12);
C_ASSERT(sizeof(D3DDDI_OPENALLOCATIONINFO) == 24);
C_ASSERT(sizeof(D3DDDI_OPENALLOCATIONINFO2_32) == 48);
C_ASSERT(FIELD_OFFSET(D3DDDI_OPENALLOCATIONINFO2_32, GpuVirtualAddress) == 16);
C_ASSERT(sizeof(D3DDDI_OPENALLOCATIONINFO2) == 80);
C_ASSERT(sizeof(D3DKMT_OPENRESOURCE32) == 44);
C_ASSERT(sizeof(D3DKMT_OPENRESOURCE) == 72);
C_ASSERT(sizeof(D3DKMT_OPENRESOURCEFROMNTHANDLE32) == 60);
C_ASSERT(sizeof(D3DKMT_OPENRESOURCEFROMNTHANDLE) == 104);
C_ASSERT(sizeof(D3DKMT_CREATECONTEXTVIRTUAL32) == 32);
C_ASSERT(FIELD_OFFSET(D3DKMT_CREATECONTEXTVIRTUAL32, hContext) == 28);
C_ASSERT(sizeof(D3DKMT_CREATECONTEXTVIRTUAL) == 40);
C_ASSERT(sizeof(D3DKMT_LOCK2_32) == 16);
C_ASSERT(FIELD_OFFSET(D3DKMT_LOCK2_32, pData) == 12);
C_ASSERT(sizeof(D3DKMT_LOCK2) == 24);
C_ASSERT(sizeof(D3DDDI_MAKERESIDENT32) == 40);
C_ASSERT(FIELD_OFFSET(D3DDDI_MAKERESIDENT32, PagingFenceValue) == 24);
C_ASSERT(sizeof(D3DDDI_MAKERESIDENT) == 48);
C_ASSERT(sizeof(D3DKMT_EVICT32) == 24);
C_ASSERT(FIELD_OFFSET(D3DKMT_EVICT32, NumBytesToTrim) == 16);
C_ASSERT(sizeof(D3DKMT_EVICT) == 32);
C_ASSERT(sizeof(D3DKMT_UPDATEGPUVIRTUALADDRESS32) == 48);
C_ASSERT(FIELD_OFFSET(D3DKMT_UPDATEGPUVIRTUALADDRESS32, Reserved1) == 24);
C_ASSERT(FIELD_OFFSET(D3DKMT_UPDATEGPUVIRTUALADDRESS32, Flags) == 40);
C_ASSERT(sizeof(D3DKMT_UPDATEGPUVIRTUALADDRESS) == 56);
C_ASSERT(sizeof(D3DKMT_SUBMITCOMMAND32) == 368);
C_ASSERT(FIELD_OFFSET(D3DKMT_SUBMITCOMMAND32, pPrivateDriverData) == 284);
C_ASSERT(FIELD_OFFSET(D3DKMT_SUBMITCOMMAND32, HistoryBufferArray) == 364);
C_ASSERT(sizeof(D3DKMT_SUBMITCOMMAND) == 384);
C_ASSERT(sizeof(D3DKMT_RENDER32) == 336);
C_ASSERT(FIELD_OFFSET(D3DKMT_RENDER32, PresentHistoryToken) == 48);
C_ASSERT(FIELD_OFFSET(D3DKMT_RENDER32, NewCommandBuffer) == 320);
C_ASSERT(FIELD_OFFSET(D3DKMT_RENDER32, PrivateDriverDataSize) == 332);
C_ASSERT(sizeof(D3DKMT_RENDER) == 368);
C_ASSERT(sizeof(D3DKMT_QUERYALLOCATIONRESIDENCY32) == 20);
C_ASSERT(sizeof(D3DKMT_QUERYALLOCATIONRESIDENCY) == 32);
C_ASSERT(sizeof(D3DKMT_ALLOCATIONPRIORITY32) == 20);
C_ASSERT(sizeof(D3DKMT_SETALLOCATIONPRIORITY) == 32);
C_ASSERT(sizeof(D3DKMT_GETALLOCATIONPRIORITY) == 32);
C_ASSERT(sizeof(D3DKMT_OFFERALLOCATIONS32) == 24);
C_ASSERT(sizeof(D3DKMT_OFFERALLOCATIONS) == 40);
C_ASSERT(sizeof(D3DKMT_RECLAIMALLOCATIONS32) == 20);
C_ASSERT(sizeof(D3DKMT_RECLAIMALLOCATIONS) == 40);
C_ASSERT(sizeof(D3DKMT_RECLAIMALLOCATIONS2_32) == 32);
C_ASSERT(FIELD_OFFSET(D3DKMT_RECLAIMALLOCATIONS2_32, PagingFenceValue) == 24);
C_ASSERT(sizeof(D3DKMT_RECLAIMALLOCATIONS2) == 40);
C_ASSERT(sizeof(D3DDDI_GETRESOURCEPRESENTPRIVATEDRIVERDATA32) == 12);
C_ASSERT(sizeof(D3DDDI_GETRESOURCEPRESENTPRIVATEDRIVERDATA) == 16);
C_ASSERT(sizeof(D3DKMT_REGISTERTRIMNOTIFICATION32) == 24);
C_ASSERT(sizeof(D3DKMT_REGISTERTRIMNOTIFICATION) == 40);
C_ASSERT(sizeof(D3DKMT_UNREGISTERTRIMNOTIFICATION32) == 8);
C_ASSERT(sizeof(D3DKMT_UNREGISTERTRIMNOTIFICATION) == 16);
C_ASSERT(sizeof(D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2_32) == 464);
C_ASSERT(FIELD_OFFSET(D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2_32, FenceValue) == 400);
C_ASSERT(sizeof(D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2) == 464);
C_ASSERT(sizeof(D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU32) == 80);
C_ASSERT(FIELD_OFFSET(D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU32, Reserved) == 16);
C_ASSERT(sizeof(D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU) == 80);
C_ASSERT(sizeof(D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2_32) == 88);
C_ASSERT(FIELD_OFFSET(D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2_32, Reserved) == 24);
C_ASSERT(sizeof(D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2) == 96);
C_ASSERT(sizeof(D3DKMT_CREATEHWCONTEXT32) == 28);
C_ASSERT(sizeof(D3DKMT_CREATEHWCONTEXT) == 40);
C_ASSERT(sizeof(D3DKMT_CREATEHWQUEUE32) == 40);
C_ASSERT(FIELD_OFFSET(D3DKMT_CREATEHWQUEUE32, HwQueueProgressFenceGPUVirtualAddress) == 32);
C_ASSERT(sizeof(D3DKMT_CREATEHWQUEUE) == 48);
C_ASSERT(sizeof(D3DKMT_SUBMITCOMMANDTOHWQUEUE32) == 48);
C_ASSERT(FIELD_OFFSET(D3DKMT_SUBMITCOMMANDTOHWQUEUE32, HwQueueProgressFenceId) == 8);
C_ASSERT(FIELD_OFFSET(D3DKMT_SUBMITCOMMANDTOHWQUEUE32, WrittenPrimaries) == 40);
C_ASSERT(sizeof(D3DKMT_SUBMITCOMMANDTOHWQUEUE) == 56);
C_ASSERT(sizeof(D3DKMT_SUBMITWAITFORSYNCOBJECTSTOHWQUEUE32) == 16);
C_ASSERT(sizeof(D3DKMT_SUBMITWAITFORSYNCOBJECTSTOHWQUEUE) == 24);
C_ASSERT(sizeof(D3DKMT_SUBMITSIGNALSYNCOBJECTSTOHWQUEUE32) == 24);
C_ASSERT(sizeof(D3DKMT_SUBMITSIGNALSYNCOBJECTSTOHWQUEUE) == 40);
C_ASSERT(sizeof(D3DKMT_SUBMITPRESENTTOHWQUEUE32) == 1464);
C_ASSERT(FIELD_OFFSET(D3DKMT_SUBMITPRESENTTOHWQUEUE32, PrivatePresentData) == 8);
C_ASSERT(sizeof(D3DKMT_SUBMITPRESENTTOHWQUEUE) == 1504);
C_ASSERT(sizeof(D3DKMT_SUBMITPRESENTBLTTOHWQUEUE32) == 1472);
C_ASSERT(FIELD_OFFSET(D3DKMT_SUBMITPRESENTBLTTOHWQUEUE32, PrivatePresentData) == 16);
C_ASSERT(sizeof(D3DKMT_SUBMITPRESENTBLTTOHWQUEUE) == 1512);
C_ASSERT(sizeof(D3DKMT_CREATEOVERLAY32) == 56);
C_ASSERT(FIELD_OFFSET(D3DKMT_CREATEOVERLAY32, hOverlay) == 52);
C_ASSERT(sizeof(D3DKMT_CREATEOVERLAY) == 72);
C_ASSERT(sizeof(D3DKMT_UPDATEOVERLAY32) == 52);
C_ASSERT(sizeof(D3DKMT_UPDATEOVERLAY) == 64);
C_ASSERT(sizeof(D3DKMT_FLIPOVERLAY32) == 20);
C_ASSERT(sizeof(D3DKMT_FLIPOVERLAY) == 32);
C_ASSERT(sizeof(D3DKMT_GETDISPLAYMODELIST32) == 16);
C_ASSERT(sizeof(D3DKMT_GETDISPLAYMODELIST) == 24);
C_ASSERT(sizeof(D3DKMT_GETMULTISAMPLEMETHODLIST32) == 28);
C_ASSERT(sizeof(D3DKMT_GETMULTISAMPLEMETHODLIST) == 40);
C_ASSERT(sizeof(D3DKMT_GETRUNTIMEDATA32) == 16);
C_ASSERT(sizeof(D3DKMT_GETRUNTIMEDATA) == 24);
C_ASSERT(sizeof(D3DKMT_SETGAMMARAMP32) == 20);
C_ASSERT(sizeof(D3DKMT_SETGAMMARAMP) == 32);
C_ASSERT(sizeof(D3DKMT_WAITFORVERTICALBLANKEVENT2_32) == 48);
C_ASSERT(sizeof(D3DKMT_WAITFORVERTICALBLANKEVENT2) == 80);
C_ASSERT(sizeof(D3DKMT_GETSHAREDRESOURCEADAPTERLUID32) == 16);
C_ASSERT(sizeof(D3DKMT_GETSHAREDRESOURCEADAPTERLUID) == 24);

struct trim_notification
{
    void *handle;
    ULONG callback;
};

static struct trim_notification *trim_notifications;
static ULONG trim_notification_count;
static RTL_SRWLOCK trim_notification_lock = RTL_SRWLOCK_INIT;

static NTSTATUS present_32to64(const D3DKMT_PRESENT32 *desc32, D3DKMT_PRESENT *desc,
                               D3DKMT_PRESENT_RGNS *regions)
{
    const D3DKMT_PRESENT_RGNS32 *regions32;

    if ((desc32->PresentHistoryToken.Model != D3DKMT_PM_UNINITIALIZED &&
         desc32->PresentHistoryToken.Model != D3DKMT_PM_REDIRECTED_BLT) ||
        desc32->PresentHistoryToken.TokenSize != 0)
    {
        return STATUS_NOT_SUPPORTED;
    }

    memset(desc, 0, sizeof(*desc));
    if (desc32->PresentHistoryToken.Model == D3DKMT_PM_REDIRECTED_BLT)
        memcpy(&desc->PresentHistoryToken, &desc32->PresentHistoryToken, sizeof(desc->PresentHistoryToken));
    desc->hContext = desc32->hContext;
    desc->hWindow = LongToHandle(desc32->hWindow);
    desc->VidPnSourceId = desc32->VidPnSourceId;
    desc->hSource = desc32->hSource;
    desc->hDestination = desc32->hDestination;
    desc->Color = desc32->Color;
    desc->DstRect = desc32->DstRect;
    desc->SrcRect = desc32->SrcRect;
    desc->SubRectCnt = desc32->SubRectCnt;
    desc->pSrcSubRects = ULongToPtr(desc32->pSrcSubRects);
    desc->PresentCount = desc32->PresentCount;
    desc->FlipInterval = desc32->FlipInterval;
    desc->Flags = desc32->Flags;
    desc->BroadcastContextCount = desc32->BroadcastContextCount;
    memcpy(desc->BroadcastContext, desc32->BroadcastContext, sizeof(desc->BroadcastContext));
    desc->PresentLimitSemaphore = LongToHandle(desc32->PresentLimitSemaphore);

    regions32 = ULongToPtr(desc32->pPresentRegions);
    if (regions32)
    {
        regions->DirtyRectCount = regions32->DirtyRectCount;
        regions->pDirtyRects = ULongToPtr(regions32->pDirtyRects);
        regions->MoveRectCount = regions32->MoveRectCount;
        regions->pMoveRects = ULongToPtr(regions32->pMoveRects);
        desc->pPresentRegions = regions;
    }

    desc->hAdapter = desc32->hAdapter;
    desc->Duration = desc32->Duration;
    desc->BroadcastSrcAllocation = ULongToPtr(desc32->BroadcastSrcAllocation);
    desc->BroadcastDstAllocation = ULongToPtr(desc32->BroadcastDstAllocation);
    desc->PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc->pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    return STATUS_SUCCESS;
}

static void create_allocation_32to64(const D3DKMT_CREATEALLOCATION32 *desc32, D3DKMT_CREATEALLOCATION *desc,
                                     D3DKMT_CREATESTANDARDALLOCATION *standard)
{
    const D3DKMT_CREATESTANDARDALLOCATION32 *standard32;

    memset(desc, 0, sizeof(*desc));
    desc->hDevice = desc32->hDevice;
    desc->hResource = desc32->hResource;
    desc->hGlobalShare = desc32->hGlobalShare;
    desc->pPrivateRuntimeData = ULongToPtr(desc32->pPrivateRuntimeData);
    desc->PrivateRuntimeDataSize = desc32->PrivateRuntimeDataSize;
    desc->pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    standard32 = ULongToPtr(desc32->pPrivateDriverData);
    if (desc32->Flags.StandardAllocation && standard32)
    {
        memset(standard, 0, sizeof(*standard));
        standard->Type = standard32->Type;
        standard->ExistingHeapData.Size = standard32->Size;
        standard->Flags = standard32->Flags;
        desc->pStandardAllocation = standard;
    }
    desc->PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc->NumAllocations = desc32->NumAllocations;
    desc->Flags = desc32->Flags;
    desc->hPrivateRuntimeResourceHandle = UlongToHandle(desc32->hPrivateRuntimeResourceHandle);
}

static void open_resource_32to64(const D3DKMT_OPENRESOURCE32 *desc32, D3DKMT_OPENRESOURCE *desc)
{
    memset(desc, 0, sizeof(*desc));
    desc->hDevice = desc32->hDevice;
    desc->hGlobalShare = desc32->hGlobalShare;
    desc->NumAllocations = desc32->NumAllocations;
    desc->pPrivateRuntimeData = ULongToPtr(desc32->pPrivateRuntimeData);
    desc->PrivateRuntimeDataSize = desc32->PrivateRuntimeDataSize;
    desc->pResourcePrivateDriverData = ULongToPtr(desc32->pResourcePrivateDriverData);
    desc->ResourcePrivateDriverDataSize = desc32->ResourcePrivateDriverDataSize;
    desc->pTotalPrivateDriverDataBuffer = ULongToPtr(desc32->pTotalPrivateDriverDataBuffer);
    desc->TotalPrivateDriverDataBufferSize = desc32->TotalPrivateDriverDataBufferSize;
    desc->hResource = desc32->hResource;
}

static void overlay_info_32to64(const D3DDDI_KERNELOVERLAYINFO32 *info32, D3DDDI_KERNELOVERLAYINFO *info)
{
    info->hAllocation = info32->hAllocation;
    info->DstRect = info32->DstRect;
    info->SrcRect = info32->SrcRect;
    info->pPrivateDriverData = ULongToPtr(info32->pPrivateDriverData);
    info->PrivateDriverDataSize = info32->PrivateDriverDataSize;
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreateContext(UINT *args)
{
    D3DKMT_CREATECONTEXT32 *desc32 = get_desc(&args);
    D3DKMT_CREATECONTEXT desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDICreateContext(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.NodeOrdinal = desc32->NodeOrdinal;
    desc.EngineAffinity = desc32->EngineAffinity;
    desc.Flags = desc32->Flags;
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.ClientHint = desc32->ClientHint;
    desc.hContext = desc32->hContext;
    desc.pCommandBuffer = ULongToPtr(desc32->pCommandBuffer);
    desc.CommandBufferSize = desc32->CommandBufferSize;
    desc.pAllocationList = ULongToPtr(desc32->pAllocationList);
    desc.AllocationListSize = desc32->AllocationListSize;
    desc.pPatchLocationList = ULongToPtr(desc32->pPatchLocationList);
    desc.PatchLocationListSize = desc32->PatchLocationListSize;
    desc.CommandBuffer = desc32->CommandBuffer;

    status = NtGdiDdDDICreateContext(&desc);
    desc32->hContext = desc.hContext;
    desc32->pCommandBuffer = PtrToUlong(desc.pCommandBuffer);
    desc32->CommandBufferSize = desc.CommandBufferSize;
    desc32->pAllocationList = PtrToUlong(desc.pAllocationList);
    desc32->AllocationListSize = desc.AllocationListSize;
    desc32->pPatchLocationList = PtrToUlong(desc.pPatchLocationList);
    desc32->PatchLocationListSize = desc.PatchLocationListSize;
    desc32->CommandBuffer = desc.CommandBuffer;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIDestroyContext(UINT *args)
{
    const D3DKMT_DESTROYCONTEXT *desc32 = get_desc(&args);
    D3DKMT_DESTROYCONTEXT desc;

    if (!desc32) return NtGdiDdDDIDestroyContext(NULL);
    desc.hContext = desc32->hContext;
    return NtGdiDdDDIDestroyContext(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetSharedPrimaryHandle(UINT *args)
{
    D3DKMT_GETSHAREDPRIMARYHANDLE *desc32 = get_desc(&args);
    D3DKMT_GETSHAREDPRIMARYHANDLE desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIGetSharedPrimaryHandle(NULL);
    desc.hAdapter = desc32->hAdapter;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.hSharedPrimary = desc32->hSharedPrimary;
    status = NtGdiDdDDIGetSharedPrimaryHandle(&desc);
    desc32->hSharedPrimary = desc.hSharedPrimary;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDILock(UINT *args)
{
    D3DKMT_LOCK32 *desc32 = get_desc(&args);
    D3DKMT_LOCK desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDILock(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hAllocation = desc32->hAllocation;
    desc.PrivateDriverData = desc32->PrivateDriverData;
    desc.NumPages = desc32->NumPages;
    desc.pPages = ULongToPtr(desc32->pPages);
    desc.Flags = desc32->Flags;
    desc.pData = ULongToPtr(desc32->pData);
    desc.GpuVirtualAddress = desc32->GpuVirtualAddress;

    status = NtGdiDdDDILock(&desc);
    desc32->hAllocation = desc.hAllocation;
    desc32->pData = PtrToUlong(desc.pData);
    desc32->GpuVirtualAddress = desc.GpuVirtualAddress;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIPresent(UINT *args)
{
    D3DKMT_PRESENT32 *desc32 = get_desc(&args);
    D3DKMT_PRESENT_RGNS regions;
    D3DKMT_PRESENT desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIPresent(NULL);
    status = present_32to64(desc32, &desc, &regions);
    if (status) return status;
    desc.bOptimizeForComposition = desc32->bOptimizeForComposition;

    status = NtGdiDdDDIPresent(&desc);
    desc32->bOptimizeForComposition = desc.bOptimizeForComposition;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIUnlock(UINT *args)
{
    const D3DKMT_UNLOCK32 *desc32 = get_desc(&args);
    D3DKMT_UNLOCK desc;

    if (!desc32) return NtGdiDdDDIUnlock(NULL);
    desc.hDevice = desc32->hDevice;
    desc.NumAllocations = desc32->NumAllocations;
    desc.phAllocations = ULongToPtr(desc32->phAllocations);
    return NtGdiDdDDIUnlock(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreatePagingQueue(UINT *args)
{
    D3DKMT_CREATEPAGINGQUEUE32 *desc32 = get_desc(&args);
    D3DKMT_CREATEPAGINGQUEUE desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDICreatePagingQueue(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.Priority = desc32->Priority;
    desc.PhysicalAdapterIndex = desc32->PhysicalAdapterIndex;
    desc.hPagingQueue = desc32->hPagingQueue;
    desc.hSyncObject = desc32->hSyncObject;
    desc.FenceValueCPUVirtualAddress = ULongToPtr(desc32->FenceValueCPUVirtualAddress);

    status = NtGdiDdDDICreatePagingQueue(&desc);
    desc32->hPagingQueue = desc.hPagingQueue;
    desc32->hSyncObject = desc.hSyncObject;
    desc32->FenceValueCPUVirtualAddress = PtrToUlong(desc.FenceValueCPUVirtualAddress);
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIDestroyPagingQueue(UINT *args)
{
    const D3DDDI_DESTROYPAGINGQUEUE *desc32 = get_desc(&args);
    D3DDDI_DESTROYPAGINGQUEUE desc;

    if (!desc32) return NtGdiDdDDIDestroyPagingQueue(NULL);
    desc.hPagingQueue = desc32->hPagingQueue;
    return NtGdiDdDDIDestroyPagingQueue(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIMapGpuVirtualAddress(UINT *args)
{
    D3DDDI_MAPGPUVIRTUALADDRESS32 *desc32 = get_desc(&args);
    D3DDDI_MAPGPUVIRTUALADDRESS desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIMapGpuVirtualAddress(NULL);
    desc.hPagingQueue = desc32->hPagingQueue;
    desc.BaseAddress = desc32->BaseAddress;
    desc.MinimumAddress = desc32->MinimumAddress;
    desc.MaximumAddress = desc32->MaximumAddress;
    desc.hAllocation = desc32->hAllocation;
    desc.OffsetInPages = desc32->OffsetInPages;
    desc.SizeInPages = desc32->SizeInPages;
    desc.Protection = desc32->Protection;
    desc.DriverProtection = desc32->DriverProtection;
    desc.Reserved0 = desc32->Reserved0;
    desc.Reserved1 = desc32->Reserved1;
    desc.VirtualAddress = desc32->VirtualAddress;
    desc.PagingFenceValue = desc32->PagingFenceValue;

    status = NtGdiDdDDIMapGpuVirtualAddress(&desc);
    desc32->VirtualAddress = desc.VirtualAddress;
    desc32->PagingFenceValue = desc.PagingFenceValue;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIFreeGpuVirtualAddress(UINT *args)
{
    const D3DKMT_FREEGPUVIRTUALADDRESS32 *desc32 = get_desc(&args);
    D3DKMT_FREEGPUVIRTUALADDRESS desc;

    if (!desc32) return NtGdiDdDDIFreeGpuVirtualAddress(NULL);
    desc.hAdapter = desc32->hAdapter;
    desc.BaseAddress = desc32->BaseAddress;
    desc.Size = desc32->Size;
    return NtGdiDdDDIFreeGpuVirtualAddress(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIInvalidateCache(UINT *args)
{
    const D3DKMT_INVALIDATECACHE32 *desc32 = get_desc(&args);
    D3DKMT_INVALIDATECACHE desc;

    if (!desc32) return NtGdiDdDDIInvalidateCache(NULL);
    desc.hDevice = desc32->hDevice;
    desc.hAllocation = desc32->hAllocation;
    desc.Offset = desc32->Offset;
    desc.Length = desc32->Length;
    return NtGdiDdDDIInvalidateCache(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIWaitForSynchronizationObjectFromGpu(UINT *args)
{
    const D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU32 *desc32 = get_desc(&args);
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU desc;

    if (!desc32) return NtGdiDdDDIWaitForSynchronizationObjectFromGpu(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hContext = desc32->hContext;
    desc.ObjectCount = desc32->ObjectCount;
    desc.ObjectHandleArray = ULongToPtr(desc32->ObjectHandleArray);
    desc.MonitoredFenceValueArray = ULongToPtr(desc32->MonitoredFenceValueArray);
    return NtGdiDdDDIWaitForSynchronizationObjectFromGpu(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDICheckMonitorPowerState(UINT *args)
{
    return NtGdiDdDDICheckMonitorPowerState(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIWaitForVerticalBlankEvent(UINT *args)
{
    return NtGdiDdDDIWaitForVerticalBlankEvent(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIWaitForIdle(UINT *args)
{
    return NtGdiDdDDIWaitForIdle(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIDestroyOverlay(UINT *args)
{
    return NtGdiDdDDIDestroyOverlay(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetContextSchedulingPriority(UINT *args)
{
    return NtGdiDdDDIGetContextSchedulingPriority(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetContextSchedulingPriority(UINT *args)
{
    return NtGdiDdDDISetContextSchedulingPriority(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetDeviceState(UINT *args)
{
    return NtGdiDdDDIGetDeviceState(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetScanLine(UINT *args)
{
    return NtGdiDdDDIGetScanLine(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIPollDisplayChildren(UINT *args)
{
    return NtGdiDdDDIPollDisplayChildren(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetDisplayMode(UINT *args)
{
    return NtGdiDdDDISetDisplayMode(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetDisplayPrivateDriverFormat(UINT *args)
{
    return NtGdiDdDDISetDisplayPrivateDriverFormat(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISharedPrimaryLockNotification(UINT *args)
{
    return NtGdiDdDDISharedPrimaryLockNotification(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISharedPrimaryUnLockNotification(UINT *args)
{
    return NtGdiDdDDISharedPrimaryUnLockNotification(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIWaitForSynchronizationObject(UINT *args)
{
    return NtGdiDdDDIWaitForSynchronizationObject(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIReserveGpuVirtualAddress(UINT *args)
{
    return NtGdiDdDDIReserveGpuVirtualAddress(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetOverlayState(UINT *args)
{
    return NtGdiDdDDIGetOverlayState(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDICheckSharedResourceAccess(UINT *args)
{
    return NtGdiDdDDICheckSharedResourceAccess(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIUnlock2(UINT *args)
{
    return NtGdiDdDDIUnlock2(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIDestroyHwQueue(UINT *args)
{
    return NtGdiDdDDIDestroyHwQueue(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIDestroyHwContext(UINT *args)
{
    return NtGdiDdDDIDestroyHwContext(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIUpdateAllocationProperty(UINT *args)
{
    return NtGdiDdDDIUpdateAllocationProperty(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetStablePowerState(UINT *args)
{
    return NtGdiDdDDISetStablePowerState(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetContextInProcessSchedulingPriority(UINT *args)
{
    return NtGdiDdDDISetContextInProcessSchedulingPriority(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetContextInProcessSchedulingPriority(UINT *args)
{
    return NtGdiDdDDIGetContextInProcessSchedulingPriority(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetSyncRefreshCountWaitTarget(UINT *args)
{
    return NtGdiDdDDISetSyncRefreshCountWaitTarget(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtDxgkEnumAdapters3(UINT *args)
{
    struct
    {
        ULONGLONG Filter;
        ULONG NumAdapters;
        ULONG pAdapters;
    } *desc32 = get_desc(&args);
    D3DKMT_ENUMADAPTERS3 desc;
    NTSTATUS status;

    if (!desc32) return NtDxgkEnumAdapters3(NULL);
    desc.Filter.Value = desc32->Filter;
    desc.NumAdapters = desc32->NumAdapters;
    desc.pAdapters = ULongToPtr(desc32->pAdapters);
    status = NtDxgkEnumAdapters3(&desc);
    desc32->NumAdapters = desc.NumAdapters;
    return status;
}

NTSTATUS WINAPI wow64_NtDxgkIsFeatureEnabled(UINT *args)
{
    return NtDxgkIsFeatureEnabled(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetFSEBlock(UINT *args)
{
    return NtGdiDdDDISetFSEBlock(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIQueryFSEBlock(UINT *args)
{
    return NtGdiDdDDIQueryFSEBlock(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIAdjustFullscreenGamma(UINT *args)
{
    return NtGdiDdDDIAdjustFullscreenGamma(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIDestroyProtectedSession(UINT *args)
{
    return NtGdiDdDDIDestroyProtectedSession(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIFlushHeapTransitions(UINT *args)
{
    return NtGdiDdDDIFlushHeapTransitions(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIMarkDeviceAsError(UINT *args)
{
    return NtGdiDdDDIMarkDeviceAsError(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIQueryProtectedSessionStatus(UINT *args)
{
    return NtGdiDdDDIQueryProtectedSessionStatus(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIQueryRemoteVidPnSourceFromGdiDisplayName(UINT *args)
{
    return NtGdiDdDDIQueryRemoteVidPnSourceFromGdiDisplayName(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetHwProtectionTeardownRecovery(UINT *args)
{
    return NtGdiDdDDISetHwProtectionTeardownRecovery(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetVidPnSourceHwProtection(UINT *args)
{
    return NtGdiDdDDISetVidPnSourceHwProtection(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtDxgkGetNativeFenceLogDetail(UINT *args)
{
    return NtDxgkGetNativeFenceLogDetail(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtDxgkRegisterVailProcess(UINT *args)
{
    return NtDxgkRegisterVailProcess(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreateAllocation(UINT *args)
{
    D3DKMT_CREATEALLOCATION32 *desc32 = get_desc(&args);
    D3DKMT_CREATESTANDARDALLOCATION standard;
    D3DDDI_ALLOCATIONINFO2_32 *allocs32;
    D3DKMT_CREATEALLOCATION desc;
    NTSTATUS status;
    UINT i;

    if (!desc32) return NtGdiDdDDICreateAllocation(NULL);
    create_allocation_32to64(desc32, &desc, &standard);
    allocs32 = ULongToPtr(desc32->pAllocationInfo);
    if (allocs32 && desc32->NumAllocations)
    {
        desc.pAllocationInfo2 = Wow64AllocateTemp((SIZE_T)desc32->NumAllocations * sizeof(*desc.pAllocationInfo2));
        if (!desc.pAllocationInfo2) return STATUS_NO_MEMORY;
        memset(desc.pAllocationInfo2, 0, (SIZE_T)desc32->NumAllocations * sizeof(*desc.pAllocationInfo2));
        for (i = 0; i < desc32->NumAllocations; i++)
        {
            desc.pAllocationInfo2[i].hAllocation = allocs32[i].hAllocation;
            desc.pAllocationInfo2[i].pSystemMem = ULongToPtr(allocs32[i].pSystemMem);
            desc.pAllocationInfo2[i].pPrivateDriverData = ULongToPtr(allocs32[i].pPrivateDriverData);
            desc.pAllocationInfo2[i].PrivateDriverDataSize = allocs32[i].PrivateDriverDataSize;
            desc.pAllocationInfo2[i].VidPnSourceId = allocs32[i].VidPnSourceId;
            desc.pAllocationInfo2[i].Flags.Value = allocs32[i].Flags;
            desc.pAllocationInfo2[i].GpuVirtualAddress = allocs32[i].GpuVirtualAddress;
            desc.pAllocationInfo2[i].Priority = allocs32[i].Priority;
        }
    }
    desc.hResource = desc32->hResource;
    desc.hGlobalShare = desc32->hGlobalShare;

    status = NtGdiDdDDICreateAllocation(&desc);
    desc32->hResource = desc.hResource;
    desc32->hGlobalShare = desc.hGlobalShare;
    for (i = 0; desc.pAllocationInfo2 && i < desc32->NumAllocations; i++)
    {
        allocs32[i].hAllocation = desc.pAllocationInfo2[i].hAllocation;
        allocs32[i].GpuVirtualAddress = desc.pAllocationInfo2[i].GpuVirtualAddress;
    }
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIOpenResource(UINT *args)
{
    D3DKMT_OPENRESOURCE32 *desc32 = get_desc(&args);
    D3DDDI_OPENALLOCATIONINFO2_32 *allocs32;
    D3DKMT_OPENRESOURCE desc;
    NTSTATUS status;
    UINT i;

    if (!desc32) return NtGdiDdDDIOpenResource(NULL);
    open_resource_32to64(desc32, &desc);
    allocs32 = ULongToPtr(desc32->pOpenAllocationInfo);
    if (allocs32 && desc32->NumAllocations)
    {
        desc.pOpenAllocationInfo2 = Wow64AllocateTemp((SIZE_T)desc32->NumAllocations * sizeof(*desc.pOpenAllocationInfo2));
        if (!desc.pOpenAllocationInfo2) return STATUS_NO_MEMORY;
        memset(desc.pOpenAllocationInfo2, 0, (SIZE_T)desc32->NumAllocations * sizeof(*desc.pOpenAllocationInfo2));
        for (i = 0; i < desc32->NumAllocations; i++)
        {
            desc.pOpenAllocationInfo2[i].hAllocation = allocs32[i].hAllocation;
            desc.pOpenAllocationInfo2[i].pPrivateDriverData = ULongToPtr(allocs32[i].pPrivateDriverData);
            desc.pOpenAllocationInfo2[i].PrivateDriverDataSize = allocs32[i].PrivateDriverDataSize;
            desc.pOpenAllocationInfo2[i].GpuVirtualAddress = allocs32[i].GpuVirtualAddress;
        }
    }
    desc.TotalPrivateDriverDataBufferSize = desc32->TotalPrivateDriverDataBufferSize;
    desc.hResource = desc32->hResource;

    status = NtGdiDdDDIOpenResource(&desc);
    desc32->TotalPrivateDriverDataBufferSize = desc.TotalPrivateDriverDataBufferSize;
    desc32->hResource = desc.hResource;
    for (i = 0; desc.pOpenAllocationInfo2 && i < desc32->NumAllocations; i++)
    {
        allocs32[i].hAllocation = desc.pOpenAllocationInfo2[i].hAllocation;
        allocs32[i].pPrivateDriverData = PtrToUlong(desc.pOpenAllocationInfo2[i].pPrivateDriverData);
        allocs32[i].PrivateDriverDataSize = desc.pOpenAllocationInfo2[i].PrivateDriverDataSize;
        allocs32[i].GpuVirtualAddress = desc.pOpenAllocationInfo2[i].GpuVirtualAddress;
    }
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIOpenResourceFromNtHandle(UINT *args)
{
    D3DKMT_OPENRESOURCEFROMNTHANDLE32 *desc32 = get_desc(&args);
    D3DDDI_OPENALLOCATIONINFO2_32 *allocs32;
    D3DKMT_OPENRESOURCEFROMNTHANDLE desc;
    NTSTATUS status;
    UINT i;

    if (!desc32) return NtGdiDdDDIOpenResourceFromNtHandle(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hNtHandle = LongToHandle(desc32->hNtHandle);
    desc.NumAllocations = desc32->NumAllocations;
    desc.PrivateRuntimeDataSize = desc32->PrivateRuntimeDataSize;
    desc.pPrivateRuntimeData = ULongToPtr(desc32->pPrivateRuntimeData);
    desc.ResourcePrivateDriverDataSize = desc32->ResourcePrivateDriverDataSize;
    desc.pResourcePrivateDriverData = ULongToPtr(desc32->pResourcePrivateDriverData);
    desc.TotalPrivateDriverDataBufferSize = desc32->TotalPrivateDriverDataBufferSize;
    desc.pTotalPrivateDriverDataBuffer = ULongToPtr(desc32->pTotalPrivateDriverDataBuffer);
    desc.hResource = desc32->hResource;
    desc.hKeyedMutex = desc32->hKeyedMutex;
    desc.pKeyedMutexPrivateRuntimeData = ULongToPtr(desc32->pKeyedMutexPrivateRuntimeData);
    desc.KeyedMutexPrivateRuntimeDataSize = desc32->KeyedMutexPrivateRuntimeDataSize;
    desc.hSyncObject = desc32->hSyncObject;
    allocs32 = ULongToPtr(desc32->pOpenAllocationInfo2);
    if (allocs32 && desc32->NumAllocations)
    {
        desc.pOpenAllocationInfo2 = Wow64AllocateTemp((SIZE_T)desc32->NumAllocations * sizeof(*desc.pOpenAllocationInfo2));
        if (!desc.pOpenAllocationInfo2) return STATUS_NO_MEMORY;
        memset(desc.pOpenAllocationInfo2, 0, (SIZE_T)desc32->NumAllocations * sizeof(*desc.pOpenAllocationInfo2));
        for (i = 0; i < desc32->NumAllocations; i++)
        {
            desc.pOpenAllocationInfo2[i].hAllocation = allocs32[i].hAllocation;
            desc.pOpenAllocationInfo2[i].pPrivateDriverData = ULongToPtr(allocs32[i].pPrivateDriverData);
            desc.pOpenAllocationInfo2[i].PrivateDriverDataSize = allocs32[i].PrivateDriverDataSize;
            desc.pOpenAllocationInfo2[i].GpuVirtualAddress = allocs32[i].GpuVirtualAddress;
        }
    }

    status = NtGdiDdDDIOpenResourceFromNtHandle(&desc);
    desc32->PrivateRuntimeDataSize = desc.PrivateRuntimeDataSize;
    desc32->ResourcePrivateDriverDataSize = desc.ResourcePrivateDriverDataSize;
    desc32->TotalPrivateDriverDataBufferSize = desc.TotalPrivateDriverDataBufferSize;
    desc32->hResource = desc.hResource;
    desc32->hKeyedMutex = desc.hKeyedMutex;
    desc32->hSyncObject = desc.hSyncObject;
    for (i = 0; desc.pOpenAllocationInfo2 && i < desc32->NumAllocations; i++)
    {
        allocs32[i].hAllocation = desc.pOpenAllocationInfo2[i].hAllocation;
        allocs32[i].pPrivateDriverData = PtrToUlong(desc.pOpenAllocationInfo2[i].pPrivateDriverData);
        allocs32[i].PrivateDriverDataSize = desc.pOpenAllocationInfo2[i].PrivateDriverDataSize;
        allocs32[i].GpuVirtualAddress = desc.pOpenAllocationInfo2[i].GpuVirtualAddress;
    }
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDICheckExclusiveOwnership(UINT *args)
{
    return NtGdiDdDDICheckExclusiveOwnership();
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetProcessSchedulingPriorityClass(UINT *args)
{
    HANDLE process = get_handle(&args);
    D3DKMT_SCHEDULINGPRIORITYCLASS *priority = get_desc(&args);

    return NtGdiDdDDIGetProcessSchedulingPriorityClass(process, priority);
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetProcessSchedulingPriorityClass(UINT *args)
{
    HANDLE process = get_handle(&args);
    D3DKMT_SCHEDULINGPRIORITYCLASS priority = get_ulong(&args);

    return NtGdiDdDDISetProcessSchedulingPriorityClass(process, priority);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIReleaseProcessVidPnSourceOwners(UINT *args)
{
    HANDLE process = get_handle(&args);

    return NtGdiDdDDIReleaseProcessVidPnSourceOwners(process);
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreateContextVirtual(UINT *args)
{
    D3DKMT_CREATECONTEXTVIRTUAL32 *desc32 = get_desc(&args);
    D3DKMT_CREATECONTEXTVIRTUAL desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDICreateContextVirtual(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.NodeOrdinal = desc32->NodeOrdinal;
    desc.EngineAffinity = desc32->EngineAffinity;
    desc.Flags = desc32->Flags;
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.ClientHint = desc32->ClientHint;
    desc.hContext = desc32->hContext;

    status = NtGdiDdDDICreateContextVirtual(&desc);
    desc32->hContext = desc.hContext;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDILock2(UINT *args)
{
    D3DKMT_LOCK2_32 *desc32 = get_desc(&args);
    D3DKMT_LOCK2 desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDILock2(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hAllocation = desc32->hAllocation;
    desc.Flags = desc32->Flags;
    desc.pData = ULongToPtr(desc32->pData);

    status = NtGdiDdDDILock2(&desc);
    desc32->pData = PtrToUlong(desc.pData);
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIMakeResident(UINT *args)
{
    D3DDDI_MAKERESIDENT32 *desc32 = get_desc(&args);
    D3DDDI_MAKERESIDENT desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIMakeResident(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hPagingQueue = desc32->hPagingQueue;
    desc.NumAllocations = desc32->NumAllocations;
    desc.AllocationList = ULongToPtr(desc32->AllocationList);
    desc.PriorityList = ULongToPtr(desc32->PriorityList);
    desc.Flags = desc32->Flags;
    desc.PagingFenceValue = desc32->PagingFenceValue;
    desc.NumBytesToTrim = desc32->NumBytesToTrim;

    status = NtGdiDdDDIMakeResident(&desc);
    desc32->PagingFenceValue = desc.PagingFenceValue;
    desc32->NumBytesToTrim = desc.NumBytesToTrim;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIEvict(UINT *args)
{
    D3DKMT_EVICT32 *desc32 = get_desc(&args);
    D3DKMT_EVICT desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIEvict(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.NumAllocations = desc32->NumAllocations;
    desc.AllocationList = ULongToPtr(desc32->AllocationList);
    desc.Flags = desc32->Flags;
    desc.NumBytesToTrim = desc32->NumBytesToTrim;

    status = NtGdiDdDDIEvict(&desc);
    desc32->NumBytesToTrim = desc.NumBytesToTrim;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIUpdateGpuVirtualAddress(UINT *args)
{
    const D3DKMT_UPDATEGPUVIRTUALADDRESS32 *desc32 = get_desc(&args);
    D3DKMT_UPDATEGPUVIRTUALADDRESS desc;

    if (!desc32) return NtGdiDdDDIUpdateGpuVirtualAddress(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hContext = desc32->hContext;
    desc.hFenceObject = desc32->hFenceObject;
    desc.NumOperations = desc32->NumOperations;
    desc.Operations = ULongToPtr(desc32->Operations);
    desc.Reserved0 = desc32->Reserved0;
    desc.Reserved1 = desc32->Reserved1;
    desc.FenceValue = desc32->FenceValue;
    desc.Flags.Value = desc32->Flags;
    return NtGdiDdDDIUpdateGpuVirtualAddress(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDISubmitCommand(UINT *args)
{
    const D3DKMT_SUBMITCOMMAND32 *desc32 = get_desc(&args);
    D3DKMT_SUBMITCOMMAND desc;

    if (!desc32) return NtGdiDdDDISubmitCommand(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.Commands = desc32->Commands;
    desc.CommandLength = desc32->CommandLength;
    desc.Flags = desc32->Flags;
    desc.PresentHistoryToken = desc32->PresentHistoryToken;
    desc.BroadcastContextCount = desc32->BroadcastContextCount;
    memcpy(desc.BroadcastContext, desc32->BroadcastContext, sizeof(desc.BroadcastContext));
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.NumPrimaries = desc32->NumPrimaries;
    memcpy(desc.WrittenPrimaries, desc32->WrittenPrimaries, sizeof(desc.WrittenPrimaries));
    desc.NumHistoryBuffers = desc32->NumHistoryBuffers;
    desc.HistoryBufferArray = ULongToPtr(desc32->HistoryBufferArray);
    return NtGdiDdDDISubmitCommand(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIRender(UINT *args)
{
    D3DKMT_RENDER32 *desc32 = get_desc(&args);
    D3DKMT_RENDER desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIRender(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hContext = desc32->hContext;
    desc.CommandOffset = desc32->CommandOffset;
    desc.CommandLength = desc32->CommandLength;
    desc.AllocationCount = desc32->AllocationCount;
    desc.PatchLocationCount = desc32->PatchLocationCount;
    desc.NewCommandBufferSize = desc32->NewCommandBufferSize;
    desc.NewAllocationListSize = desc32->NewAllocationListSize;
    desc.NewPatchLocationListSize = desc32->NewPatchLocationListSize;
    desc.Flags = desc32->Flags;
    desc.PresentHistoryToken = desc32->PresentHistoryToken;
    desc.BroadcastContextCount = desc32->BroadcastContextCount;
    memcpy(desc.BroadcastContext, desc32->BroadcastContext, sizeof(desc.BroadcastContext));
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.pNewCommandBuffer = ULongToPtr(desc32->pNewCommandBuffer);
    desc.pNewAllocationList = ULongToPtr(desc32->pNewAllocationList);
    desc.pNewPatchLocationList = ULongToPtr(desc32->pNewPatchLocationList);
    desc.QueuedBufferCount = desc32->QueuedBufferCount;
    desc.NewCommandBuffer = desc32->NewCommandBuffer;

    status = NtGdiDdDDIRender(&desc);
    desc32->pNewCommandBuffer = PtrToUlong(desc.pNewCommandBuffer);
    desc32->NewCommandBufferSize = desc.NewCommandBufferSize;
    desc32->pNewAllocationList = PtrToUlong(desc.pNewAllocationList);
    desc32->NewAllocationListSize = desc.NewAllocationListSize;
    desc32->pNewPatchLocationList = PtrToUlong(desc.pNewPatchLocationList);
    desc32->NewPatchLocationListSize = desc.NewPatchLocationListSize;
    desc32->QueuedBufferCount = desc.QueuedBufferCount;
    desc32->NewCommandBuffer = desc.NewCommandBuffer;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIQueryAllocationResidency(UINT *args)
{
    const D3DKMT_QUERYALLOCATIONRESIDENCY32 *desc32 = get_desc(&args);
    D3DKMT_QUERYALLOCATIONRESIDENCY desc;

    if (!desc32) return NtGdiDdDDIQueryAllocationResidency(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hResource = desc32->hResource;
    desc.phAllocationList = ULongToPtr(desc32->phAllocationList);
    desc.AllocationCount = desc32->AllocationCount;
    desc.pResidencyStatus = ULongToPtr(desc32->pResidencyStatus);
    return NtGdiDdDDIQueryAllocationResidency(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetAllocationPriority(UINT *args)
{
    const D3DKMT_ALLOCATIONPRIORITY32 *desc32 = get_desc(&args);
    D3DKMT_SETALLOCATIONPRIORITY desc;

    if (!desc32) return NtGdiDdDDISetAllocationPriority(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hResource = desc32->hResource;
    desc.phAllocationList = ULongToPtr(desc32->phAllocationList);
    desc.AllocationCount = desc32->AllocationCount;
    desc.pPriorities = ULongToPtr(desc32->pPriorities);
    return NtGdiDdDDISetAllocationPriority(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetAllocationPriority(UINT *args)
{
    const D3DKMT_ALLOCATIONPRIORITY32 *desc32 = get_desc(&args);
    D3DKMT_GETALLOCATIONPRIORITY desc;

    if (!desc32) return NtGdiDdDDIGetAllocationPriority(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hResource = desc32->hResource;
    desc.phAllocationList = ULongToPtr(desc32->phAllocationList);
    desc.AllocationCount = desc32->AllocationCount;
    desc.pPriorities = ULongToPtr(desc32->pPriorities);
    return NtGdiDdDDIGetAllocationPriority(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIOfferAllocations(UINT *args)
{
    const D3DKMT_OFFERALLOCATIONS32 *desc32 = get_desc(&args);
    D3DKMT_OFFERALLOCATIONS desc;

    if (!desc32) return NtGdiDdDDIOfferAllocations(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.pResources = ULongToPtr(desc32->pResources);
    desc.HandleList = ULongToPtr(desc32->HandleList);
    desc.NumAllocations = desc32->NumAllocations;
    desc.Priority = desc32->Priority;
    desc.Flags = desc32->Flags;
    return NtGdiDdDDIOfferAllocations(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIReclaimAllocations(UINT *args)
{
    D3DKMT_RECLAIMALLOCATIONS32 *desc32 = get_desc(&args);
    D3DKMT_RECLAIMALLOCATIONS desc;

    if (!desc32) return NtGdiDdDDIReclaimAllocations(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.pResources = ULongToPtr(desc32->pResources);
    desc.HandleList = ULongToPtr(desc32->HandleList);
    desc.pDiscarded = ULongToPtr(desc32->pDiscarded);
    desc.NumAllocations = desc32->NumAllocations;
    return NtGdiDdDDIReclaimAllocations(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIReclaimAllocations2(UINT *args)
{
    D3DKMT_RECLAIMALLOCATIONS2_32 *desc32 = get_desc(&args);
    D3DKMT_RECLAIMALLOCATIONS2 desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIReclaimAllocations2(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hPagingQueue = desc32->hPagingQueue;
    desc.NumAllocations = desc32->NumAllocations;
    desc.pResources = ULongToPtr(desc32->pResources);
    desc.HandleList = ULongToPtr(desc32->HandleList);
    desc.pResults = ULongToPtr(desc32->pResults);
    desc.PagingFenceValue = desc32->PagingFenceValue;

    status = NtGdiDdDDIReclaimAllocations2(&desc);
    desc32->PagingFenceValue = desc.PagingFenceValue;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetResourcePresentPrivateDriverData(UINT *args)
{
    D3DDDI_GETRESOURCEPRESENTPRIVATEDRIVERDATA32 *desc32 = get_desc(&args);
    D3DDDI_GETRESOURCEPRESENTPRIVATEDRIVERDATA desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIGetResourcePresentPrivateDriverData(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hResource = desc32->hResource;
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);

    status = NtGdiDdDDIGetResourcePresentPrivateDriverData(&desc);
    desc32->PrivateDriverDataSize = desc.PrivateDriverDataSize;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIRegisterTrimNotification(UINT *args)
{
    D3DKMT_REGISTERTRIMNOTIFICATION32 *desc32 = get_desc(&args);
    D3DKMT_UNREGISTERTRIMNOTIFICATION unregister;
    D3DKMT_REGISTERTRIMNOTIFICATION desc;
    struct trim_notification *entries;
    NTSTATUS status;
    ULONG i;

    if (!desc32) return NtGdiDdDDIRegisterTrimNotification(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.AdapterLuid = desc32->AdapterLuid;
    desc.hDevice = desc32->hDevice;
    desc.Callback = ULongToPtr(desc32->Callback);
    desc.Context = ULongToPtr(desc32->Context);

    status = NtGdiDdDDIRegisterTrimNotification(&desc);
    if (status) return status;

    RtlAcquireSRWLockExclusive(&trim_notification_lock);
    for (i = 0; i < trim_notification_count; i++)
    {
        if (!trim_notifications[i].handle) break;
    }
    if (i == trim_notification_count)
    {
        if (trim_notifications)
        {
            entries = RtlReAllocateHeap(NtCurrentTeb()->Peb->ProcessHeap, HEAP_ZERO_MEMORY, trim_notifications,
                                        (trim_notification_count + 8) * sizeof(*entries));
        }
        else
        {
            entries = RtlAllocateHeap(NtCurrentTeb()->Peb->ProcessHeap, HEAP_ZERO_MEMORY, 8 * sizeof(*entries));
        }
        if (!entries)
        {
            RtlReleaseSRWLockExclusive(&trim_notification_lock);
            unregister.Handle = desc.Handle;
            unregister.Callback = desc.Callback;
            NtGdiDdDDIUnregisterTrimNotification(&unregister);
            return STATUS_NO_MEMORY;
        }
        trim_notifications = entries;
        trim_notification_count += 8;
    }
    trim_notifications[i].handle = desc.Handle;
    trim_notifications[i].callback = desc32->Callback;
    RtlReleaseSRWLockExclusive(&trim_notification_lock);

    desc32->Handle = i + 1;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIUnregisterTrimNotification(UINT *args)
{
    D3DKMT_UNREGISTERTRIMNOTIFICATION32 *desc32 = get_desc(&args);
    D3DKMT_UNREGISTERTRIMNOTIFICATION desc;
    NTSTATUS status;
    ULONG i;

    if (!desc32) return NtGdiDdDDIUnregisterTrimNotification(NULL);
    desc.Handle = NULL;
    desc.Callback = ULongToPtr(desc32->Callback);

    RtlAcquireSRWLockExclusive(&trim_notification_lock);
    if (desc32->Handle)
    {
        if (desc32->Handle > trim_notification_count ||
            !trim_notifications[desc32->Handle - 1].handle)
        {
            RtlReleaseSRWLockExclusive(&trim_notification_lock);
            return STATUS_INVALID_PARAMETER;
        }
        desc.Handle = trim_notifications[desc32->Handle - 1].handle;
    }

    status = NtGdiDdDDIUnregisterTrimNotification(&desc);
    if (!status)
    {
        for (i = 0; i < trim_notification_count; i++)
        {
            if (desc32->Handle ? i == desc32->Handle - 1 :
                trim_notifications[i].callback == desc32->Callback)
            {
                trim_notifications[i].handle = NULL;
                trim_notifications[i].callback = 0;
            }
        }
    }
    RtlReleaseSRWLockExclusive(&trim_notification_lock);
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDISignalSynchronizationObject(UINT *args)
{
    const D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2_32 *desc32 = get_desc(&args);
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2 desc;

    if (!desc32) return NtGdiDdDDISignalSynchronizationObject(NULL);
    memcpy(&desc, desc32, sizeof(desc));
    if (desc32->Flags.EnqueueCpuEvent)
        desc.CpuEventHandle = LongToHandle(desc32->CpuEventHandle);
    return NtGdiDdDDISignalSynchronizationObject(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDISignalSynchronizationObjectFromGpu(UINT *args)
{
    const D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU32 *desc32 = get_desc(&args);
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU desc;

    if (!desc32) return NtGdiDdDDISignalSynchronizationObjectFromGpu(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hContext = desc32->hContext;
    desc.ObjectCount = desc32->ObjectCount;
    desc.ObjectHandleArray = ULongToPtr(desc32->ObjectHandleArray);
    desc.MonitoredFenceValueArray = ULongToPtr(desc32->MonitoredFenceValueArray);
    return NtGdiDdDDISignalSynchronizationObjectFromGpu(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDISignalSynchronizationObjectFromGpu2(UINT *args)
{
    const D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2_32 *desc32 = get_desc(&args);
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 desc;

    if (!desc32) return NtGdiDdDDISignalSynchronizationObjectFromGpu2(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.ObjectCount = desc32->ObjectCount;
    desc.ObjectHandleArray = ULongToPtr(desc32->ObjectHandleArray);
    desc.Flags = desc32->Flags;
    desc.BroadcastContextCount = desc32->BroadcastContextCount;
    desc.BroadcastContextArray = ULongToPtr(desc32->BroadcastContextArray);
    if (desc32->Flags.EnqueueCpuEvent)
        desc.CpuEventHandle = LongToHandle(desc32->CpuEventHandle);
    else
        desc.MonitoredFenceValueArray = ULongToPtr(desc32->MonitoredFenceValueArray);
    return NtGdiDdDDISignalSynchronizationObjectFromGpu2(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreateHwContext(UINT *args)
{
    D3DKMT_CREATEHWCONTEXT32 *desc32 = get_desc(&args);
    D3DKMT_CREATEHWCONTEXT desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDICreateHwContext(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.NodeOrdinal = desc32->NodeOrdinal;
    desc.EngineAffinity = desc32->EngineAffinity;
    desc.Flags = desc32->Flags;
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.hHwContext = desc32->hHwContext;

    status = NtGdiDdDDICreateHwContext(&desc);
    desc32->hHwContext = desc.hHwContext;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreateHwQueue(UINT *args)
{
    D3DKMT_CREATEHWQUEUE32 *desc32 = get_desc(&args);
    D3DKMT_CREATEHWQUEUE desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDICreateHwQueue(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hHwContext = desc32->hHwContext;
    desc.Flags = desc32->Flags;
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.hHwQueue = desc32->hHwQueue;
    desc.hHwQueueProgressFence = desc32->hHwQueueProgressFence;
    desc.HwQueueProgressFenceCPUVirtualAddress = ULongToPtr(desc32->HwQueueProgressFenceCPUVirtualAddress);
    desc.HwQueueProgressFenceGPUVirtualAddress = desc32->HwQueueProgressFenceGPUVirtualAddress;

    status = NtGdiDdDDICreateHwQueue(&desc);
    desc32->hHwQueue = desc.hHwQueue;
    desc32->hHwQueueProgressFence = desc.hHwQueueProgressFence;
    desc32->HwQueueProgressFenceCPUVirtualAddress = PtrToUlong(desc.HwQueueProgressFenceCPUVirtualAddress);
    desc32->HwQueueProgressFenceGPUVirtualAddress = desc.HwQueueProgressFenceGPUVirtualAddress;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDISubmitCommandToHwQueue(UINT *args)
{
    const D3DKMT_SUBMITCOMMANDTOHWQUEUE32 *desc32 = get_desc(&args);
    D3DKMT_SUBMITCOMMANDTOHWQUEUE desc;

    if (!desc32) return NtGdiDdDDISubmitCommandToHwQueue(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hHwQueue = desc32->hHwQueue;
    desc.HwQueueProgressFenceId = desc32->HwQueueProgressFenceId;
    desc.CommandBuffer = desc32->CommandBuffer;
    desc.CommandLength = desc32->CommandLength;
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.NumPrimaries = desc32->NumPrimaries;
    desc.WrittenPrimaries = ULongToPtr(desc32->WrittenPrimaries);
    return NtGdiDdDDISubmitCommandToHwQueue(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDISubmitWaitForSyncObjectsToHwQueue(UINT *args)
{
    const D3DKMT_SUBMITWAITFORSYNCOBJECTSTOHWQUEUE32 *desc32 = get_desc(&args);
    D3DKMT_SUBMITWAITFORSYNCOBJECTSTOHWQUEUE desc;

    if (!desc32) return NtGdiDdDDISubmitWaitForSyncObjectsToHwQueue(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hHwQueue = desc32->hHwQueue;
    desc.ObjectCount = desc32->ObjectCount;
    desc.ObjectHandleArray = ULongToPtr(desc32->ObjectHandleArray);
    desc.FenceValueArray = ULongToPtr(desc32->FenceValueArray);
    return NtGdiDdDDISubmitWaitForSyncObjectsToHwQueue(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDISubmitSignalSyncObjectsToHwQueue(UINT *args)
{
    const D3DKMT_SUBMITSIGNALSYNCOBJECTSTOHWQUEUE32 *desc32 = get_desc(&args);
    D3DKMT_SUBMITSIGNALSYNCOBJECTSTOHWQUEUE desc;

    if (!desc32) return NtGdiDdDDISubmitSignalSyncObjectsToHwQueue(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.Flags = desc32->Flags;
    desc.BroadcastHwQueueCount = desc32->BroadcastHwQueueCount;
    desc.BroadcastHwQueueArray = ULongToPtr(desc32->BroadcastHwQueueArray);
    desc.ObjectCount = desc32->ObjectCount;
    desc.ObjectHandleArray = ULongToPtr(desc32->ObjectHandleArray);
    desc.FenceValueArray = ULongToPtr(desc32->FenceValueArray);
    return NtGdiDdDDISubmitSignalSyncObjectsToHwQueue(&desc);
}

NTSTATUS WINAPI wow64_NtDxgkSubmitPresentToHwQueue(UINT *args)
{
    D3DKMT_SUBMITPRESENTTOHWQUEUE32 *desc32 = get_desc(&args);
    D3DKMT_SUBMITPRESENTTOHWQUEUE desc;
    D3DKMT_PRESENT_RGNS regions;
    NTSTATUS status;

    if (!desc32) return NtDxgkSubmitPresentToHwQueue(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hHwQueues = ULongToPtr(desc32->hHwQueues);
    status = present_32to64(&desc32->PrivatePresentData, &desc.PrivatePresentData, &regions);
    if (status) return status;
    desc.PrivatePresentData.bOptimizeForComposition = desc32->PrivatePresentData.bOptimizeForComposition;

    status = NtDxgkSubmitPresentToHwQueue(&desc);
    desc32->PrivatePresentData.bOptimizeForComposition = desc.PrivatePresentData.bOptimizeForComposition;
    return status;
}

NTSTATUS WINAPI wow64_NtDxgkSubmitPresentBltToHwQueue(UINT *args)
{
    const D3DKMT_SUBMITPRESENTBLTTOHWQUEUE32 *desc32 = get_desc(&args);
    D3DKMT_SUBMITPRESENTBLTTOHWQUEUE desc;
    D3DKMT_PRESENT_RGNS regions;
    NTSTATUS status;

    if (!desc32) return NtDxgkSubmitPresentBltToHwQueue(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hHwQueue = desc32->hHwQueue;
    desc.HwQueueProgressFenceId = desc32->HwQueueProgressFenceId;
    status = present_32to64(&desc32->PrivatePresentData, &desc.PrivatePresentData, &regions);
    if (status) return status;
    return NtDxgkSubmitPresentBltToHwQueue(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreateOverlay(UINT *args)
{
    D3DKMT_CREATEOVERLAY32 *desc32 = get_desc(&args);
    D3DKMT_CREATEOVERLAY desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDICreateOverlay(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.hDevice = desc32->hDevice;
    overlay_info_32to64(&desc32->OverlayInfo, &desc.OverlayInfo);
    desc.hOverlay = desc32->hOverlay;

    status = NtGdiDdDDICreateOverlay(&desc);
    desc32->hOverlay = desc.hOverlay;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIUpdateOverlay(UINT *args)
{
    const D3DKMT_UPDATEOVERLAY32 *desc32 = get_desc(&args);
    D3DKMT_UPDATEOVERLAY desc;

    if (!desc32) return NtGdiDdDDIUpdateOverlay(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hOverlay = desc32->hOverlay;
    overlay_info_32to64(&desc32->OverlayInfo, &desc.OverlayInfo);
    return NtGdiDdDDIUpdateOverlay(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIFlipOverlay(UINT *args)
{
    const D3DKMT_FLIPOVERLAY32 *desc32 = get_desc(&args);
    D3DKMT_FLIPOVERLAY desc;

    if (!desc32) return NtGdiDdDDIFlipOverlay(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hOverlay = desc32->hOverlay;
    desc.hSource = desc32->hSource;
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    return NtGdiDdDDIFlipOverlay(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetDisplayModeList(UINT *args)
{
    D3DKMT_GETDISPLAYMODELIST32 *desc32 = get_desc(&args);
    D3DKMT_GETDISPLAYMODELIST desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIGetDisplayModeList(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.pModeList = ULongToPtr(desc32->pModeList);
    desc.ModeCount = desc32->ModeCount;

    status = NtGdiDdDDIGetDisplayModeList(&desc);
    desc32->ModeCount = desc.ModeCount;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetMultisampleMethodList(UINT *args)
{
    D3DKMT_GETMULTISAMPLEMETHODLIST32 *desc32 = get_desc(&args);
    D3DKMT_GETMULTISAMPLEMETHODLIST desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIGetMultisampleMethodList(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.Width = desc32->Width;
    desc.Height = desc32->Height;
    desc.Format = desc32->Format;
    desc.pMethodList = ULongToPtr(desc32->pMethodList);
    desc.MethodCount = desc32->MethodCount;

    status = NtGdiDdDDIGetMultisampleMethodList(&desc);
    desc32->MethodCount = desc.MethodCount;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetRuntimeData(UINT *args)
{
    const D3DKMT_GETRUNTIMEDATA32 *desc32 = get_desc(&args);
    D3DKMT_GETRUNTIMEDATA desc;

    if (!desc32) return NtGdiDdDDIGetRuntimeData(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.hGlobalShare = desc32->hGlobalShare;
    desc.pRuntimeData = ULongToPtr(desc32->pRuntimeData);
    desc.RuntimeDataSize = desc32->RuntimeDataSize;
    return NtGdiDdDDIGetRuntimeData(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetGammaRamp(UINT *args)
{
    const D3DKMT_SETGAMMARAMP32 *desc32 = get_desc(&args);
    D3DKMT_SETGAMMARAMP desc;

    if (!desc32) return NtGdiDdDDISetGammaRamp(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.Type = desc32->Type;
    desc.pGammaRampRgb256x3x16 = ULongToPtr(desc32->pGammaRamp);
    desc.Size = desc32->Size;
    return NtGdiDdDDISetGammaRamp(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIWaitForVerticalBlankEvent2(UINT *args)
{
    const D3DKMT_WAITFORVERTICALBLANKEVENT2_32 *desc32 = get_desc(&args);
    D3DKMT_WAITFORVERTICALBLANKEVENT2 desc;
    UINT i;

    if (!desc32) return NtGdiDdDDIWaitForVerticalBlankEvent2(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.hDevice = desc32->hDevice;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.NumObjects = desc32->NumObjects;
    for (i = 0; i < D3DKMT_MAX_WAITFORVERTICALBLANK_OBJECTS; i++)
        desc.ObjectHandleArray[i] = LongToHandle(desc32->ObjectHandleArray[i]);
    return NtGdiDdDDIWaitForVerticalBlankEvent2(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetSharedResourceAdapterLuid(UINT *args)
{
    D3DKMT_GETSHAREDRESOURCEADAPTERLUID32 *desc32 = get_desc(&args);
    D3DKMT_GETSHAREDRESOURCEADAPTERLUID desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIGetSharedResourceAdapterLuid(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hGlobalShare = desc32->hGlobalShare;
    desc.hNtHandle = LongToHandle(desc32->hNtHandle);
    desc.AdapterLuid = desc32->AdapterLuid;

    status = NtGdiDdDDIGetSharedResourceAdapterLuid(&desc);
    desc32->AdapterLuid = desc.AdapterLuid;
    return status;
}

#define WOW64_SWAPCHAIN_SURFACES 50

typedef struct
{
    BOOL bProducer;
    D3DKMT_HANDLE hDevice;
    ULONG pObjectAttributes;
    ACCESS_MASK DesiredAccess;
    UINT SurfaceCount;
    ULONG pNtSurfaceHandles;
    BOOL bFailAcquireIfSurfaceBusy;
    ULONG BufferAvailableEvent;
    ULONG hNtSwapChain;
} D3DKMT_CREATESWAPCHAIN32;

typedef struct
{
    ULONG hNtSwapChain;
    ULONG pObjectAttributes;
    BOOL bProducer;
    D3DKMT_HANDLE hDevice;
    BOOL bFailAcquireIfSurfaceBusy;
    ACCESS_MASK DesiredAccess;
    ACCESS_MASK DesiredAccessTextures;
    ULONG BufferAvailableEvent;
    UINT SurfaceCount;
    ULONG pNtSurfaceHandles;
} D3DKMT_OPENSWAPCHAIN32;

typedef struct
{
    ULONG hNtSwapChain;
    BOOL bProducer;
    ULONG hNtSurfaceHandle;
    UINT BufferIdx;
} D3DKMT_SWAPCHAINSURFACE32;

typedef struct
{
    ULONG hNtSwapChain;
    BOOL bProducer;
    UINT PresentBufferIdx;
    UINT MetaDataSize;
    ULONG pMetaData;
} D3DKMT_UNORDEREDPRESENTSWAPCHAIN32;

typedef struct
{
    ULONG hNtSwapChain;
    BOOL bProducer;
    UINT MetaDataSize;
    ULONG pMetaData;
} D3DKMT_RELEASESWAPCHAIN32;

typedef struct
{
    ULONG hNtSwapChain;
    BOOL bReleaseBeforeAcquire;
    BOOL bProducer;
    D3DKMT_RELEASESWAPCHAIN32 ReleaseInfo;
    UINT AcquiredBufferIdx;
    UINT AcquireMetadataSize;
} D3DKMT_ACQUIRESWAPCHAIN32;

typedef struct
{
    ULONG hNtSwapChain;
    BOOL bSetMetaData;
    BOOL bProducer;
    BOOL bGlobalMetaData;
    UINT BufferSize;
    ULONG pBuffer;
    UINT DataCopied;
} D3DKMT_GETSETSWAPCHAINMETADATA32;

typedef struct
{
    D3DKMT_HANDLE hDodAdapter;
    D3DKMT_HANDLE hDevice;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    ULONG hNtSwapChain;
    BOOL bTerminateOutput;
} D3DKMT_SETDODINDIRECTSWAPCHAIN32;

typedef struct
{
    UINT cObjects;
    ULONG phObjects;
    ULONG ppObjectAttributes;
    ULONG pBundleObjectAttributes;
    DWORD dwBundleDesiredAccess;
    ULONG hNtBundleHandle;
} D3DKMT_CREATEBUNDLEOBJECT32;

typedef struct
{
    ULONG hNtBundleHandle;
    UINT cObjects;
    ULONG pdwDesiredAccess;
    ULONG phNtHandles;
} D3DKMT_EXTRACTBUNDLEOBJECT32;

static void
swapchain_release_32to64(D3DKMT_RELEASESWAPCHAIN *out, const D3DKMT_RELEASESWAPCHAIN32 *in)
{
    out->hNtSwapChain = LongToHandle((LONG)in->hNtSwapChain);
    out->bProducer = in->bProducer;
    out->MetaDataSize = in->MetaDataSize;
    out->pMetaData = ULongToPtr(in->pMetaData);
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreateSwapChain(UINT *args)
{
    D3DKMT_CREATESWAPCHAIN32 *desc32 = get_desc(&args);
    HANDLE surfaces[WOW64_SWAPCHAIN_SURFACES];
    D3DKMT_CREATESWAPCHAIN desc;
    struct object_attr64 attr;
    const ULONG *surfaces32;
    NTSTATUS status;
    UINT i;

    if (!desc32) return NtGdiDdDDICreateSwapChain(NULL);
    surfaces32 = ULongToPtr(desc32->pNtSurfaceHandles);
    desc.bProducer = desc32->bProducer;
    desc.hDevice = desc32->hDevice;
    desc.pObjectAttributes = objattr_32to64(&attr, ULongToPtr(desc32->pObjectAttributes));
    desc.DesiredAccess = desc32->DesiredAccess;
    desc.SurfaceCount = desc32->SurfaceCount;
    desc.pNtSurfaceHandles = surfaces32 ? surfaces : NULL;
    for (i = 0; surfaces32 && i < desc32->SurfaceCount && i < ARRAY_SIZE(surfaces); i++)
        surfaces[i] = LongToHandle((LONG)surfaces32[i]);
    desc.bFailAcquireIfSurfaceBusy = desc32->bFailAcquireIfSurfaceBusy;
    desc.BufferAvailableEvent = LongToHandle((LONG)desc32->BufferAvailableEvent);
    desc.hNtSwapChain = NULL;
    status = NtGdiDdDDICreateSwapChain(&desc);
    if (NT_SUCCESS(status))
        desc32->hNtSwapChain = HandleToUlong(desc.hNtSwapChain);
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIOpenSwapChain(UINT *args)
{
    D3DKMT_OPENSWAPCHAIN32 *desc32 = get_desc(&args);
    HANDLE surfaces[WOW64_SWAPCHAIN_SURFACES];
    D3DKMT_OPENSWAPCHAIN desc;
    struct object_attr64 attr;
    ULONG *surfaces32;
    NTSTATUS status;
    UINT i;

    if (!desc32) return NtGdiDdDDIOpenSwapChain(NULL);
    surfaces32 = ULongToPtr(desc32->pNtSurfaceHandles);
    desc.hNtSwapChain = LongToHandle((LONG)desc32->hNtSwapChain);
    desc.pObjectAttributes = objattr_32to64(&attr, ULongToPtr(desc32->pObjectAttributes));
    desc.bProducer = desc32->bProducer;
    desc.hDevice = desc32->hDevice;
    desc.bFailAcquireIfSurfaceBusy = desc32->bFailAcquireIfSurfaceBusy;
    desc.DesiredAccess = desc32->DesiredAccess;
    desc.DesiredAccessTextures = desc32->DesiredAccessTextures;
    desc.BufferAvailableEvent = LongToHandle((LONG)desc32->BufferAvailableEvent);
    desc.SurfaceCount = desc32->SurfaceCount;
    desc.pNtSurfaceHandles = surfaces32 ? surfaces : NULL;
    status = NtGdiDdDDIOpenSwapChain(&desc);
    if (status == STATUS_BUFFER_TOO_SMALL)
        desc32->SurfaceCount = desc.SurfaceCount;
    if (!NT_SUCCESS(status))
        return status;
    for (i = 0; i < desc.SurfaceCount && i < ARRAY_SIZE(surfaces); i++)
        surfaces32[i] = HandleToUlong(surfaces[i]);
    desc32->hNtSwapChain = HandleToUlong(desc.hNtSwapChain);
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIAddSurfaceToSwapChain(UINT *args)
{
    D3DKMT_SWAPCHAINSURFACE32 *desc32 = get_desc(&args);
    D3DKMT_ADDSURFACETOSWAPCHAIN desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIAddSurfaceToSwapChain(NULL);
    desc.hNtSwapChain = LongToHandle((LONG)desc32->hNtSwapChain);
    desc.bProducer = desc32->bProducer;
    desc.hNtSurfaceHandle = LongToHandle((LONG)desc32->hNtSurfaceHandle);
    desc.BufferIdx = desc32->BufferIdx;
    status = NtGdiDdDDIAddSurfaceToSwapChain(&desc);
    if (NT_SUCCESS(status))
        desc32->BufferIdx = desc.BufferIdx;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIRemoveSurfaceFromSwapChain(UINT *args)
{
    D3DKMT_SWAPCHAINSURFACE32 *desc32 = get_desc(&args);
    D3DKMT_REMOVESURFACEFROMSWAPCHAIN desc;

    if (!desc32) return NtGdiDdDDIRemoveSurfaceFromSwapChain(NULL);
    desc.hNtSwapChain = LongToHandle((LONG)desc32->hNtSwapChain);
    desc.bProducer = desc32->bProducer;
    desc.hNtSurfaceHandle = LongToHandle((LONG)desc32->hNtSurfaceHandle);
    desc.BufferIdx = desc32->BufferIdx;
    return NtGdiDdDDIRemoveSurfaceFromSwapChain(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIAbandonSwapChain(UINT *args)
{
    const ULONG *desc32 = get_desc(&args);
    D3DKMT_ABANDONSWAPCHAIN desc;

    if (!desc32) return NtGdiDdDDIAbandonSwapChain(NULL);
    desc.hNtSwapChain = LongToHandle((LONG)desc32[0]);
    return NtGdiDdDDIAbandonSwapChain(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIUnOrderedPresentSwapChain(UINT *args)
{
    const D3DKMT_UNORDEREDPRESENTSWAPCHAIN32 *desc32 = get_desc(&args);
    D3DKMT_UNORDEREDPRESENTSWAPCHAIN desc;

    if (!desc32) return NtGdiDdDDIUnOrderedPresentSwapChain(NULL);
    desc.hNtSwapChain = LongToHandle((LONG)desc32->hNtSwapChain);
    desc.bProducer = desc32->bProducer;
    desc.PresentBufferIdx = desc32->PresentBufferIdx;
    desc.MetaDataSize = desc32->MetaDataSize;
    desc.pMetaData = ULongToPtr(desc32->pMetaData);
    return NtGdiDdDDIUnOrderedPresentSwapChain(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIAcquireSwapChain(UINT *args)
{
    D3DKMT_ACQUIRESWAPCHAIN32 *desc32 = get_desc(&args);
    D3DKMT_ACQUIRESWAPCHAIN desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIAcquireSwapChain(NULL);
    desc.hNtSwapChain = LongToHandle((LONG)desc32->hNtSwapChain);
    desc.bReleaseBeforeAcquire = desc32->bReleaseBeforeAcquire;
    desc.bProducer = desc32->bProducer;
    swapchain_release_32to64(&desc.ReleaseInfo, &desc32->ReleaseInfo);
    desc.AcquiredBufferIdx = desc32->AcquiredBufferIdx;
    desc.AcquireMetadataSize = desc32->AcquireMetadataSize;
    status = NtGdiDdDDIAcquireSwapChain(&desc);
    if (NT_SUCCESS(status))
    {
        desc32->AcquiredBufferIdx = desc.AcquiredBufferIdx;
        desc32->AcquireMetadataSize = desc.AcquireMetadataSize;
    }
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIReleaseSwapChain(UINT *args)
{
    D3DKMT_RELEASESWAPCHAIN32 *desc32 = get_desc(&args);
    D3DKMT_RELEASESWAPCHAIN desc;

    if (!desc32) return NtGdiDdDDIReleaseSwapChain(NULL);
    swapchain_release_32to64(&desc, desc32);
    return NtGdiDdDDIReleaseSwapChain(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetSetSwapChainMetadata(UINT *args)
{
    D3DKMT_GETSETSWAPCHAINMETADATA32 *desc32 = get_desc(&args);
    D3DKMT_GETSETSWAPCHAINMETADATA desc;
    NTSTATUS status;

    if (!desc32) return NtGdiDdDDIGetSetSwapChainMetadata(NULL);
    desc.hNtSwapChain = LongToHandle((LONG)desc32->hNtSwapChain);
    desc.bSetMetaData = desc32->bSetMetaData;
    desc.bProducer = desc32->bProducer;
    desc.bGlobalMetaData = desc32->bGlobalMetaData;
    desc.BufferSize = desc32->BufferSize;
    desc.pBuffer = ULongToPtr(desc32->pBuffer);
    desc.DataCopied = desc32->DataCopied;
    status = NtGdiDdDDIGetSetSwapChainMetadata(&desc);
    if (status == STATUS_SUCCESS)
        desc32->DataCopied = desc.DataCopied;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetDodIndirectSwapchain(UINT *args)
{
    const D3DKMT_SETDODINDIRECTSWAPCHAIN32 *desc32 = get_desc(&args);
    D3DKMT_SETDODINDIRECTSWAPCHAIN desc;

    if (!desc32) return NtGdiDdDDISetDodIndirectSwapchain(NULL);
    desc.hDodAdapter = desc32->hDodAdapter;
    desc.hDevice = desc32->hDevice;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.hNtSwapChain = LongToHandle((LONG)desc32->hNtSwapChain);
    desc.bTerminateOutput = desc32->bTerminateOutput;
    return NtGdiDdDDISetDodIndirectSwapchain(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreateBundleObject(UINT *args)
{
    const D3DKMT_CREATEBUNDLEOBJECT32 *desc32 = get_desc(&args);
    D3DKMT_CREATEBUNDLEOBJECT desc;
    struct object_attr64 attr;

    if (!desc32) return NtGdiDdDDICreateBundleObject(NULL);
    desc.cObjects = desc32->cObjects;
    desc.phObjects = ULongToPtr(desc32->phObjects);
    /* TODO: widen the per-object attribute array once bundle objects are created */
    desc.ppObjectAttributes = ULongToPtr(desc32->ppObjectAttributes);
    desc.pBundleObjectAttributes = objattr_32to64(&attr, ULongToPtr(desc32->pBundleObjectAttributes));
    desc.dwBundleDesiredAccess = desc32->dwBundleDesiredAccess;
    desc.hNtBundleHandle = NULL;
    return NtGdiDdDDICreateBundleObject(&desc);
}

NTSTATUS WINAPI wow64_NtCloseCompositionInputSink(UINT *args)
{
    return NtCloseCompositionInputSink(get_handle(&args));
}

NTSTATUS WINAPI wow64_NtCreateCompositionInputSink(UINT *args)
{
    const COMPOSITION_INPUT_SINK_DESC32 *desc32 = get_ptr(&args);
    ULONG *handle32 = get_ptr(&args);
    COMPOSITION_INPUT_SINK_DESC desc = { FIELD_OFFSET(COMPOSITION_INPUT_SINK_DESC, targets[4]) };
    ULONG i, count = COMPOSITION_INPUT_KINDS - 1;
    HANDLE handle = 0;
    NTSTATUS status;

    if (desc32)
    {
        if (desc32->size == sizeof(*desc32))
        {
            desc.size = sizeof(desc);
            desc.reserved = desc32->reserved;
            count = COMPOSITION_INPUT_KINDS;
        }
        else if (desc32->size != FIELD_OFFSET(COMPOSITION_INPUT_SINK_DESC32, targets[4]))
            return STATUS_INVALID_PARAMETER;
        for (i = 0; i < count; i++)
        {
            desc.targets[i].type = desc32->targets[i].type;
            desc.targets[i].window = LongToHandle(desc32->targets[i].window);
            memcpy(desc.targets[i].reserved, desc32->targets[i].reserved, sizeof(desc.targets[i].reserved));
        }
    }
    status = NtCreateCompositionInputSink(desc32 ? &desc : NULL, handle32 ? &handle : NULL);
    if (handle32)
        *handle32 = HandleToULong(handle);
    return status;
}

NTSTATUS WINAPI wow64_NtCreateCompositionSurfaceHandle(UINT *args)
{
    const OBJECT_ATTRIBUTES32 *attr32 = get_ptr(&args);
    ACCESS_MASK access = get_ulong(&args);
    ULONG *handle32 = get_ptr(&args);
    struct object_attr64 attr64;
    OBJECT_ATTRIBUTES *attr;
    HANDLE handle = INVALID_HANDLE_VALUE;
    NTSTATUS status;

    attr = (ULONG_PTR)attr32 < 0x10000 ? (OBJECT_ATTRIBUTES *)attr32 : objattr_32to64(&attr64, attr32);
    status = NtCreateCompositionSurfaceHandle(attr, access, handle32 ? &handle : NULL);
    if (handle32)
        *handle32 = HandleToULong(handle);
    return status;
}

NTSTATUS WINAPI wow64_NtDCompositionCreateConnection(UINT *args)
{
    BOOL flag = get_ulong(&args);
    HANDLE event = get_handle(&args);
    ULONG *connection32 = get_ptr(&args);
    HANDLE connection = NULL;
    NTSTATUS status;

    status = NtDCompositionCreateConnection(flag, event, connection32 ? &connection : NULL);
    if (NT_SUCCESS(status))
        *connection32 = HandleToULong(connection);
    return status;
}

NTSTATUS WINAPI wow64_NtDCompositionDestroyConnection(UINT *args)
{
    return NtDCompositionDestroyConnection(get_handle(&args));
}

NTSTATUS WINAPI wow64_NtDCompositionCreateChannel(UINT *args)
{
    UINT *channel = get_ptr(&args);
    UINT *size = get_ptr(&args);
    ULONG *base32 = get_ptr(&args);
    void *base = NULL;
    NTSTATUS status;

    status = NtDCompositionCreateChannel(channel, size, base32 ? &base : NULL);
    if (NT_SUCCESS(status))
        put_addr(base32, base);
    return status;
}

NTSTATUS WINAPI wow64_NtDCompositionDestroyChannel(UINT *args)
{
    return NtDCompositionDestroyChannel(get_ulong(&args));
}

NTSTATUS WINAPI wow64_NtDCompositionProcessChannelBatchBuffer(UINT *args)
{
    UINT channel = get_ulong(&args);
    UINT size = get_ulong(&args);
    UINT *count = get_ptr(&args);
    BOOLEAN *state = get_ptr(&args);

    return NtDCompositionProcessChannelBatchBuffer(channel, size, count, state);
}

NTSTATUS WINAPI wow64_NtDCompositionCommitChannel(UINT *args)
{
    UINT channel = get_ulong(&args);
    UINT *commit = get_ptr(&args);
    BOOLEAN *state = get_ptr(&args);
    ULONG flags = get_ulong(&args);
    HANDLE sync = get_handle(&args);
    const void *commands = get_ptr(&args);
    const UINT *resources = get_ptr(&args);
    UINT count = get_ulong(&args);

    return NtDCompositionCommitChannel(channel, commit, state, flags, sync, commands, resources, count);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIExtractBundleObject(UINT *args)
{
    const D3DKMT_EXTRACTBUNDLEOBJECT32 *desc32 = get_desc(&args);
    HANDLE handles[D3DKMT_MAX_OBJECTS_PER_HANDLE];
    D3DKMT_EXTRACTBUNDLEOBJECT desc;
    ULONG *handles32;
    NTSTATUS status;
    UINT i;

    if (!desc32) return NtGdiDdDDIExtractBundleObject(NULL);
    handles32 = ULongToPtr(desc32->phNtHandles);
    desc.hNtBundleHandle = LongToHandle((LONG)desc32->hNtBundleHandle);
    desc.cObjects = desc32->cObjects;
    desc.pdwDesiredAccess = ULongToPtr(desc32->pdwDesiredAccess);
    desc.phNtHandles = handles32 ? handles : NULL;
    status = NtGdiDdDDIExtractBundleObject(&desc);
    if (!NT_SUCCESS(status))
        return status;
    for (i = 0; i < desc.cObjects && i < ARRAY_SIZE(handles); i++)
        handles32[i] = HandleToUlong(handles[i]);
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetVidPnSourceOwner(UINT *args)
{
    const struct
    {
        D3DKMT_HANDLE hDevice;
        ULONG pType;
        ULONG pVidPnSourceId;
        UINT VidPnSourceCount;
        UINT Flags;
        ULONG pVidPnSourceNtHandles;
    } *desc32 = get_desc(&args);
    D3DKMT_SETVIDPNSOURCEOWNER2 desc;
    const ULONG *handles32;
    D3DKMT_PTR_TYPE *handles;
    UINT i;

    if (!desc32) return NtGdiDdDDISetVidPnSourceOwner(NULL);
    desc.Version1.Version0.hDevice = desc32->hDevice;
    desc.Version1.Version0.pType = UlongToPtr(desc32->pType);
    desc.Version1.Version0.pVidPnSourceId = UlongToPtr(desc32->pVidPnSourceId);
    desc.Version1.Version0.VidPnSourceCount = desc32->VidPnSourceCount;
    desc.Version1.Flags.Value = desc32->Flags;
    desc.pVidPnSourceNtHandles = NULL;
    if ((handles32 = UlongToPtr(desc32->pVidPnSourceNtHandles)) && desc32->VidPnSourceCount)
    {
        if (!(handles = Wow64AllocateTemp(desc32->VidPnSourceCount * sizeof(*handles))))
            return STATUS_NO_MEMORY;
        for (i = 0; i < desc32->VidPnSourceCount; i++) handles[i] = LongToHandle(handles32[i]);
        desc.pVidPnSourceNtHandles = handles;
    }
    return NtGdiDdDDISetVidPnSourceOwner(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIChangeVideoMemoryReservation(UINT *args)
{
    const struct
    {
        ULONG hProcess;
        D3DKMT_HANDLE hAdapter;
        D3DKMT_MEMORY_SEGMENT_GROUP MemorySegmentGroup;
        D3DKMT_ALIGN64 UINT64 Reservation;
        UINT PhysicalAdapterIndex;
    } *desc32 = get_desc(&args);
    D3DKMT_CHANGEVIDEOMEMORYRESERVATION desc;

    C_ASSERT(sizeof(*desc32) == 32);
    if (!desc32) return NtGdiDdDDIChangeVideoMemoryReservation(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hProcess = LongToHandle(desc32->hProcess);
    desc.hAdapter = desc32->hAdapter;
    desc.MemorySegmentGroup = desc32->MemorySegmentGroup;
    desc.Reservation = desc32->Reservation;
    desc.PhysicalAdapterIndex = desc32->PhysicalAdapterIndex;
    return NtGdiDdDDIChangeVideoMemoryReservation(&desc);
}

typedef struct
{
    UINT Flags;
    RECT SrcRect;
    RECT DstRect;
    RECT ClipRect;
    D3DDDI_ROTATION Rotation;
    D3DKMT_MULTIPLANE_OVERLAY_BLEND Blend;
    UINT DirtyRectCount;
    ULONG pDirtyRects;
    D3DKMT_MULTIPLANE_OVERLAY_VIDEO_FRAME_FORMAT VideoFrameFormat;
    UINT YCbCrFlags;
    D3DKMT_MULTIPLANE_OVERLAY_STEREO_FORMAT StereoFormat;
    BOOL StereoLeftViewFrame0;
    BOOL StereoBaseViewFrame0;
    DXGKMT_MULTIPLANE_OVERLAY_STEREO_FLIP_MODE StereoFlipMode;
    DXGKMT_MULTIPLANE_OVERLAY_STRETCH_QUALITY StretchQuality;
} MPO_ATTRIBUTES32;

typedef struct
{
    UINT Flags;
    RECT SrcRect;
    RECT DstRect;
    RECT ClipRect;
    D3DDDI_ROTATION Rotation;
    D3DKMT_MULTIPLANE_OVERLAY_BLEND Blend;
    UINT DirtyRectCount;
    ULONG pDirtyRects;
    D3DKMT_MULTIPLANE_OVERLAY_VIDEO_FRAME_FORMAT VideoFrameFormat;
    D3DDDI_COLOR_SPACE_TYPE ColorSpace;
    D3DKMT_MULTIPLANE_OVERLAY_STEREO_FORMAT StereoFormat;
    BOOL StereoLeftViewFrame0;
    BOOL StereoBaseViewFrame0;
    DXGKMT_MULTIPLANE_OVERLAY_STEREO_FLIP_MODE StereoFlipMode;
    DXGKMT_MULTIPLANE_OVERLAY_STRETCH_QUALITY StretchQuality;
    UINT Reserved1;
} MPO_ATTRIBUTES2_32;

typedef struct
{
    UINT Flags;
    RECT SrcRect;
    RECT DstRect;
    RECT ClipRect;
    D3DDDI_ROTATION Rotation;
    D3DKMT_MULTIPLANE_OVERLAY_BLEND Blend;
    UINT DirtyRectCount;
    ULONG pDirtyRects;
    D3DDDI_COLOR_SPACE_TYPE ColorSpace;
    DXGKMT_MULTIPLANE_OVERLAY_STRETCH_QUALITY StretchQuality;
    UINT SDRWhiteLevel;
} MPO_ATTRIBUTES3_32;

typedef struct
{
    UINT DirtyRectCount;
    ULONG pDirtyRects;
    UINT MoveRectCount;
    ULONG pMoveRects;
} PRESENT_RGNS32;

typedef struct
{
    ULONG CurrentValueCpuVa;
    D3DKMT_ALIGN64 D3DGPU_VIRTUAL_ADDRESS CurrentValueGpuVa;
    D3DKMT_ALIGN64 D3DGPU_VIRTUAL_ADDRESS MonitoredValueGpuVa;
    D3DKMT_ALIGN64 BYTE Reserved[32];
} NATIVEFENCEMAPPING32;

C_ASSERT(sizeof(MPO_ATTRIBUTES32) == 96);
C_ASSERT(sizeof(MPO_ATTRIBUTES2_32) == 100);
C_ASSERT(sizeof(MPO_ATTRIBUTES3_32) == 80);
C_ASSERT(sizeof(PRESENT_RGNS32) == 16);
C_ASSERT(sizeof(NATIVEFENCEMAPPING32) == sizeof(D3DDDI_NATIVEFENCEMAPPING));

static void mpo_attributes_32to64(D3DKMT_MULTIPLANE_OVERLAY_ATTRIBUTES *out, const MPO_ATTRIBUTES32 *in)
{
    out->Flags = in->Flags;
    out->SrcRect = in->SrcRect;
    out->DstRect = in->DstRect;
    out->ClipRect = in->ClipRect;
    out->Rotation = in->Rotation;
    out->Blend = in->Blend;
    out->DirtyRectCount = in->DirtyRectCount;
    out->pDirtyRects = ULongToPtr(in->pDirtyRects);
    out->VideoFrameFormat = in->VideoFrameFormat;
    out->YCbCrFlags = in->YCbCrFlags;
    out->StereoFormat = in->StereoFormat;
    out->StereoLeftViewFrame0 = in->StereoLeftViewFrame0;
    out->StereoBaseViewFrame0 = in->StereoBaseViewFrame0;
    out->StereoFlipMode = in->StereoFlipMode;
    out->StretchQuality = in->StretchQuality;
}

static void mpo_attributes2_32to64(D3DKMT_MULTIPLANE_OVERLAY_ATTRIBUTES2 *out, const MPO_ATTRIBUTES2_32 *in)
{
    out->Flags = in->Flags;
    out->SrcRect = in->SrcRect;
    out->DstRect = in->DstRect;
    out->ClipRect = in->ClipRect;
    out->Rotation = in->Rotation;
    out->Blend = in->Blend;
    out->DirtyRectCount = in->DirtyRectCount;
    out->pDirtyRects = ULongToPtr(in->pDirtyRects);
    out->VideoFrameFormat = in->VideoFrameFormat;
    out->ColorSpace = in->ColorSpace;
    out->StereoFormat = in->StereoFormat;
    out->StereoLeftViewFrame0 = in->StereoLeftViewFrame0;
    out->StereoBaseViewFrame0 = in->StereoBaseViewFrame0;
    out->StereoFlipMode = in->StereoFlipMode;
    out->StretchQuality = in->StretchQuality;
    out->Reserved1 = in->Reserved1;
}

static void mpo_attributes3_32to64(D3DKMT_MULTIPLANE_OVERLAY_ATTRIBUTES3 *out, const MPO_ATTRIBUTES3_32 *in)
{
    out->Flags = in->Flags;
    out->SrcRect = in->SrcRect;
    out->DstRect = in->DstRect;
    out->ClipRect = in->ClipRect;
    out->Rotation = in->Rotation;
    out->Blend = in->Blend;
    out->DirtyRectCount = in->DirtyRectCount;
    out->pDirtyRects = ULongToPtr(in->pDirtyRects);
    out->ColorSpace = in->ColorSpace;
    out->StretchQuality = in->StretchQuality;
    out->SDRWhiteLevel = in->SDRWhiteLevel;
}

static void present_rgns_32to64(D3DKMT_PRESENT_RGNS *out, const PRESENT_RGNS32 *in)
{
    out->DirtyRectCount = in->DirtyRectCount;
    out->pDirtyRects = ULongToPtr(in->pDirtyRects);
    out->MoveRectCount = in->MoveRectCount;
    out->pMoveRects = ULongToPtr(in->pMoveRects);
}

static void native_fence_mapping_64to32(NATIVEFENCEMAPPING32 *out, const D3DDDI_NATIVEFENCEMAPPING *in)
{
    out->CurrentValueCpuVa = PtrToUlong(in->CurrentValueCpuVa);
    out->CurrentValueGpuVa = in->CurrentValueGpuVa;
    out->MonitoredValueGpuVa = in->MonitoredValueGpuVa;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIPresentMultiPlaneOverlay(UINT *args)
{
    const struct
    {
        UINT LayerIndex;
        BOOL Enabled;
        D3DKMT_HANDLE hAllocation;
        MPO_ATTRIBUTES32 PlaneAttributes;
    } *planes32;
    const struct
    {
        D3DKMT_HANDLE hContext;
        ULONG BroadcastContextCount;
        D3DKMT_HANDLE BroadcastContext[D3DDDI_MAX_BROADCAST_CONTEXT];
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        UINT PresentCount;
        D3DDDI_FLIPINTERVAL_TYPE FlipInterval;
        D3DKMT_PRESENTFLAGS Flags;
        UINT PresentPlaneCount;
        ULONG pPresentPlanes;
        UINT Duration;
    } *desc32 = get_desc(&args);
    D3DKMT_PRESENT_MULTIPLANE_OVERLAY desc;
    D3DKMT_MULTIPLANE_OVERLAY *planes;
    UINT i;

    C_ASSERT(sizeof(*planes32) == 108);
    C_ASSERT(sizeof(*desc32) == 292);
    if (!desc32) return NtGdiDdDDIPresentMultiPlaneOverlay(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hContext = desc32->hContext;
    desc.BroadcastContextCount = desc32->BroadcastContextCount;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.PresentCount = desc32->PresentCount;
    desc.FlipInterval = desc32->FlipInterval;
    desc.Flags = desc32->Flags;
    desc.PresentPlaneCount = desc32->PresentPlaneCount;
    desc.Duration = desc32->Duration;
    memcpy(desc.BroadcastContext, desc32->BroadcastContext, sizeof(desc.BroadcastContext));
    if ((planes32 = ULongToPtr(desc32->pPresentPlanes)) && desc.PresentPlaneCount)
    {
        if (!(planes = Wow64AllocateTemp((SIZE_T)desc.PresentPlaneCount * sizeof(*planes))))
            return STATUS_NO_MEMORY;
        memset(planes, 0, (SIZE_T)desc.PresentPlaneCount * sizeof(*planes));
        for (i = 0; i < desc.PresentPlaneCount; i++)
        {
            planes[i].LayerIndex = planes32[i].LayerIndex;
            planes[i].Enabled = planes32[i].Enabled;
            planes[i].hAllocation = planes32[i].hAllocation;
            mpo_attributes_32to64(&planes[i].PlaneAttributes, &planes32[i].PlaneAttributes);
        }
        desc.pPresentPlanes = planes;
    }
    return NtGdiDdDDIPresentMultiPlaneOverlay(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIPresentMultiPlaneOverlay2(UINT *args)
{
    const struct
    {
        UINT LayerIndex;
        BOOL Enabled;
        D3DKMT_HANDLE hAllocation;
        MPO_ATTRIBUTES2_32 PlaneAttributes;
    } *planes32;
    const struct
    {
        D3DKMT_HANDLE hAdapter;
        D3DKMT_HANDLE hContext;
        ULONG BroadcastContextCount;
        D3DKMT_HANDLE BroadcastContext[D3DDDI_MAX_BROADCAST_CONTEXT];
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        UINT PresentCount;
        D3DDDI_FLIPINTERVAL_TYPE FlipInterval;
        D3DKMT_PRESENTFLAGS Flags;
        UINT PresentPlaneCount;
        ULONG pPresentPlanes;
        UINT Duration;
    } *desc32 = get_desc(&args);
    D3DKMT_PRESENT_MULTIPLANE_OVERLAY2 desc;
    D3DKMT_MULTIPLANE_OVERLAY2 *planes;
    UINT i;

    C_ASSERT(sizeof(*planes32) == 112);
    C_ASSERT(sizeof(*desc32) == 296);
    if (!desc32) return NtGdiDdDDIPresentMultiPlaneOverlay2(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.hContext = desc32->hContext;
    desc.BroadcastContextCount = desc32->BroadcastContextCount;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.PresentCount = desc32->PresentCount;
    desc.FlipInterval = desc32->FlipInterval;
    desc.Flags = desc32->Flags;
    desc.PresentPlaneCount = desc32->PresentPlaneCount;
    desc.Duration = desc32->Duration;
    memcpy(desc.BroadcastContext, desc32->BroadcastContext, sizeof(desc.BroadcastContext));
    if ((planes32 = ULongToPtr(desc32->pPresentPlanes)) && desc.PresentPlaneCount)
    {
        if (!(planes = Wow64AllocateTemp((SIZE_T)desc.PresentPlaneCount * sizeof(*planes))))
            return STATUS_NO_MEMORY;
        memset(planes, 0, (SIZE_T)desc.PresentPlaneCount * sizeof(*planes));
        for (i = 0; i < desc.PresentPlaneCount; i++)
        {
            planes[i].LayerIndex = planes32[i].LayerIndex;
            planes[i].Enabled = planes32[i].Enabled;
            planes[i].hAllocation = planes32[i].hAllocation;
            mpo_attributes2_32to64(&planes[i].PlaneAttributes, &planes32[i].PlaneAttributes);
        }
        desc.pPresentPlanes = planes;
    }
    return NtGdiDdDDIPresentMultiPlaneOverlay2(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDICheckMultiPlaneOverlaySupport(UINT *args)
{
    const struct
    {
        D3DKMT_HANDLE hResource;
        LUID CompSurfaceLuid;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        MPO_ATTRIBUTES32 PlaneAttributes;
    } *planes32;
    struct
    {
        D3DKMT_HANDLE hDevice;
        UINT PlaneCount;
        ULONG pOverlayPlanes;
        BOOL Supported;
        D3DKMT_CHECK_MULTIPLANE_OVERLAY_SUPPORT_RETURN_INFO ReturnInfo;
    } *desc32 = get_desc(&args);
    D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT desc;
    D3DKMT_CHECK_MULTIPLANE_OVERLAY_PLANE *planes;
    NTSTATUS status;
    UINT i;

    C_ASSERT(sizeof(*planes32) == 112);
    C_ASSERT(sizeof(*desc32) == 20);
    if (!desc32) return NtGdiDdDDICheckMultiPlaneOverlaySupport(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.PlaneCount = desc32->PlaneCount;
    desc.Supported = desc32->Supported;
    desc.ReturnInfo = desc32->ReturnInfo;
    if ((planes32 = ULongToPtr(desc32->pOverlayPlanes)) && desc.PlaneCount)
    {
        if (!(planes = Wow64AllocateTemp((SIZE_T)desc.PlaneCount * sizeof(*planes))))
            return STATUS_NO_MEMORY;
        memset(planes, 0, (SIZE_T)desc.PlaneCount * sizeof(*planes));
        for (i = 0; i < desc.PlaneCount; i++)
        {
            planes[i].hResource = planes32[i].hResource;
            planes[i].CompSurfaceLuid = planes32[i].CompSurfaceLuid;
            planes[i].VidPnSourceId = planes32[i].VidPnSourceId;
            mpo_attributes_32to64(&planes[i].PlaneAttributes, &planes32[i].PlaneAttributes);
        }
        desc.pOverlayPlanes = planes;
    }
    status = NtGdiDdDDICheckMultiPlaneOverlaySupport(&desc);
    desc32->Supported = desc.Supported;
    desc32->ReturnInfo = desc.ReturnInfo;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDICheckMultiPlaneOverlaySupport2(UINT *args)
{
    const struct
    {
        UINT LayerIndex;
        D3DKMT_HANDLE hResource;
        LUID CompSurfaceLuid;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        MPO_ATTRIBUTES2_32 PlaneAttributes;
    } *planes32;
    struct
    {
        D3DKMT_HANDLE hAdapter;
        D3DKMT_HANDLE hDevice;
        UINT PlaneCount;
        ULONG pOverlayPlanes;
        BOOL Supported;
        D3DKMT_CHECK_MULTIPLANE_OVERLAY_SUPPORT_RETURN_INFO ReturnInfo;
    } *desc32 = get_desc(&args);
    D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT2 desc;
    D3DKMT_CHECK_MULTIPLANE_OVERLAY_PLANE2 *planes;
    NTSTATUS status;
    UINT i;

    C_ASSERT(sizeof(*planes32) == 120);
    C_ASSERT(sizeof(*desc32) == 24);
    if (!desc32) return NtGdiDdDDICheckMultiPlaneOverlaySupport2(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.hDevice = desc32->hDevice;
    desc.PlaneCount = desc32->PlaneCount;
    desc.Supported = desc32->Supported;
    desc.ReturnInfo = desc32->ReturnInfo;
    if ((planes32 = ULongToPtr(desc32->pOverlayPlanes)) && desc.PlaneCount)
    {
        if (!(planes = Wow64AllocateTemp((SIZE_T)desc.PlaneCount * sizeof(*planes))))
            return STATUS_NO_MEMORY;
        memset(planes, 0, (SIZE_T)desc.PlaneCount * sizeof(*planes));
        for (i = 0; i < desc.PlaneCount; i++)
        {
            planes[i].LayerIndex = planes32[i].LayerIndex;
            planes[i].hResource = planes32[i].hResource;
            planes[i].CompSurfaceLuid = planes32[i].CompSurfaceLuid;
            planes[i].VidPnSourceId = planes32[i].VidPnSourceId;
            mpo_attributes2_32to64(&planes[i].PlaneAttributes, &planes32[i].PlaneAttributes);
        }
        desc.pOverlayPlanes = planes;
    }
    status = NtGdiDdDDICheckMultiPlaneOverlaySupport2(&desc);
    desc32->Supported = desc.Supported;
    desc32->ReturnInfo = desc.ReturnInfo;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIPresentMultiPlaneOverlay3(UINT *args)
{
    const struct
    {
        UINT LayerIndex;
        D3DKMT_PLANE_SPECIFIC_INPUT_FLAGS InputFlags;
        D3DDDI_FLIPINTERVAL_TYPE FlipInterval;
        UINT MaxImmediateFlipLine;
        UINT AllocationCount;
        ULONG pAllocationList;
        UINT DriverPrivateDataSize;
        ULONG pDriverPrivateData;
        ULONG pPlaneAttributes;
        D3DKMT_HANDLE hFlipToFence;
        D3DKMT_HANDLE hFlipAwayFence;
        D3DKMT_ALIGN64 UINT64 FlipToFenceValue;
        D3DKMT_ALIGN64 UINT64 FlipAwayFenceValue;
    } *plane32;
    const struct
    {
        D3DKMT_HANDLE hAdapter;
        UINT ContextCount;
        ULONG pContextList;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        UINT PresentCount;
        D3DKMT_PRESENT_MULTIPLANE_OVERLAY_FLAGS Flags;
        UINT PresentPlaneCount;
        ULONG ppPresentPlanes;
        ULONG pPostComposition;
        UINT Duration;
        D3DDDI_HDR_METADATA_TYPE HDRMetaDataType;
        UINT HDRMetaDataSize;
        ULONG pHDRMetaData;
        UINT BoostRefreshRateMultiplier;
    } *desc32 = get_desc(&args);
    D3DKMT_MULTIPLANE_OVERLAY_ATTRIBUTES3 *attributes;
    const MPO_ATTRIBUTES3_32 *attributes32;
    const ULONG *planes32;
    D3DKMT_PRESENT_MULTIPLANE_OVERLAY3 desc;
    D3DKMT_MULTIPLANE_OVERLAY3 *planes, **list;
    UINT i;

    C_ASSERT(sizeof(*plane32) == 64);
    C_ASSERT(sizeof(*desc32) == 56);
    if (!desc32) return NtGdiDdDDIPresentMultiPlaneOverlay3(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.ContextCount = desc32->ContextCount;
    desc.pContextList = ULongToPtr(desc32->pContextList);
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.PresentCount = desc32->PresentCount;
    desc.Flags = desc32->Flags;
    desc.PresentPlaneCount = desc32->PresentPlaneCount;
    desc.pPostComposition = ULongToPtr(desc32->pPostComposition);
    desc.Duration = desc32->Duration;
    desc.HDRMetaDataType = desc32->HDRMetaDataType;
    desc.HDRMetaDataSize = desc32->HDRMetaDataSize;
    desc.pHDRMetaData = ULongToPtr(desc32->pHDRMetaData);
    desc.BoostRefreshRateMultiplier = desc32->BoostRefreshRateMultiplier;
    if ((planes32 = ULongToPtr(desc32->ppPresentPlanes)) && desc.PresentPlaneCount)
    {
        list = Wow64AllocateTemp((SIZE_T)desc.PresentPlaneCount * sizeof(*list));
        planes = Wow64AllocateTemp((SIZE_T)desc.PresentPlaneCount * sizeof(*planes));
        attributes = Wow64AllocateTemp((SIZE_T)desc.PresentPlaneCount * sizeof(*attributes));
        if (!list || !planes || !attributes) return STATUS_NO_MEMORY;
        memset(planes, 0, (SIZE_T)desc.PresentPlaneCount * sizeof(*planes));
        memset(attributes, 0, (SIZE_T)desc.PresentPlaneCount * sizeof(*attributes));
        for (i = 0; i < desc.PresentPlaneCount; i++)
        {
            list[i] = NULL;
            if (!(plane32 = ULongToPtr(planes32[i]))) continue;
            list[i] = &planes[i];
            planes[i].LayerIndex = plane32->LayerIndex;
            planes[i].InputFlags = plane32->InputFlags;
            planes[i].FlipInterval = plane32->FlipInterval;
            planes[i].MaxImmediateFlipLine = plane32->MaxImmediateFlipLine;
            planes[i].AllocationCount = plane32->AllocationCount;
            planes[i].pAllocationList = ULongToPtr(plane32->pAllocationList);
            planes[i].DriverPrivateDataSize = plane32->DriverPrivateDataSize;
            planes[i].pDriverPrivateData = ULongToPtr(plane32->pDriverPrivateData);
            planes[i].hFlipToFence = plane32->hFlipToFence;
            planes[i].hFlipAwayFence = plane32->hFlipAwayFence;
            planes[i].FlipToFenceValue = plane32->FlipToFenceValue;
            planes[i].FlipAwayFenceValue = plane32->FlipAwayFenceValue;
            if (!(attributes32 = ULongToPtr(plane32->pPlaneAttributes))) continue;
            mpo_attributes3_32to64(&attributes[i], attributes32);
            planes[i].pPlaneAttributes = &attributes[i];
        }
        desc.ppPresentPlanes = list;
    }
    return NtGdiDdDDIPresentMultiPlaneOverlay3(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDICheckMultiPlaneOverlaySupport3(UINT *args)
{
    const struct
    {
        UINT LayerIndex;
        D3DKMT_HANDLE hResource;
        LUID CompSurfaceLuid;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        ULONG pPlaneAttributes;
    } *plane32;
    struct
    {
        D3DKMT_HANDLE hAdapter;
        D3DKMT_HANDLE hDevice;
        UINT PlaneCount;
        ULONG ppOverlayPlanes;
        UINT PostCompositionCount;
        ULONG ppPostComposition;
        BOOL Supported;
        D3DKMT_CHECK_MULTIPLANE_OVERLAY_SUPPORT_RETURN_INFO ReturnInfo;
    } *desc32 = get_desc(&args);
    D3DKMT_MULTIPLANE_OVERLAY_ATTRIBUTES3 *attributes;
    const MPO_ATTRIBUTES3_32 *attributes32;
    const ULONG *planes32;
    D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT3 desc;
    D3DKMT_CHECK_MULTIPLANE_OVERLAY_PLANE3 *planes, **list;
    D3DKMT_MULTIPLANE_OVERLAY_POST_COMPOSITION_WITH_SOURCE **post;
    const ULONG *post32;
    NTSTATUS status;
    UINT i;

    C_ASSERT(sizeof(*plane32) == 24);
    C_ASSERT(sizeof(*desc32) == 32);
    if (!desc32) return NtGdiDdDDICheckMultiPlaneOverlaySupport3(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.hDevice = desc32->hDevice;
    desc.PlaneCount = desc32->PlaneCount;
    desc.PostCompositionCount = desc32->PostCompositionCount;
    desc.Supported = desc32->Supported;
    desc.ReturnInfo = desc32->ReturnInfo;
    if ((planes32 = ULongToPtr(desc32->ppOverlayPlanes)) && desc.PlaneCount)
    {
        list = Wow64AllocateTemp((SIZE_T)desc.PlaneCount * sizeof(*list));
        planes = Wow64AllocateTemp((SIZE_T)desc.PlaneCount * sizeof(*planes));
        attributes = Wow64AllocateTemp((SIZE_T)desc.PlaneCount * sizeof(*attributes));
        if (!list || !planes || !attributes) return STATUS_NO_MEMORY;
        memset(planes, 0, (SIZE_T)desc.PlaneCount * sizeof(*planes));
        memset(attributes, 0, (SIZE_T)desc.PlaneCount * sizeof(*attributes));
        for (i = 0; i < desc.PlaneCount; i++)
        {
            list[i] = NULL;
            if (!(plane32 = ULongToPtr(planes32[i]))) continue;
            list[i] = &planes[i];
            planes[i].LayerIndex = plane32->LayerIndex;
            planes[i].hResource = plane32->hResource;
            planes[i].CompSurfaceLuid = plane32->CompSurfaceLuid;
            planes[i].VidPnSourceId = plane32->VidPnSourceId;
            if (!(attributes32 = ULongToPtr(plane32->pPlaneAttributes))) continue;
            mpo_attributes3_32to64(&attributes[i], attributes32);
            planes[i].pPlaneAttributes = &attributes[i];
        }
        desc.ppOverlayPlanes = list;
    }
    if ((post32 = ULongToPtr(desc32->ppPostComposition)) && desc.PostCompositionCount)
    {
        if (!(post = Wow64AllocateTemp((SIZE_T)desc.PostCompositionCount * sizeof(*post))))
            return STATUS_NO_MEMORY;
        for (i = 0; i < desc.PostCompositionCount; i++) post[i] = ULongToPtr(post32[i]);
        desc.ppPostComposition = post;
    }
    status = NtGdiDdDDICheckMultiPlaneOverlaySupport3(&desc);
    desc32->Supported = desc.Supported;
    desc32->ReturnInfo = desc.ReturnInfo;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetMultiPlaneOverlayCaps(UINT *args)
{
    return NtGdiDdDDIGetMultiPlaneOverlayCaps(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetPostCompositionCaps(UINT *args)
{
    return NtGdiDdDDIGetPostCompositionCaps(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIDestroyOutputDupl(UINT *args)
{
    return NtGdiDdDDIDestroyOutputDupl(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIOutputDuplGetFrameInfo(UINT *args)
{
    return NtGdiDdDDIOutputDuplGetFrameInfo(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIOutputDuplReleaseFrame(UINT *args)
{
    return NtGdiDdDDIOutputDuplReleaseFrame(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIQueryClockCalibration(UINT *args)
{
    return NtGdiDdDDIQueryClockCalibration(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtDxgkConnectDoorbell(UINT *args)
{
    return NtDxgkConnectDoorbell(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtDxgkDestroyDoorbell(UINT *args)
{
    return NtDxgkDestroyDoorbell(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtDxgkNotifyWorkSubmission(UINT *args)
{
    return NtDxgkNotifyWorkSubmission(get_desc(&args));
}

NTSTATUS WINAPI wow64_NtGdiDdDDIConfigureSharedResource(UINT *args)
{
    const struct
    {
        D3DKMT_HANDLE hDevice;
        D3DKMT_HANDLE hResource;
        BOOLEAN IsDwm;
        ULONG hProcess;
        BOOLEAN AllowAccess;
    } *desc32 = get_desc(&args);
    D3DKMT_CONFIGURESHAREDRESOURCE desc;

    C_ASSERT(sizeof(*desc32) == 20);
    if (!desc32) return NtGdiDdDDIConfigureSharedResource(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hResource = desc32->hResource;
    desc.IsDwm = desc32->IsDwm;
    desc.hProcess = LongToHandle(desc32->hProcess);
    desc.AllowAccess = desc32->AllowAccess;
    return NtGdiDdDDIConfigureSharedResource(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreateOutputDupl(UINT *args)
{
    struct
    {
        D3DKMT_HANDLE hAdapter;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        UINT KeyedMutexCount;
        UINT RequiredKeyedMutexCount;
        ULONG KeyedMutexs[OUTPUTDUPL_CREATE_MAX_KEYEDMUTXES];
        D3DKMT_OUTPUTDUPLCREATIONFLAGS Flags;
    } *desc32 = get_desc(&args);
    D3DKMT_CREATE_OUTPUTDUPL desc;
    NTSTATUS status;
    UINT i;

    C_ASSERT(sizeof(*desc32) == 32);
    if (!desc32) return NtGdiDdDDICreateOutputDupl(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.KeyedMutexCount = desc32->KeyedMutexCount;
    desc.RequiredKeyedMutexCount = desc32->RequiredKeyedMutexCount;
    desc.Flags = desc32->Flags;
    for (i = 0; i < ARRAY_SIZE(desc.KeyedMutexs); i++)
        desc.KeyedMutexs[i].hSharedSurfaceNt = LongToHandle(desc32->KeyedMutexs[i]);
    status = NtGdiDdDDICreateOutputDupl(&desc);
    desc32->RequiredKeyedMutexCount = desc.RequiredKeyedMutexCount;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDICreateProtectedSession(UINT *args)
{
    struct
    {
        D3DKMT_HANDLE hDevice;
        D3DKMT_HANDLE hSyncObject;
        ULONG pPrivateDriverData;
        UINT PrivateDriverDataSize;
        ULONG pPrivateRuntimeData;
        UINT PrivateRuntimeDataSize;
        D3DKMT_HANDLE hHandle;
    } *desc32 = get_desc(&args);
    D3DKMT_CREATEPROTECTEDSESSION desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 28);
    if (!desc32) return NtGdiDdDDICreateProtectedSession(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hSyncObject = desc32->hSyncObject;
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.pPrivateRuntimeData = ULongToPtr(desc32->pPrivateRuntimeData);
    desc.PrivateRuntimeDataSize = desc32->PrivateRuntimeDataSize;
    desc.hHandle = desc32->hHandle;
    status = NtGdiDdDDICreateProtectedSession(&desc);
    desc32->hHandle = desc.hHandle;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetDWMVerticalBlankEvent(UINT *args)
{
    const struct
    {
        D3DKMT_HANDLE hAdapter;
        D3DKMT_HANDLE hDevice;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        ULONG phEvent;
    } *desc32 = get_desc(&args);
    D3DKMT_GETVERTICALBLANKEVENT desc;
    D3DKMT_PTR_TYPE event = NULL;
    ULONG *event32;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 16);
    if (!desc32) return NtGdiDdDDIGetDWMVerticalBlankEvent(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.hDevice = desc32->hDevice;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    event32 = ULongToPtr(desc32->phEvent);
    desc.phEvent = event32 ? &event : NULL;
    status = NtGdiDdDDIGetDWMVerticalBlankEvent(&desc);
    if (NT_SUCCESS(status) && event32)
        *event32 = HandleToUlong(event);
    return status;
}

/* TODO: the sync object of a flip token is a handle and keeps its 64-bit size */
NTSTATUS WINAPI wow64_NtGdiDdDDIGetPresentHistory(UINT *args)
{
    struct
    {
        D3DKMT_HANDLE hAdapter;
        UINT ProvidedSize;
        UINT WrittenSize;
        ULONG pTokens;
        UINT NumTokens;
    } *desc32 = get_desc(&args);
    D3DKMT_GETPRESENTHISTORY desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 20);
    if (!desc32) return NtGdiDdDDIGetPresentHistory(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.ProvidedSize = desc32->ProvidedSize;
    desc.WrittenSize = desc32->WrittenSize;
    desc.pTokens = ULongToPtr(desc32->pTokens);
    desc.NumTokens = desc32->NumTokens;
    status = NtGdiDdDDIGetPresentHistory(&desc);
    desc32->WrittenSize = desc.WrittenSize;
    desc32->NumTokens = desc.NumTokens;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetPresentQueueEvent(UINT *args)
{
    D3DKMT_HANDLE adapter = get_ulong(&args);
    ULONG *event32 = get_desc(&args);
    HANDLE event = NULL;
    NTSTATUS status;

    status = NtGdiDdDDIGetPresentQueueEvent(adapter, event32 ? &event : NULL);
    if (NT_SUCCESS(status) && event32) *event32 = HandleToUlong(event);
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIGetProcessDeviceRemovalSupport(UINT *args)
{
    struct
    {
        ULONG hProcess;
        LUID AdapterLuid;
        BOOLEAN Support;
    } *desc32 = get_desc(&args);
    D3DKMT_GETPROCESSDEVICEREMOVALSUPPORT desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 16);
    if (!desc32) return NtGdiDdDDIGetProcessDeviceRemovalSupport(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hProcess = LongToHandle(desc32->hProcess);
    desc.AdapterLuid = desc32->AdapterLuid;
    desc.Support = desc32->Support;
    status = NtGdiDdDDIGetProcessDeviceRemovalSupport(&desc);
    desc32->Support = desc.Support;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIInvalidateActiveVidPn(UINT *args)
{
    const struct
    {
        D3DKMT_HANDLE hAdapter;
        ULONG pPrivateDriverData;
        UINT PrivateDriverDataSize;
    } *desc32 = get_desc(&args);
    D3DKMT_INVALIDATEACTIVEVIDPN desc;

    C_ASSERT(sizeof(*desc32) == 12);
    if (!desc32) return NtGdiDdDDIInvalidateActiveVidPn(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    return NtGdiDdDDIInvalidateActiveVidPn(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIOpenProtectedSessionFromNtHandle(UINT *args)
{
    struct
    {
        ULONG hNtHandle;
        D3DKMT_HANDLE hHandle;
    } *desc32 = get_desc(&args);
    D3DKMT_OPENPROTECTEDSESSIONFROMNTHANDLE desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 8);
    if (!desc32) return NtGdiDdDDIOpenProtectedSessionFromNtHandle(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hNtHandle = LongToHandle(desc32->hNtHandle);
    desc.hHandle = desc32->hHandle;
    status = NtGdiDdDDIOpenProtectedSessionFromNtHandle(&desc);
    desc32->hHandle = desc.hHandle;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIOutputDuplGetMetaData(UINT *args)
{
    struct
    {
        D3DKMT_HANDLE hAdapter;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        D3DKMT_OUTPUTDUPL_METADATATYPE Type;
        UINT BufferSizeSupplied;
        ULONG pBuffer;
        UINT BufferSizeRequired;
    } *desc32 = get_desc(&args);
    D3DKMT_OUTPUTDUPL_METADATA desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 24);
    if (!desc32) return NtGdiDdDDIOutputDuplGetMetaData(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.Type = desc32->Type;
    desc.BufferSizeSupplied = desc32->BufferSizeSupplied;
    desc.pBuffer = ULongToPtr(desc32->pBuffer);
    desc.BufferSizeRequired = desc32->BufferSizeRequired;
    status = NtGdiDdDDIOutputDuplGetMetaData(&desc);
    desc32->BufferSizeRequired = desc.BufferSizeRequired;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIOutputDuplGetPointerShapeData(UINT *args)
{
    struct
    {
        D3DKMT_HANDLE hAdapter;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        UINT BufferSizeSupplied;
        ULONG pShapeBuffer;
        UINT BufferSizeRequired;
        D3DKMT_OUTDUPL_POINTER_SHAPE_INFO ShapeInfo;
    } *desc32 = get_desc(&args);
    D3DKMT_OUTPUTDUPL_GET_POINTER_SHAPE_DATA desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 44);
    if (!desc32) return NtGdiDdDDIOutputDuplGetPointerShapeData(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hAdapter = desc32->hAdapter;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.BufferSizeSupplied = desc32->BufferSizeSupplied;
    desc.pShapeBuffer = ULongToPtr(desc32->pShapeBuffer);
    desc.BufferSizeRequired = desc32->BufferSizeRequired;
    desc.ShapeInfo = desc32->ShapeInfo;
    status = NtGdiDdDDIOutputDuplGetPointerShapeData(&desc);
    desc32->BufferSizeRequired = desc.BufferSizeRequired;
    desc32->ShapeInfo = desc.ShapeInfo;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIOutputDuplPresent(UINT *args)
{
    const struct
    {
        D3DKMT_HANDLE hContext;
        D3DKMT_HANDLE hSource;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        ULONG BroadcastContextCount;
        D3DKMT_HANDLE BroadcastContext[D3DDDI_MAX_BROADCAST_CONTEXT];
        PRESENT_RGNS32 PresentRegions;
        D3DKMT_OUTPUTDUPLPRESENTFLAGS Flags;
        D3DKMT_HANDLE hIndirectContext;
    } *desc32 = get_desc(&args);
    D3DKMT_OUTPUTDUPLPRESENT desc;

    C_ASSERT(sizeof(*desc32) == 296);
    if (!desc32) return NtGdiDdDDIOutputDuplPresent(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hContext = desc32->hContext;
    desc.hSource = desc32->hSource;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.BroadcastContextCount = desc32->BroadcastContextCount;
    desc.Flags = desc32->Flags;
    desc.hIndirectContext = desc32->hIndirectContext;
    memcpy(desc.BroadcastContext, desc32->BroadcastContext, sizeof(desc.BroadcastContext));
    present_rgns_32to64(&desc.PresentRegions, &desc32->PresentRegions);
    return NtGdiDdDDIOutputDuplPresent(&desc);
}

NTSTATUS WINAPI wow64_NtDxgkOutputDuplPresentToHwQueue(UINT *args)
{
    const struct
    {
        D3DKMT_HANDLE hSource;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        ULONG BroadcastHwQueueCount;
        ULONG hHwQueues;
        PRESENT_RGNS32 PresentRegions;
        D3DKMT_OUTPUTDUPLPRESENTFLAGS Flags;
        D3DKMT_HANDLE hIndirectHwQueue;
    } *desc32 = get_desc(&args);
    D3DKMT_OUTPUTDUPLPRESENTTOHWQUEUE desc;

    C_ASSERT(sizeof(*desc32) == 40);
    if (!desc32) return NtDxgkOutputDuplPresentToHwQueue(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hSource = desc32->hSource;
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.BroadcastHwQueueCount = desc32->BroadcastHwQueueCount;
    desc.hHwQueues = ULongToPtr(desc32->hHwQueues);
    desc.Flags = desc32->Flags;
    desc.hIndirectHwQueue = desc32->hIndirectHwQueue;
    present_rgns_32to64(&desc.PresentRegions, &desc32->PresentRegions);
    return NtDxgkOutputDuplPresentToHwQueue(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIPresentRedirected(UINT *args)
{
    const struct
    {
        D3DKMT_HANDLE hSyncObj;
        D3DKMT_HANDLE hDevice;
        D3DKMT_ALIGN64 ULONGLONG WaitedFenceValue;
        D3DKMT_PRESENTHISTORYTOKEN PresentHistoryToken;
        D3DKMT_PRESENT_REDIRECTED_FLAGS Flags;
        D3DKMT_HANDLE hSource;
        UINT PrivateDriverDataSize;
        ULONG pPrivateDriverData;
    } *desc32 = get_desc(&args);
    D3DKMT_PRESENT_REDIRECTED desc;

    C_ASSERT(sizeof(*desc32) == 1112);
    if (!desc32) return NtGdiDdDDIPresentRedirected(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hSyncObj = desc32->hSyncObj;
    desc.hDevice = desc32->hDevice;
    desc.WaitedFenceValue = desc32->WaitedFenceValue;
    desc.PresentHistoryToken = desc32->PresentHistoryToken;
    desc.Flags = desc32->Flags;
    desc.hSource = desc32->hSource;
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    return NtGdiDdDDIPresentRedirected(&desc);
}

NTSTATUS WINAPI wow64_NtGdiDdDDIQueryProcessOfferInfo(UINT *args)
{
    struct
    {
        ULONG cbSize;
        ULONG hProcess;
        D3DKMT_ALIGN64 UINT64 DecommitUniqueness;
        D3DKMT_ALIGN64 UINT64 DecommittableBytes;
    } *desc32 = get_desc(&args);
    D3DKMT_QUERYPROCESSOFFERINFO desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 24);
    if (!desc32) return NtGdiDdDDIQueryProcessOfferInfo(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hProcess = LongToHandle(desc32->hProcess);
    desc.DecommitUniqueness = desc32->DecommitUniqueness;
    desc.DecommittableBytes = desc32->DecommittableBytes;
    desc.cbSize = desc32->cbSize ? desc32->cbSize + sizeof(desc) - sizeof(*desc32) : 0;
    status = NtGdiDdDDIQueryProcessOfferInfo(&desc);
    desc32->DecommitUniqueness = desc.DecommitUniqueness;
    desc32->DecommittableBytes = desc.DecommittableBytes;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDITrimProcessCommitment(UINT *args)
{
    struct
    {
        ULONG cbSize;
        ULONG hProcess;
        D3DKMT_TRIMPROCESSCOMMITMENT_FLAGS Flags;
        D3DKMT_ALIGN64 UINT64 DecommitRequested;
        D3DKMT_ALIGN64 UINT64 NumBytesDecommitted;
    } *desc32 = get_desc(&args);
    D3DKMT_TRIMPROCESSCOMMITMENT desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 32);
    if (!desc32) return NtGdiDdDDITrimProcessCommitment(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hProcess = LongToHandle(desc32->hProcess);
    desc.Flags = desc32->Flags;
    desc.DecommitRequested = desc32->DecommitRequested;
    desc.NumBytesDecommitted = desc32->NumBytesDecommitted;
    desc.cbSize = desc32->cbSize ? desc32->cbSize + sizeof(desc) - sizeof(*desc32) : 0;
    status = NtGdiDdDDITrimProcessCommitment(&desc);
    desc32->NumBytesDecommitted = desc.NumBytesDecommitted;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIQueryProtectedSessionInfoFromNtHandle(UINT *args)
{
    struct
    {
        ULONG hNtHandle;
        ULONG pPrivateDriverData;
        UINT PrivateDriverDataSize;
        ULONG pPrivateRuntimeData;
        UINT PrivateRuntimeDataSize;
    } *desc32 = get_desc(&args);
    D3DKMT_QUERYPROTECTEDSESSIONINFOFROMNTHANDLE desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 20);
    if (!desc32) return NtGdiDdDDIQueryProtectedSessionInfoFromNtHandle(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hNtHandle = LongToHandle(desc32->hNtHandle);
    desc.pPrivateDriverData = ULongToPtr(desc32->pPrivateDriverData);
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.pPrivateRuntimeData = ULongToPtr(desc32->pPrivateRuntimeData);
    desc.PrivateRuntimeDataSize = desc32->PrivateRuntimeDataSize;
    status = NtGdiDdDDIQueryProtectedSessionInfoFromNtHandle(&desc);
    desc32->PrivateDriverDataSize = desc.PrivateDriverDataSize;
    desc32->PrivateRuntimeDataSize = desc.PrivateRuntimeDataSize;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIQueryVidPnExclusiveOwnership(UINT *args)
{
    struct
    {
        ULONG hProcess;
        ULONG hWindow;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
        LUID AdapterLuid;
        D3DKMT_VIDPNSOURCEOWNER_TYPE OwnerType;
    } *desc32 = get_desc(&args);
    D3DKMT_QUERYVIDPNEXCLUSIVEOWNERSHIP desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 24);
    if (!desc32) return NtGdiDdDDIQueryVidPnExclusiveOwnership(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hProcess = LongToHandle(desc32->hProcess);
    desc.VidPnSourceId = desc32->VidPnSourceId;
    desc.AdapterLuid = desc32->AdapterLuid;
    desc.OwnerType = desc32->OwnerType;
    desc.hWindow = LongToHandle(desc32->hWindow);
    status = NtGdiDdDDIQueryVidPnExclusiveOwnership(&desc);
    desc32->VidPnSourceId = desc.VidPnSourceId;
    desc32->AdapterLuid = desc.AdapterLuid;
    desc32->OwnerType = desc.OwnerType;
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDISetMonitorColorSpaceTransform(UINT *args)
{
    const struct
    {
        LUID AdapterLuid;
        D3DDDI_VIDEO_PRESENT_TARGET_ID VidPnTargetId;
        D3DDDI_GAMMARAMP_TYPE Type;
        UINT Size;
        ULONG pColorSpaceTransform;
    } *desc32 = get_desc(&args);
    D3DKMT_SET_COLORSPACE_TRANSFORM desc;

    C_ASSERT(sizeof(*desc32) == 24);
    if (!desc32) return NtGdiDdDDISetMonitorColorSpaceTransform(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.AdapterLuid = desc32->AdapterLuid;
    desc.VidPnTargetId = desc32->VidPnTargetId;
    desc.Type = desc32->Type;
    desc.Size = desc32->Size;
    desc.pColorSpaceTransform = ULongToPtr(desc32->pColorSpaceTransform);
    return NtGdiDdDDISetMonitorColorSpaceTransform(&desc);
}

NTSTATUS WINAPI wow64_NtDxgkCancelPresents(UINT *args)
{
    const struct
    {
        UINT cbSize;
        D3DKMT_HANDLE hDevice;
        D3DKMT_CANCEL_PRESENTS_FLAGS Flags;
        D3DKMT_CANCEL_PRESENTS_OPERATION Operation;
        D3DKMT_ALIGN64 UINT64 CancelFromPresentId;
        LUID CompSurfaceLuid;
        D3DKMT_ALIGN64 UINT64 BindId;
        ULONG hFlipManagerProcessedEvent;
    } *desc32 = get_desc(&args);
    D3DKMT_CANCEL_PRESENTS desc;

    C_ASSERT(sizeof(*desc32) == 48);
    if (!desc32) return NtDxgkCancelPresents(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.cbSize = desc32->cbSize;
    desc.hDevice = desc32->hDevice;
    desc.Flags = desc32->Flags;
    desc.Operation = desc32->Operation;
    desc.CancelFromPresentId = desc32->CancelFromPresentId;
    desc.CompSurfaceLuid = desc32->CompSurfaceLuid;
    desc.BindId = desc32->BindId;
    desc.hFlipManagerProcessedEvent = LongToHandle(desc32->hFlipManagerProcessedEvent);
    return NtDxgkCancelPresents(&desc);
}

NTSTATUS WINAPI wow64_NtDxgkCreateDoorbell(UINT *args)
{
    struct
    {
        D3DKMT_HANDLE hHwQueue;
        D3DKMT_HANDLE hRingBuffer;
        D3DKMT_HANDLE hRingBufferControl;
        D3DKMT_CREATE_DOORBELL_FLAGS Flags;
        UINT PrivateDriverDataSize;
        ULONG PrivateDriverData;
        ULONG DoorbellCPUVirtualAddress;
        ULONG DoorbellSecondaryCPUVirtualAddress;
        ULONG DoorbellStatusCPUVirtualAddress;
        ULONG HwQueueProgressFenceLastQueuedValueCPUVirtualAddress;
        D3DKMT_HANDLE hDoorbell;
    } *desc32 = get_desc(&args);
    D3DKMT_CREATE_DOORBELL desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 44);
    if (!desc32) return NtDxgkCreateDoorbell(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hHwQueue = desc32->hHwQueue;
    desc.hRingBuffer = desc32->hRingBuffer;
    desc.hRingBufferControl = desc32->hRingBufferControl;
    desc.Flags = desc32->Flags;
    desc.PrivateDriverDataSize = desc32->PrivateDriverDataSize;
    desc.PrivateDriverData = ULongToPtr(desc32->PrivateDriverData);
    status = NtDxgkCreateDoorbell(&desc);
    if (NT_SUCCESS(status))
    {
        desc32->DoorbellCPUVirtualAddress = PtrToUlong(desc.DoorbellCPUVirtualAddress);
        desc32->DoorbellSecondaryCPUVirtualAddress = PtrToUlong(desc.DoorbellSecondaryCPUVirtualAddress);
        desc32->DoorbellStatusCPUVirtualAddress = PtrToUlong(desc.DoorbellStatusCPUVirtualAddress);
        desc32->HwQueueProgressFenceLastQueuedValueCPUVirtualAddress = PtrToUlong(desc.HwQueueProgressFenceLastQueuedValueCPUVirtualAddress);
        desc32->hDoorbell = desc.hDoorbell;
    }
    return status;
}

NTSTATUS WINAPI wow64_NtDxgkCreateNativeFence(UINT *args)
{
    struct
    {
        D3DKMT_HANDLE hDevice;
        D3DKMT_HANDLE hSyncObject;
        BYTE PrivateDriverData[D3DDDI_NATIVE_FENCE_PDD_SIZE];
        struct
        {
            D3DKMT_ALIGN64 UINT64 InitialFenceValue;
            UINT EngineAffinity;
            D3DDDI_NATIVEFENCE_TYPE Type;
            D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags;
            NATIVEFENCEMAPPING32 NativeFenceMapping;
            D3DKMT_ALIGN64 BYTE Reserved[28];
        } Info;
        D3DKMT_CREATENATIVEFENCE_FLAGS Flags;
        BYTE Reserved[28];
    } *desc32 = get_desc(&args);
    D3DKMT_CREATENATIVEFENCE desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 216);
    if (!desc32) return NtDxgkCreateNativeFence(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hDevice = desc32->hDevice;
    desc.hSyncObject = desc32->hSyncObject;
    desc.Flags = desc32->Flags;
    memcpy(desc.PrivateDriverData, desc32->PrivateDriverData, sizeof(desc.PrivateDriverData));
    desc.Info.InitialFenceValue = desc32->Info.InitialFenceValue;
    desc.Info.EngineAffinity = desc32->Info.EngineAffinity;
    desc.Info.Type = desc32->Info.Type;
    desc.Info.Flags = desc32->Info.Flags;
    memcpy(desc.Info.Reserved, desc32->Info.Reserved, sizeof(desc.Info.Reserved));
    memcpy(desc.Reserved, desc32->Reserved, sizeof(desc.Reserved));
    status = NtDxgkCreateNativeFence(&desc);
    if (NT_SUCCESS(status))
    {
        desc32->hSyncObject = desc.hSyncObject;
        memcpy(desc32->PrivateDriverData, desc.PrivateDriverData, sizeof(desc.PrivateDriverData));
        native_fence_mapping_64to32(&desc32->Info.NativeFenceMapping, &desc.Info.NativeFenceMapping);
    }
    return status;
}

NTSTATUS WINAPI wow64_NtDxgkOpenNativeFenceFromNtHandle(UINT *args)
{
    struct
    {
        ULONG hNtHandle;
        D3DKMT_HANDLE hDevice;
        UINT EngineAffinity;
        D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags;
        D3DKMT_HANDLE hSyncObject;
        NATIVEFENCEMAPPING32 NativeFenceMapping;
        BYTE PrivateDriverData[D3DDDI_NATIVE_FENCE_PDD_SIZE];
        BYTE Reserved[32];
    } *desc32 = get_desc(&args);
    D3DKMT_OPENNATIVEFENCEFROMNTHANDLE desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 176);
    if (!desc32) return NtDxgkOpenNativeFenceFromNtHandle(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.hNtHandle = LongToHandle(desc32->hNtHandle);
    desc.hDevice = desc32->hDevice;
    desc.EngineAffinity = desc32->EngineAffinity;
    desc.Flags = desc32->Flags;
    desc.hSyncObject = desc32->hSyncObject;
    memcpy(desc.PrivateDriverData, desc32->PrivateDriverData, sizeof(desc.PrivateDriverData));
    memcpy(desc.Reserved, desc32->Reserved, sizeof(desc.Reserved));
    status = NtDxgkOpenNativeFenceFromNtHandle(&desc);
    if (NT_SUCCESS(status))
    {
        desc32->hSyncObject = desc.hSyncObject;
        memcpy(desc32->PrivateDriverData, desc.PrivateDriverData, sizeof(desc.PrivateDriverData));
        native_fence_mapping_64to32(&desc32->NativeFenceMapping, &desc.NativeFenceMapping);
    }
    return status;
}

NTSTATUS WINAPI wow64_NtGdiDdDDIQueryStatistics(UINT *args)
{
    struct
    {
        D3DKMT_QUERYSTATISTICS_TYPE Type;
        LUID AdapterLuid;
        ULONG hProcess;
        D3DKMT_QUERYSTATISTICS_RESULT QueryResult;
        BYTE Query[sizeof(D3DKMT_QUERYSTATISTICS) - RTL_SIZEOF_THROUGH_FIELD(D3DKMT_QUERYSTATISTICS, QueryResult)];
    } *desc32 = get_desc(&args);
    D3DKMT_QUERYSTATISTICS desc;
    NTSTATUS status;

    C_ASSERT(sizeof(*desc32) == 800);
    if (!desc32) return NtGdiDdDDIQueryStatistics(NULL);
    memset(&desc, 0, sizeof(desc));
    desc.Type = desc32->Type;
    desc.AdapterLuid = desc32->AdapterLuid;
    desc.hProcess = LongToHandle(desc32->hProcess);
    desc.QueryResult = desc32->QueryResult;
    memcpy(&desc.QueryResult + 1, desc32->Query, sizeof(desc32->Query));
    status = NtGdiDdDDIQueryStatistics(&desc);
    if (NT_SUCCESS(status)) desc32->QueryResult = desc.QueryResult;
    return status;
}
