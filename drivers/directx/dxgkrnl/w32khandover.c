/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Hand-over of win32k to the graphics kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dxgkrnl_private.h"

NTKERNELAPI VOID FASTCALL
ExfAcquirePushLockExclusive(_Inout_ PEX_PUSH_LOCK PushLock);
NTKERNELAPI VOID FASTCALL
ExfReleasePushLockExclusive(_Inout_ PEX_PUSH_LOCK PushLock);
NTSYSAPI PVOID NTAPI
RtlFindExportedRoutineByName(_In_ PVOID ImageBase, _In_ PCSTR ExportName);

#define DXGKP_HANDOVER_SIZE 0x328
#define DXGKP_HANDOVER_VERSION 0x30
#define DXGKP_HANDOVER_CALLOUTS 98

typedef struct _DXGKP_WIN32K_HANDOVER
{
    USHORT Size;
    USHORT Version;
    ULONG Reserved;
    PVOID Win32kImage;
    ULONG_PTR Reserved2;
    PVOID Callouts[DXGKP_HANDOVER_CALLOUTS];
} DXGKP_WIN32K_HANDOVER, *PDXGKP_WIN32K_HANDOVER;

C_ASSERT(FIELD_OFFSET(DXGKP_WIN32K_HANDOVER, Win32kImage) == 0x08 || sizeof(PVOID) != 8);
C_ASSERT(FIELD_OFFSET(DXGKP_WIN32K_HANDOVER, Callouts) == 0x18 || sizeof(PVOID) != 8);
C_ASSERT(sizeof(DXGKP_WIN32K_HANDOVER) == DXGKP_HANDOVER_SIZE || sizeof(PVOID) != 8);

#define DXGKP_WIN32K_IMPORTS(X) \
    X(UserIsCurrentProcessImmersive) \
    X(ReferenceW32Thread) \
    X(DereferenceW32Thread) \
    X(CheckAndProcessSurfaceComplete) \
    X(CreateRegion) \
    X(CreateRegionFromRect) \
    X(DCompositionNotifyPendingPresent) \
    X(DCompositionNotifyCompletedPresent) \
    X(DCompositionShouldDeferToken) \
    X(DCompositionNotifyAdaptersChanged) \
    X(EtwTraceCompositionSurfaceObjectUpdateEvent) \
    X(EtwTraceFlipManagerStartCompleteToken) \
    X(EtwTraceFlipManagerStopCompleteToken) \
    X(EtwTraceFlipManagerStartTokenReleaseToFrame) \
    X(EtwTraceFlipManagerStopTokenReleaseToFrame) \
    X(EtwTraceFlipManagerPresentProcessed) \
    X(EtwTraceFlipManagerPresentDeferred) \
    X(EtwTraceFlipManagerPresentCanceled) \
    X(EtwTraceFlipManagerPresentSkipped) \
    X(EtwTraceFlipManagerPresentPosted) \
    X(EtwTraceFlipManagerPresentQueueDepth) \
    X(EtwTraceFlipManagerContentRebind) \
    X(EtwTraceFlipManagerPresentIFlipSubmitted) \
    X(EtwTraceFlipManagerPresentIFlipCompleted) \
    X(EtwTraceFlipManagerPresentIFlipPurgePreviousPresents) \
    X(EtwTraceFlipManagerPresentConfirmed) \
    X(EtwTraceFlipManagerPresentSignaled) \
    X(EtwTraceFlipManagerProducerSetContent) \
    X(EtwTraceFlipManagerProducerSetContent_Enabled) \
    X(EtwTraceFlipManagerBufferAvailable) \
    X(EtwTraceFlipManagerAddBuffer) \
    X(EtwTraceFlipManagerRemoveBuffer) \
    X(EtwTraceFlipManagerBindingStart) \
    X(EtwTraceFlipManagerBindingInfo) \
    X(EtwTraceFlipManagerBindingStop) \
    X(EtwTraceFlipManagerAddRemoveContent) \
    X(EtwTraceFlipManagerContentFlip) \
    X(EtwTraceFlipManagerNoOpPresent) \
    X(EtwTraceFlipManagerCancelPosted) \
    X(EtwTraceFlipManagerContentUnbind) \
    X(EtwTraceFlipManagerCreate) \
    X(EtwTraceFlipManagerDestroy) \
    X(EtwTraceTokenManagerDisableScanoutToken) \
    X(EtwTraceFlipManagerLost) \
    X(EtwTraceFlipManagerCanceledPresentShown) \
    X(EtwTraceFlipManagerUpdateExpectedConsumerPresentId) \
    X(EtwTraceFlipManagerDiscardPresentAfterDestroy) \
    X(EtwTraceTokenCompositionSurfaceObjectEvent) \
    X(EtwTraceTokenIndependentFlipSkipCompleteEvent) \
    X(EtwTraceTokenStateChangedEvent) \
    X(GreDwmDesktopOverlaysEnabled) \
    X(GreIsDwmStateLocked) \
    X(GreLockDwmState) \
    X(GreSfmCleanupPresentHistory) \
    X(GreSfmGetNotificationTokens) \
    X(GreSfmGetPresentQueueEvent) \
    X(GreSfmOpenTokenEvent) \
    X(GreUnlockDwmState) \
    X(UserAllocDefaultCompositionSecurityDescriptor) \
    X(UserDereferenceDwmProcess) \
    X(UserEnterUserCritSecShared) \
    X(UserIsCurrentThreadDesktopComposed) \
    X(UserIsUserCritSecIn) \
    X(UserIsDisconnectConnection) \
    X(UserIsWindowDesktopComposed) \
    X(UserLeaveUserCritSec) \
    X(UserReferenceDwmApiPort) \
    X(UserReferenceDwmProcess) \
    X(UserRemoveWindowedSwapChain) \
    X(UserSetWindowedSwapChainApiExt) \
    X(UserUnsafeIsCurrentProcessDwm) \
    X(UserUnsafeIsProcessDwm) \
    X(Win32FreePool)

typedef enum _DXGKP_WIN32K_IMPORT
{
#define X(Name) DxgkpWin32k##Name,
    DXGKP_WIN32K_IMPORTS(X)
#undef X
    DxgkpWin32kImportCount
} DXGKP_WIN32K_IMPORT;

static const PCSTR DxgkpWin32kImportNames[] =
{
#define X(Name) #Name,
    DXGKP_WIN32K_IMPORTS(X)
#undef X
};

C_ASSERT(RTL_NUMBER_OF(DxgkpWin32kImportNames) == DxgkpWin32kImportCount);
C_ASSERT(DxgkpWin32kImportCount == 73);

typedef VOID (__cdecl *PDXGKP_WIN32_FREE_POOL)(_In_opt_ PVOID Pool);

static EX_PUSH_LOCK DxgkpWin32kImportLock;
static LONG DxgkpWin32kImportsResolved;
static PVOID DxgkpWin32kImports[DxgkpWin32kImportCount];
static LONG DxgkpHandOverLogged[(DXGKP_HANDOVER_CALLOUTS + 31) / 32];

static
VOID
DxgkpHandOverUnsupported(
    _In_ ULONG Slot,
    _In_z_ PCSTR Name)
{
    ASSERT(Slot < DXGKP_HANDOVER_CALLOUTS);
    ASSERT(Name != NULL);

    if (!InterlockedBitTestAndSet(&DxgkpHandOverLogged[Slot / 32], Slot % 32))
        DXGKRNL_WARN("win32k hand-over callout %lu %s is not implemented\n", Slot, Name);
}

/* FIXME: these callouts have no LiberNT implementation; the ones answering zero are void, count or predicate callouts */
#define DXGKP_HANDOVER_STATUS(Slot, Name, WindowsName) \
    static LONG __cdecl DxgkpHandOver##Name(VOID) \
    { \
        DxgkpHandOverUnsupported(Slot, WindowsName); \
        return STATUS_NOT_SUPPORTED; \
    }

#define DXGKP_HANDOVER_ZERO(Slot, Name, WindowsName) \
    static ULONG_PTR __cdecl DxgkpHandOver##Name(VOID) \
    { \
        DxgkpHandOverUnsupported(Slot, WindowsName); \
        return 0; \
    }

typedef struct _DXGKP_WIN32K_INTERFACE_HEADER
{
    USHORT Size;
    USHORT Version;
    ULONG Reserved;
} DXGKP_WIN32K_INTERFACE_HEADER, *PDXGKP_WIN32K_INTERFACE_HEADER;

typedef struct _DXGKP_WIN32K_PROCESS
{
    PEPROCESS Process;
} DXGKP_WIN32K_PROCESS, *PDXGKP_WIN32K_PROCESS;

typedef struct _DXGKP_WIN32K_THREAD
{
    PETHREAD Thread;
} DXGKP_WIN32K_THREAD, *PDXGKP_WIN32K_THREAD;

/* TODO: the win32k engine interface is not kept; no graphics kernel path calls the engine through it yet */
static
LONG
__cdecl
DxgkpHandOverProcessCallout(
    _Inout_ PVOID *ProcessSlot,
    _In_ const DXGKP_WIN32K_INTERFACE_HEADER *const Interface,
    _In_ UCHAR Initialize)
{
    PDXGKP_WIN32K_PROCESS Record;

    PAGED_CODE();
    ASSERT(ProcessSlot != NULL);
    ASSERT(Interface != NULL);
    ASSERT(Interface->Size >= sizeof(*Interface));

    if (Initialize)
    {
        ASSERT(*ProcessSlot == NULL);
        Record = ExAllocatePoolZero(PagedPool, sizeof(*Record), TAG_DXGK_PROCESS);
        if (Record == NULL)
            return STATUS_NO_MEMORY;
        Record->Process = PsGetCurrentProcess();
        *ProcessSlot = Record;
        return STATUS_SUCCESS;
    }

    Record = *ProcessSlot;
    ASSERT(Record != NULL);
    ASSERT(Record->Process != NULL);
    *ProcessSlot = NULL;
    ExFreePoolWithTag(Record, TAG_DXGK_PROCESS);
    return STATUS_SUCCESS;
}

static
LONG
__cdecl
DxgkpHandOverThreadCallout(
    _Inout_ PVOID *ThreadSlot,
    _In_ UCHAR Initialize)
{
    PDXGKP_WIN32K_THREAD Record;

    PAGED_CODE();
    ASSERT(ThreadSlot != NULL);

    if (Initialize)
    {
        ASSERT(*ThreadSlot == NULL);
        Record = ExAllocatePoolZero(PagedPool, sizeof(*Record), TAG_DXGK_THREAD);
        if (Record == NULL)
            return STATUS_NO_MEMORY;
        Record->Thread = PsGetCurrentThread();
        *ThreadSlot = Record;
        return STATUS_SUCCESS;
    }

    Record = *ThreadSlot;
    ASSERT(Record != NULL);
    ASSERT(Record->Thread != NULL);
    *ThreadSlot = NULL;
    ExFreePoolWithTag(Record, TAG_DXGK_THREAD);
    return STATUS_SUCCESS;
}

DXGKP_HANDOVER_ZERO(3, NotifyProcessFreezeCallout, "DxgkNotifyProcessFreezeCallout")
DXGKP_HANDOVER_ZERO(4, NotifyProcessThawCallout, "DxgkNotifyProcessThawCallout")
DXGKP_HANDOVER_STATUS(5, OpenAdapter, "DxgkOpenAdapter")
DXGKP_HANDOVER_STATUS(6, EnumAdapters2Impl, "DxgkEnumAdapters2Impl")

/* Windows 11 26100 answers 34 in every session */
#define DXGKP_SESSION_ADAPTER_LIMIT 34

static
ULONG
__cdecl
DxgkpHandOverGetMaximumAdapterCountInSession(VOID)
{
    return DXGKP_SESSION_ADAPTER_LIMIT;
}
DXGKP_HANDOVER_STATUS(8, CloseAdapterImpl, "DxgkCloseAdapterImpl")
DXGKP_HANDOVER_STATUS(9, DestroyDevice, "DxgkDestroyDevice")
DXGKP_HANDOVER_STATUS(10, Escape, "DxgkEscape")
DXGKP_HANDOVER_STATUS(11, CleanupPresentHistoryInternal, "DxgkCleanupPresentHistoryInternal")
DXGKP_HANDOVER_STATUS(12, ReleaseProcessVidPnSourceOwners, "DxgkReleaseProcessVidPnSourceOwners")
DXGKP_HANDOVER_STATUS(13, PollDisplayChildrenInternal, "DxgkPollDisplayChildrenInternal")
DXGKP_HANDOVER_STATUS(14, FlushPresentHistory, "DxgkFlushPresentHistory")
DXGKP_HANDOVER_STATUS(15, GetPathsModality, "DxgkGetPathsModality")
DXGKP_HANDOVER_STATUS(16, FunctionalizePathsModality, "DxgkFunctionalizePathsModality")
DXGKP_HANDOVER_STATUS(17, ApplyPathsModality, "DxgkApplyPathsModality")
DXGKP_HANDOVER_STATUS(18, FinalizePathsModality, "DxgkFinalizePathsModality")
DXGKP_HANDOVER_STATUS(19, PersistPathsModality, "DxgkPersistPathsModality")
DXGKP_HANDOVER_STATUS(20, FreePathsModality, "DxgkFreePathsModality")
DXGKP_HANDOVER_STATUS(21, AugmentCdsj, "DxgkAugmentCdsj")
DXGKP_HANDOVER_STATUS(22, GetPresentHistoryReadyEvent, "DxgkGetPresentHistoryReadyEvent")
DXGKP_HANDOVER_STATUS(23, GetDisplayConfigBufferSizes, "DxgkGetDisplayConfigBufferSizes")
DXGKP_HANDOVER_STATUS(24, QueryDisplayConfig, "DxgkQueryDisplayConfig")
DXGKP_HANDOVER_STATUS(25, HandleForceProjectionMonitor, "DxgkHandleForceProjectionMonitor")
DXGKP_HANDOVER_STATUS(26, UpdateCddDevmodeExtraData, "DxgkUpdateCddDevmodeExtraData")
DXGKP_HANDOVER_STATUS(27, ProcessDisplayCalloutBatch, "DxgkProcessDisplayCalloutBatch")
DXGKP_HANDOVER_STATUS(28, DisplayConfigDeviceInfo, "DxgkDisplayConfigDeviceInfo")
DXGKP_HANDOVER_STATUS(29, GetAdapterDeviceDesc, "DxgkGetAdapterDeviceDesc")
DXGKP_HANDOVER_STATUS(30, GetMonitorInternalInfo, "DxgkGetMonitorInternalInfo")
DXGKP_HANDOVER_STATUS(31, BeginTopologyTransition, "DxgkBeginTopologyTransition")
DXGKP_HANDOVER_STATUS(32, CompleteTopologyTransition, "DxgkCompleteTopologyTransition")
DXGKP_HANDOVER_ZERO(33, NeedToEnableCddPrimary, "DxgkNeedToEnableCddPrimary")
DXGKP_HANDOVER_STATUS(34, InvalidateMonitorConnections, "DxgkInvalidateMonitorConnections")
DXGKP_HANDOVER_STATUS(35, WriteDiagEntry, "DxgkWriteDiagEntry")
DXGKP_HANDOVER_STATUS(36, GetAdapterDefaultScaling, "DxgkGetAdapterDefaultScaling")
DXGKP_HANDOVER_STATUS(37, ConvertDisplayConfigCScalingToDdiScaling, "DxgkConvertDisplayConfigCScalingToDdiScaling")
DXGKP_HANDOVER_ZERO(38, GetGlobalRawmodeFlag, "DxgkGetGlobalRawmodeFlag")
DXGKP_HANDOVER_STATUS(39, SetGlobalRawmodeFlag, "DxgkSetGlobalRawmodeFlag")
DXGKP_HANDOVER_STATUS(40, QueryModeListCacheLuid, "DxgkQueryModeListCacheLuid")
DXGKP_HANDOVER_STATUS(42, SessionConnected, "DxgkSessionConnected")
DXGKP_HANDOVER_STATUS(43, PreSessionDisconnected, "DxgkPreSessionDisconnected")
DXGKP_HANDOVER_STATUS(44, SessionDisconnected, "DxgkSessionDisconnected")
DXGKP_HANDOVER_STATUS(45, SessionReconnected, "DxgkSessionReconnected")
DXGKP_HANDOVER_STATUS(46, GetAdapter, "DxgkGetAdapter")
DXGKP_HANDOVER_STATUS(47, ReleaseAdapter, "DxgkReleaseAdapter")
DXGKP_HANDOVER_STATUS(48, DesktopSwitch, "DxgkDesktopSwitch")
DXGKP_HANDOVER_STATUS(49, StatusChangeNotify, "DxgkStatusChangeNotify")
DXGKP_HANDOVER_STATUS(50, EnableUnorderedWaitsForDevice, "DxgkEnableUnorderedWaitsForDevice")
DXGKP_HANDOVER_STATUS(51, CddVerifyCddDevMode, "DxgkCddVerifyCddDevMode")
DXGKP_HANDOVER_ZERO(52, IsVidPnSourceOwnerDwm, "DxgkIsVidPnSourceOwnerDwm")
DXGKP_HANDOVER_ZERO(53, IsVidPnSourceOwnerExclusive, "DxgkIsVidPnSourceOwnerExclusive")
DXGKP_HANDOVER_STATUS(54, GetMonitorDeviceObject, "DxgkGetMonitorDeviceObject")
DXGKP_HANDOVER_STATUS(55, RegisterDwmProcess, "DxgkRegisterDwmProcess")
DXGKP_HANDOVER_STATUS(56, GetSharedResourceAdapterLuid, "DxgkGetSharedResourceAdapterLuid")
DXGKP_HANDOVER_STATUS(57, GetSharedAllocationObjectType, "DxgkGetSharedAllocationObjectType")
DXGKP_HANDOVER_STATUS(58, GetSharedSyncObjectType, "DxgkGetSharedSyncObjectType")
DXGKP_HANDOVER_STATUS(59, GetDisplayManagerObjectType, "DxgkGetDisplayManagerObjectType")
DXGKP_HANDOVER_STATUS(60, GetProcessInterferenceCount, "DxgkGetProcessInterferenceCount")
DXGKP_HANDOVER_STATUS(61, GetGpuUsageStatistics, "DxgkGetGpuUsageStatistics")
DXGKP_HANDOVER_STATUS(62, UpdateGdiInfo, "DxgkUpdateGdiInfo")
DXGKP_HANDOVER_STATUS(63, SetPresenterViewMode, "DxgkSetPresenterViewMode")
DXGKP_HANDOVER_STATUS(64, GetPresenterViewMode, "DxgkGetPresenterViewMode")
DXGKP_HANDOVER_ZERO(65, SetProcessStatus, "DxgkSetProcessStatus")
DXGKP_HANDOVER_STATUS(66, ConvertLegacyQDCAdapterAndIdToActual, "DxgkConvertLegacyQDCAdapterAndIdToActual")
DXGKP_HANDOVER_STATUS(67, DisplayOnOff, "DxgkDisplayOnOff")
DXGKP_HANDOVER_ZERO(68, IsVirtualizationDisabledForTarget, "DxgkIsVirtualizationDisabledForTarget")
DXGKP_HANDOVER_ZERO(69, IsSourceInHardwareClone, "DxgkIsSourceInHardwareClone")
DXGKP_HANDOVER_STATUS(70, ProcessLockScreen, "DxgkProcessLockScreen")
DXGKP_HANDOVER_STATUS(71, CopyPathsModality, "DxgkCopyPathsModality")
DXGKP_HANDOVER_STATUS(72, ApplyCdsjToPathsModality, "DxgkApplyCdsjToPathsModality")
DXGKP_HANDOVER_STATUS(73, UpdateDpiInfoForNewOverride, "DxgkUpdateDpiInfoForNewOverride")
DXGKP_HANDOVER_STATUS(74, InitializeDpi, "DxgkInitializeDpi")
DXGKP_HANDOVER_STATUS(75, GetDpiOverrideForSource, "DxgkGetDpiOverrideForSource")
DXGKP_HANDOVER_STATUS(76, GetLegacyDpiInfo, "DxgkGetLegacyDpiInfo")
DXGKP_HANDOVER_STATUS(77, Win32kSetPointerPosition, "DxgkWin32kSetPointerPosition")
DXGKP_HANDOVER_STATUS(78, Win32kSetPointerShape, "DxgkWin32kSetPointerShape")
DXGKP_HANDOVER_ZERO(79, GetUseHWGPUInRemoteSession, "DxgkGetUseHWGPUInRemoteSession")
DXGKP_HANDOVER_STATUS(80, ChangeD3RequestsState, "DxgkChangeD3RequestsState")
DXGKP_HANDOVER_STATUS(81, GetMonitorEdid, "DxgkGetMonitorEdid")
DXGKP_HANDOVER_STATUS(82, ConvertPathsModalityToDisplayConfig, "DxgkConvertPathsModalityToDisplayConfig")
DXGKP_HANDOVER_STATUS(83, ConvertDisplayConfigToDevMode, "DxgkConvertDisplayConfigToDevMode")
DXGKP_HANDOVER_STATUS(84, DDisplayEnumInternal, "DxgkDDisplayEnumInternal")
DXGKP_HANDOVER_STATUS(85, GetMonitorDisplayId, "DxgkGetMonitorDisplayId")
DXGKP_HANDOVER_STATUS(86, EnumerateModesForPathsModality, "DxgkEnumerateModesForPathsModality")
DXGKP_HANDOVER_STATUS(87, CreateLiveDumpWithWdLogs, "DxgCreateLiveDumpWithWdLogs")
DXGKP_HANDOVER_STATUS(88, DispMgrReferenceObjectByHandle, "DxgkDispMgrReferenceObjectByHandle")
DXGKP_HANDOVER_ZERO(89, DispMgrIsTargetOwned, "DxgkDispMgrIsTargetOwned")
DXGKP_HANDOVER_STATUS(90, CheckDisplayState, "DxgkCheckDisplayState")
DXGKP_HANDOVER_STATUS(91, SetKernelDisplayPolicy, "DxgkSetKernelDisplayPolicy")
DXGKP_HANDOVER_STATUS(92, SendDisplayBrokerMessage, "DxgkSendDisplayBrokerMessage")
DXGKP_HANDOVER_STATUS(93, GetWddmRemoteSessionGdiViewRange, "DxgkGetWddmRemoteSessionGdiViewRange")
DXGKP_HANDOVER_STATUS(94, GetVirtualRefreshRateInfo, "DxgkGetVirtualRefreshRateInfo")
DXGKP_HANDOVER_STATUS(95, GetMonitorHash, "DxgkGetMonitorHash")
DXGKP_HANDOVER_STATUS(96, LogAndUpdateQDCCacheForDatabaseQuery, "DxgkLogAndUpdateQDCCacheForDatabaseQuery")
DXGKP_HANDOVER_STATUS(97, QueryDatabaseFromQDCCache, "DxgkQueryDatabaseFromQDCCache")

static
VOID
__cdecl
DxgkpHandOverWin32FreePool(
    _In_opt_ PVOID Pool)
{
    PDXGKP_WIN32_FREE_POOL FreePool;

    if (ReadAcquire(&DxgkpWin32kImportsResolved) == 0)
    {
        DxgkpHandOverUnsupported(0, "W32kStub_Win32FreePool");
        return;
    }
    FreePool = (PDXGKP_WIN32_FREE_POOL)DxgkpWin32kImports[DxgkpWin32kWin32FreePool];
    ASSERT(FreePool != NULL);
    FreePool(Pool);
}

static PVOID const DxgkpHandOverCallouts[DXGKP_HANDOVER_CALLOUTS] =
{
    [0] = (PVOID)DxgkpHandOverWin32FreePool,
    [1] = (PVOID)DxgkpHandOverWin32FreePool,
    [2] = (PVOID)DxgkpHandOverProcessCallout,
    [3] = (PVOID)DxgkpHandOverNotifyProcessFreezeCallout,
    [4] = (PVOID)DxgkpHandOverNotifyProcessThawCallout,
    [5] = (PVOID)DxgkpHandOverOpenAdapter,
    [6] = (PVOID)DxgkpHandOverEnumAdapters2Impl,
    [7] = (PVOID)DxgkpHandOverGetMaximumAdapterCountInSession,
    [8] = (PVOID)DxgkpHandOverCloseAdapterImpl,
    [9] = (PVOID)DxgkpHandOverDestroyDevice,
    [10] = (PVOID)DxgkpHandOverEscape,
    [11] = (PVOID)DxgkpHandOverCleanupPresentHistoryInternal,
    [12] = (PVOID)DxgkpHandOverReleaseProcessVidPnSourceOwners,
    [13] = (PVOID)DxgkpHandOverPollDisplayChildrenInternal,
    [14] = (PVOID)DxgkpHandOverFlushPresentHistory,
    [15] = (PVOID)DxgkpHandOverGetPathsModality,
    [16] = (PVOID)DxgkpHandOverFunctionalizePathsModality,
    [17] = (PVOID)DxgkpHandOverApplyPathsModality,
    [18] = (PVOID)DxgkpHandOverFinalizePathsModality,
    [19] = (PVOID)DxgkpHandOverPersistPathsModality,
    [20] = (PVOID)DxgkpHandOverFreePathsModality,
    [21] = (PVOID)DxgkpHandOverAugmentCdsj,
    [22] = (PVOID)DxgkpHandOverGetPresentHistoryReadyEvent,
    [23] = (PVOID)DxgkpHandOverGetDisplayConfigBufferSizes,
    [24] = (PVOID)DxgkpHandOverQueryDisplayConfig,
    [25] = (PVOID)DxgkpHandOverHandleForceProjectionMonitor,
    [26] = (PVOID)DxgkpHandOverUpdateCddDevmodeExtraData,
    [27] = (PVOID)DxgkpHandOverProcessDisplayCalloutBatch,
    [28] = (PVOID)DxgkpHandOverDisplayConfigDeviceInfo,
    [29] = (PVOID)DxgkpHandOverGetAdapterDeviceDesc,
    [30] = (PVOID)DxgkpHandOverGetMonitorInternalInfo,
    [31] = (PVOID)DxgkpHandOverBeginTopologyTransition,
    [32] = (PVOID)DxgkpHandOverCompleteTopologyTransition,
    [33] = (PVOID)DxgkpHandOverNeedToEnableCddPrimary,
    [34] = (PVOID)DxgkpHandOverInvalidateMonitorConnections,
    [35] = (PVOID)DxgkpHandOverWriteDiagEntry,
    [36] = (PVOID)DxgkpHandOverGetAdapterDefaultScaling,
    [37] = (PVOID)DxgkpHandOverConvertDisplayConfigCScalingToDdiScaling,
    [38] = (PVOID)DxgkpHandOverGetGlobalRawmodeFlag,
    [39] = (PVOID)DxgkpHandOverSetGlobalRawmodeFlag,
    [40] = (PVOID)DxgkpHandOverQueryModeListCacheLuid,
    [41] = (PVOID)DxgkpHandOverThreadCallout,
    [42] = (PVOID)DxgkpHandOverSessionConnected,
    [43] = (PVOID)DxgkpHandOverPreSessionDisconnected,
    [44] = (PVOID)DxgkpHandOverSessionDisconnected,
    [45] = (PVOID)DxgkpHandOverSessionReconnected,
    [46] = (PVOID)DxgkpHandOverGetAdapter,
    [47] = (PVOID)DxgkpHandOverReleaseAdapter,
    [48] = (PVOID)DxgkpHandOverDesktopSwitch,
    [49] = (PVOID)DxgkpHandOverStatusChangeNotify,
    [50] = (PVOID)DxgkpHandOverEnableUnorderedWaitsForDevice,
    [51] = (PVOID)DxgkpHandOverCddVerifyCddDevMode,
    [52] = (PVOID)DxgkpHandOverIsVidPnSourceOwnerDwm,
    [53] = (PVOID)DxgkpHandOverIsVidPnSourceOwnerExclusive,
    [54] = (PVOID)DxgkpHandOverGetMonitorDeviceObject,
    [55] = (PVOID)DxgkpHandOverRegisterDwmProcess,
    [56] = (PVOID)DxgkpHandOverGetSharedResourceAdapterLuid,
    [57] = (PVOID)DxgkpHandOverGetSharedAllocationObjectType,
    [58] = (PVOID)DxgkpHandOverGetSharedSyncObjectType,
    [59] = (PVOID)DxgkpHandOverGetDisplayManagerObjectType,
    [60] = (PVOID)DxgkpHandOverGetProcessInterferenceCount,
    [61] = (PVOID)DxgkpHandOverGetGpuUsageStatistics,
    [62] = (PVOID)DxgkpHandOverUpdateGdiInfo,
    [63] = (PVOID)DxgkpHandOverSetPresenterViewMode,
    [64] = (PVOID)DxgkpHandOverGetPresenterViewMode,
    [65] = (PVOID)DxgkpHandOverSetProcessStatus,
    [66] = (PVOID)DxgkpHandOverConvertLegacyQDCAdapterAndIdToActual,
    [67] = (PVOID)DxgkpHandOverDisplayOnOff,
    [68] = (PVOID)DxgkpHandOverIsVirtualizationDisabledForTarget,
    [69] = (PVOID)DxgkpHandOverIsSourceInHardwareClone,
    [70] = (PVOID)DxgkpHandOverProcessLockScreen,
    [71] = (PVOID)DxgkpHandOverCopyPathsModality,
    [72] = (PVOID)DxgkpHandOverApplyCdsjToPathsModality,
    [73] = (PVOID)DxgkpHandOverUpdateDpiInfoForNewOverride,
    [74] = (PVOID)DxgkpHandOverInitializeDpi,
    [75] = (PVOID)DxgkpHandOverGetDpiOverrideForSource,
    [76] = (PVOID)DxgkpHandOverGetLegacyDpiInfo,
    [77] = (PVOID)DxgkpHandOverWin32kSetPointerPosition,
    [78] = (PVOID)DxgkpHandOverWin32kSetPointerShape,
    [79] = (PVOID)DxgkpHandOverGetUseHWGPUInRemoteSession,
    [80] = (PVOID)DxgkpHandOverChangeD3RequestsState,
    [81] = (PVOID)DxgkpHandOverGetMonitorEdid,
    [82] = (PVOID)DxgkpHandOverConvertPathsModalityToDisplayConfig,
    [83] = (PVOID)DxgkpHandOverConvertDisplayConfigToDevMode,
    [84] = (PVOID)DxgkpHandOverDDisplayEnumInternal,
    [85] = (PVOID)DxgkpHandOverGetMonitorDisplayId,
    [86] = (PVOID)DxgkpHandOverEnumerateModesForPathsModality,
    [87] = (PVOID)DxgkpHandOverCreateLiveDumpWithWdLogs,
    [88] = (PVOID)DxgkpHandOverDispMgrReferenceObjectByHandle,
    [89] = (PVOID)DxgkpHandOverDispMgrIsTargetOwned,
    [90] = (PVOID)DxgkpHandOverCheckDisplayState,
    [91] = (PVOID)DxgkpHandOverSetKernelDisplayPolicy,
    [92] = (PVOID)DxgkpHandOverSendDisplayBrokerMessage,
    [93] = (PVOID)DxgkpHandOverGetWddmRemoteSessionGdiViewRange,
    [94] = (PVOID)DxgkpHandOverGetVirtualRefreshRateInfo,
    [95] = (PVOID)DxgkpHandOverGetMonitorHash,
    [96] = (PVOID)DxgkpHandOverLogAndUpdateQDCCacheForDatabaseQuery,
    [97] = (PVOID)DxgkpHandOverQueryDatabaseFromQDCCache,
};

static
NTSTATUS
DxgkpResolveWin32kImports(
    _In_opt_ PVOID Image)
{
    PVOID Resolved[DxgkpWin32kImportCount];
    ULONG Missing;
    ULONG Index;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (ReadAcquire(&DxgkpWin32kImportsResolved) != 0)
        return STATUS_SUCCESS;
    if (Image == NULL)
        return STATUS_INVALID_PARAMETER;

    Missing = 0;
    for (Index = 0; Index < DxgkpWin32kImportCount; Index++)
    {
        Resolved[Index] = RtlFindExportedRoutineByName(Image, DxgkpWin32kImportNames[Index]);
        if (Resolved[Index] == NULL)
            Missing++;
    }
    if (Missing != 0)
    {
        DXGKRNL_WARN("win32k hand-over: image %p does not export %lu of the %lu win32k routines\n",
                     Image, Missing, (ULONG)DxgkpWin32kImportCount);
        return STATUS_INVALID_PARAMETER;
    }

    KeEnterCriticalRegion();
    ExfAcquirePushLockExclusive(&DxgkpWin32kImportLock);
    if (DxgkpWin32kImportsResolved == 0)
    {
        RtlCopyMemory(DxgkpWin32kImports, Resolved, sizeof(DxgkpWin32kImports));
        WriteRelease(&DxgkpWin32kImportsResolved, 1);
    }
    ASSERT(DxgkpWin32kImportsResolved == 1);
    ExfReleasePushLockExclusive(&DxgkpWin32kImportLock);
    KeLeaveCriticalRegion();
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkpDispatchWin32kHandOver(
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack)
{
    PDXGKP_WIN32K_HANDOVER HandOver;
    PDXGKP_WIN32K_HANDOVER Output;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Stack == IoGetCurrentIrpStackLocation(Irp));
    ASSERT(Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_DXGK_WIN32K_HANDOVER);

    Irp->IoStatus.Information = 0;
    HandOver = Stack->Parameters.DeviceIoControl.Type3InputBuffer;
    Output = Irp->UserBuffer;
    if (Stack->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    else if (sizeof(PVOID) != 8)
    {
        /* TODO: the hand-over layout of a 32-bit kernel; Windows 11 has none */
        Status = STATUS_NOT_SUPPORTED;
    }
    else if (Stack->Parameters.DeviceIoControl.InputBufferLength < DXGKP_HANDOVER_SIZE ||
             Stack->Parameters.DeviceIoControl.OutputBufferLength < DXGKP_HANDOVER_SIZE)
    {
        Status = STATUS_INVALID_BUFFER_SIZE;
    }
    else if (HandOver == NULL || Output == NULL ||
             HandOver->Size != DXGKP_HANDOVER_SIZE || HandOver->Version != DXGKP_HANDOVER_VERSION)
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else
    {
        Status = DxgkpResolveWin32kImports(HandOver->Win32kImage);
    }

    if (NT_SUCCESS(Status))
    {
        for (Index = 0; Index < DXGKP_HANDOVER_CALLOUTS; Index++)
            ASSERT(DxgkpHandOverCallouts[Index] != NULL);
        RtlCopyMemory(Output->Callouts, DxgkpHandOverCallouts, sizeof(Output->Callouts));
        Irp->IoStatus.Information = DXGKP_HANDOVER_SIZE;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}
