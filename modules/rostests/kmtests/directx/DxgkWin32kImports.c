/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every graphics kernel routine the window manager's drivers bind to is exported
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

NTSYSAPI
PVOID
NTAPI
RtlFindExportedRoutineByName(
    _In_ PVOID ImageBase,
    _In_ PCSTR RoutineName);

typedef struct _IMPORT_GROUP
{
    PCSTR Module;
    const PCSTR *Names;
    ULONG Count;
} IMPORT_GROUP;

static const PCSTR Group0[] =
{
    "DxgkGetSessionTokenManager",
    "DxgkOpenDwmHandleForCompositionObjectReference",
    "DxgkReferenceCompositionObject",
    "DxgkReleaseCompositionObjectReference",
    "DxgkSetCompositionSurfaceInkCookie",
    "g_OutputDuplicationTestControl",
};

static const PCSTR Group1[] =
{
    "DxgkCloseAdapterInternal",
    "DxgkOpenAdapterFromLuidInternal",
    "DxgkWaitForVerticalBlankEventInternal",
};

static const PCSTR Group2[] =
{
    "NtDxgkCancelPresents",
    "NtDxgkCheckSinglePlaneForMultiPlaneOverlaySupport",
    "NtDxgkConnectDoorbell",
    "NtDxgkCreateDoorbell",
    "NtDxgkCreateNativeFence",
    "NtDxgkCreateTrackedWorkload",
    "NtDxgkDestroyDoorbell",
    "NtDxgkDestroyTrackedWorkload",
    "NtDxgkDisplayMuxSwitchExecute",
    "NtDxgkDisplayMuxSwitchFinish",
    "NtDxgkDisplayMuxSwitchPrepare",
    "NtDxgkDisplayPortOperation",
    "NtDxgkDispMgrOperation",
    "NtDxgkDuplicateHandle",
    "NtDxgkEnumAdapters3",
    "NtDxgkEnumProcesses",
    "NtDxgkGetAvailableTrackedWorkloadIndex",
    "NtDxgkGetNativeFenceLogDetail",
    "NtDxgkGetProcessList",
    "NtDxgkGetProperties",
    "NtDxgkGetTrackedWorkloadStatistics",
    "NtDxgkIsFeatureEnabled",
    "NtDxgkNotifyWorkSubmission",
    "NtDxgkOpenNativeFenceFromNtHandle",
    "NtDxgkOutputDuplPresentToHwQueue",
    "NtDxgkPinResources",
    "NtDxgkRegisterVailProcess",
    "NtDxgkResetTrackedWorkloadStatistics",
    "NtDxgkSetProperties",
    "NtDxgkSubmitPresentBltToHwQueue",
    "NtDxgkSubmitPresentToHwQueue",
    "NtDxgkUnpinResources",
    "NtDxgkUpdateTrackedWorkload",
    "NtDxgkVailConnect",
    "NtDxgkVailDisconnect",
    "NtDxgkVailPromoteCompositionSurface",
    "NtGdiDdDDIAbandonSwapChain",
    "NtGdiDdDDIAcquireKeyedMutex",
    "NtGdiDdDDIAcquireKeyedMutex2",
    "NtGdiDdDDIAcquireSwapChain",
    "NtGdiDdDDIAddSurfaceToSwapChain",
    "NtGdiDdDDIAdjustFullscreenGamma",
    "NtGdiDdDDICacheHybridQueryValue",
    "NtGdiDdDDIChangeVideoMemoryReservation",
    "NtGdiDdDDICheckExclusiveOwnership",
    "NtGdiDdDDICheckMonitorPowerState",
    "NtGdiDdDDICheckMultiPlaneOverlaySupport",
    "NtGdiDdDDICheckMultiPlaneOverlaySupport2",
    "NtGdiDdDDICheckMultiPlaneOverlaySupport3",
    "NtGdiDdDDICheckOcclusion",
    "NtGdiDdDDICheckSharedResourceAccess",
    "NtGdiDdDDICheckVidPnExclusiveOwnership",
    "NtGdiDdDDICloseAdapter",
    "NtGdiDdDDIConfigureSharedResource",
    "NtGdiDdDDICreateAllocation",
    "NtGdiDdDDICreateBundleObject",
    "NtGdiDdDDICreateContext",
    "NtGdiDdDDICreateContextVirtual",
    "NtGdiDdDDICreateDevice",
    "NtGdiDdDDICreateHwContext",
    "NtGdiDdDDICreateHwQueue",
    "NtGdiDdDDICreateKeyedMutex",
    "NtGdiDdDDICreateKeyedMutex2",
    "NtGdiDdDDICreateOutputDupl",
    "NtGdiDdDDICreateOverlay",
    "NtGdiDdDDICreatePagingQueue",
    "NtGdiDdDDICreateProtectedSession",
    "NtGdiDdDDICreateSwapChain",
    "NtGdiDdDDICreateSynchronizationObject",
    "NtGdiDdDDIDDisplayEnum",
    "NtGdiDdDDIDestroyAllocation",
    "NtGdiDdDDIDestroyAllocation2",
    "NtGdiDdDDIDestroyContext",
    "NtGdiDdDDIDestroyDevice",
    "NtGdiDdDDIDestroyHwContext",
    "NtGdiDdDDIDestroyHwQueue",
    "NtGdiDdDDIDestroyKeyedMutex",
    "NtGdiDdDDIDestroyOutputDupl",
    "NtGdiDdDDIDestroyOverlay",
    "NtGdiDdDDIDestroyPagingQueue",
    "NtGdiDdDDIDestroyProtectedSession",
    "NtGdiDdDDIDestroySynchronizationObject",
    "NtGdiDdDDIDispMgrCreate",
    "NtGdiDdDDIDispMgrSourceOperation",
    "NtGdiDdDDIDispMgrTargetOperation",
    "NtGdiDdDDIEnumAdapters",
    "NtGdiDdDDIEnumAdapters2",
    "NtGdiDdDDIEscape",
    "NtGdiDdDDIEvict",
    "NtGdiDdDDIExtractBundleObject",
    "NtGdiDdDDIFlipOverlay",
    "NtGdiDdDDIFlushHeapTransitions",
    "NtGdiDdDDIFreeGpuVirtualAddress",
    "NtGdiDdDDIGetAllocationPriority",
    "NtGdiDdDDIGetCachedHybridQueryValue",
    "NtGdiDdDDIGetContextInProcessSchedulingPriority",
    "NtGdiDdDDIGetContextSchedulingPriority",
    "NtGdiDdDDIGetDeviceState",
    "NtGdiDdDDIGetDisplayModeList",
    "NtGdiDdDDIGetDWMVerticalBlankEvent",
    "NtGdiDdDDIGetMemoryBudgetTarget",
    "NtGdiDdDDIGetMultiPlaneOverlayCaps",
    "NtGdiDdDDIGetMultisampleMethodList",
    "NtGdiDdDDIGetOverlayState",
    "NtGdiDdDDIGetPostCompositionCaps",
    "NtGdiDdDDIGetPresentHistory",
    "NtGdiDdDDIGetProcessDeviceRemovalSupport",
    "NtGdiDdDDIGetProcessSchedulingPriorityBand",
    "NtGdiDdDDIGetProcessSchedulingPriorityClass",
    "NtGdiDdDDIGetResourcePresentPrivateDriverData",
    "NtGdiDdDDIGetRuntimeData",
    "NtGdiDdDDIGetScanLine",
    "NtGdiDdDDIGetSetSwapChainMetadata",
    "NtGdiDdDDIGetSharedPrimaryHandle",
    "NtGdiDdDDIGetSharedResourceAdapterLuid",
    "NtGdiDdDDIGetSharedResourceAdapterLuidFlipManager",
    "NtGdiDdDDIGetSwapChainSurfacePhysicalAddress",
    "NtGdiDdDDIGetYieldPercentage",
    "NtGdiDdDDIInvalidateActiveVidPn",
    "NtGdiDdDDIInvalidateCache",
    "NtGdiDdDDILock",
    "NtGdiDdDDILock2",
    "NtGdiDdDDIMakeResident",
    "NtGdiDdDDIMapGpuVirtualAddress",
    "NtGdiDdDDIMarkDeviceAsError",
    "NtGdiDdDDINetDispGetNextChunkInfo",
    "NtGdiDdDDINetDispQueryMiracastDisplayDeviceStatus",
    "NtGdiDdDDINetDispQueryMiracastDisplayDeviceSupport",
    "NtGdiDdDDINetDispStartMiracastDisplayDevice",
    "NtGdiDdDDINetDispStopMiracastDisplayDevice",
    "NtGdiDdDDIOfferAllocations",
    "NtGdiDdDDIOpenAdapterFromDeviceName",
    "NtGdiDdDDIOpenAdapterFromHdc",
    "NtGdiDdDDIOpenAdapterFromLuid",
    "NtGdiDdDDIOpenBundleObjectNtHandleFromName",
    "NtGdiDdDDIOpenKeyedMutex",
    "NtGdiDdDDIOpenKeyedMutex2",
    "NtGdiDdDDIOpenKeyedMutexFromNtHandle",
    "NtGdiDdDDIOpenNtHandleFromName",
    "NtGdiDdDDIOpenProtectedSessionFromNtHandle",
    "NtGdiDdDDIOpenResource",
    "NtGdiDdDDIOpenResourceFromNtHandle",
    "NtGdiDdDDIOpenSwapChain",
    "NtGdiDdDDIOpenSynchronizationObject",
    "NtGdiDdDDIOpenSyncObjectFromNtHandle",
    "NtGdiDdDDIOpenSyncObjectFromNtHandle2",
    "NtGdiDdDDIOpenSyncObjectNtHandleFromName",
    "NtGdiDdDDIOutputDuplGetFrameInfo",
    "NtGdiDdDDIOutputDuplGetMetaData",
    "NtGdiDdDDIOutputDuplGetPointerShapeData",
    "NtGdiDdDDIOutputDuplPresent",
    "NtGdiDdDDIOutputDuplReleaseFrame",
    "NtGdiDdDDIPollDisplayChildren",
    "NtGdiDdDDIPresent",
    "NtGdiDdDDIPresentMultiPlaneOverlay",
    "NtGdiDdDDIPresentMultiPlaneOverlay2",
    "NtGdiDdDDIPresentMultiPlaneOverlay3",
    "NtGdiDdDDIPresentRedirected",
    "NtGdiDdDDIQueryAdapterInfo",
    "NtGdiDdDDIQueryAllocationResidency",
    "NtGdiDdDDIQueryClockCalibration",
    "NtGdiDdDDIQueryFSEBlock",
    "NtGdiDdDDIQueryProcessOfferInfo",
    "NtGdiDdDDIQueryProtectedSessionInfoFromNtHandle",
    "NtGdiDdDDIQueryProtectedSessionStatus",
    "NtGdiDdDDIQueryRemoteVidPnSourceFromGdiDisplayName",
    "NtGdiDdDDIQueryResourceInfo",
    "NtGdiDdDDIQueryResourceInfoFromNtHandle",
    "NtGdiDdDDIQueryStatistics",
    "NtGdiDdDDIQueryVideoMemoryInfo",
    "NtGdiDdDDIQueryVidPnExclusiveOwnership",
    "NtGdiDdDDIReclaimAllocations",
    "NtGdiDdDDIReclaimAllocations2",
    "NtGdiDdDDIReleaseKeyedMutex",
    "NtGdiDdDDIReleaseKeyedMutex2",
    "NtGdiDdDDIReleaseProcessVidPnSourceOwners",
    "NtGdiDdDDIReleaseSwapChain",
    "NtGdiDdDDIRemoveSurfaceFromSwapChain",
    "NtGdiDdDDIRender",
    "NtGdiDdDDIReserveGpuVirtualAddress",
    "NtGdiDdDDISetAllocationPriority",
    "NtGdiDdDDISetContextInProcessSchedulingPriority",
    "NtGdiDdDDISetContextSchedulingPriority",
    "NtGdiDdDDISetDisplayMode",
    "NtGdiDdDDISetDodIndirectSwapchain",
    "NtGdiDdDDISetFSEBlock",
    "NtGdiDdDDISetGammaRamp",
    "NtGdiDdDDISetHwProtectionTeardownRecovery",
    "NtGdiDdDDISetMemoryBudgetTarget",
    "NtGdiDdDDISetMonitorColorSpaceTransform",
    "NtGdiDdDDISetProcessDeviceRemovalSupport",
    "NtGdiDdDDISetProcessSchedulingPriorityBand",
    "NtGdiDdDDISetProcessSchedulingPriorityClass",
    "NtGdiDdDDISetQueuedLimit",
    "NtGdiDdDDISetStablePowerState",
    "NtGdiDdDDISetStereoEnabled",
    "NtGdiDdDDISetSyncRefreshCountWaitTarget",
    "NtGdiDdDDISetVidPnSourceHwProtection",
    "NtGdiDdDDISetVidPnSourceOwner",
    "NtGdiDdDDISetYieldPercentage",
    "NtGdiDdDDIShareObjects",
    "NtGdiDdDDISignalSynchronizationObject",
    "NtGdiDdDDISignalSynchronizationObjectFromCpu",
    "NtGdiDdDDISignalSynchronizationObjectFromGpu",
    "NtGdiDdDDISignalSynchronizationObjectFromGpu2",
    "NtGdiDdDDISubmitCommand",
    "NtGdiDdDDISubmitCommandToHwQueue",
    "NtGdiDdDDISubmitSignalSyncObjectsToHwQueue",
    "NtGdiDdDDISubmitWaitForSyncObjectsToHwQueue",
    "NtGdiDdDDITrimProcessCommitment",
    "NtGdiDdDDIUnlock",
    "NtGdiDdDDIUnlock2",
    "NtGdiDdDDIUnOrderedPresentSwapChain",
    "NtGdiDdDDIUpdateAllocationProperty",
    "NtGdiDdDDIUpdateGpuVirtualAddress",
    "NtGdiDdDDIUpdateOverlay",
    "NtGdiDdDDIWaitForIdle",
    "NtGdiDdDDIWaitForSynchronizationObject",
    "NtGdiDdDDIWaitForSynchronizationObjectFromCpu",
    "NtGdiDdDDIWaitForSynchronizationObjectFromGpu",
    "NtGdiDdDDIWaitForVerticalBlankEvent",
    "NtGdiDdDDIWaitForVerticalBlankEvent2",
};

static const PCSTR Group3[] =
{
    "NtFlipObjectAddContent",
    "NtFlipObjectAddPoolBuffer",
    "NtFlipObjectConsumerAcquirePresent",
    "NtFlipObjectConsumerAdjustUsageReference",
    "NtFlipObjectConsumerBeginProcessPresent",
    "NtFlipObjectConsumerEndProcessPresent",
    "NtFlipObjectConsumerPostMessage",
    "NtFlipObjectConsumerQueryBufferInfo",
    "NtFlipObjectCreate",
    "NtFlipObjectDisconnectEndpoint",
    "NtFlipObjectEnablePresentStatisticsType",
    "NtFlipObjectOpen",
    "NtFlipObjectPresentCancel",
    "NtFlipObjectQueryBufferAvailableEvent",
    "NtFlipObjectQueryEndpointConnected",
    "NtFlipObjectQueryLostEvent",
    "NtFlipObjectQueryNextMessageToProducer",
    "NtFlipObjectReadNextMessageToProducer",
    "NtFlipObjectRemoveContent",
    "NtFlipObjectRemovePoolBuffer",
    "NtFlipObjectSetContent",
};

static const PCSTR Group4[] =
{
    "NtBindCompositionSurface",
    "NtConfirmCompositionSurfaceIndependentFlipEntry",
    "NtCreateCompositionSurfaceHandle",
    "NtNotifyPresentToCompositionSurface",
    "NtOpenCompositionSurfaceDirtyRegion",
    "NtOpenCompositionSurfaceRealizationInfo",
    "NtOpenCompositionSurfaceSectionInfo",
    "NtQueryCompositionSurfaceBinding",
    "NtQueryCompositionSurfaceFrameRate",
    "NtQueryCompositionSurfaceHDRMetaData",
    "NtQueryCompositionSurfaceRenderingRealization",
    "NtQueryCompositionSurfaceStatistics",
    "NtSetCompositionSurfaceAnalogExclusive",
    "NtSetCompositionSurfaceBufferUsage",
    "NtSetCompositionSurfaceDirectFlipState",
    "NtSetCompositionSurfaceIndependentFlipInfo",
    "NtSetCompositionSurfaceStatistics",
    "NtUnBindCompositionSurface",
    "NtValidateCompositionSurfaceHandle",
};

static const PCSTR Group5[] =
{
    "NtTokenManagerConfirmOutstandingAnalogToken",
    "NtTokenManagerCreateCompositionTokenHandle",
    "NtTokenManagerCreateFlipObjectReturnTokenHandle",
    "NtTokenManagerCreateFlipObjectTokenHandle",
    "NtTokenManagerGetAnalogExclusiveSurfaceUpdates",
    "NtTokenManagerGetAnalogExclusiveTokenEvent",
    "NtTokenManagerOpenSectionAndEvents",
    "NtTokenManagerThread",
};

static const IMPORT_GROUP Groups[] =
{
    { "dxgkrnl.sys", Group0, RTL_NUMBER_OF(Group0) },
    { "ext-ms-win-core-win32k-dxgk-internal-l1-1-0.dll", Group1, RTL_NUMBER_OF(Group1) },
    { "ext-ms-win-core-win32k-dxgk-l1-1-0.dll", Group2, RTL_NUMBER_OF(Group2) },
    { "ext-ms-win-core-win32k-flipmgr-l1-1-1.dll", Group3, RTL_NUMBER_OF(Group3) },
    { "ext-ms-win-core-win32k-surfmgr-l1-1-1.dll", Group4, RTL_NUMBER_OF(Group4) },
    { "ext-ms-win-core-win32k-tokenmgr-l1-1-0.dll", Group5, RTL_NUMBER_OF(Group5) },
};

static
PVOID
FindGraphicsKernel(VOID)
{
    PRTL_PROCESS_MODULES Modules;
    PVOID Base = NULL;
    ULONG Length = 0;
    ULONG Index;
    NTSTATUS Status;

    Status = ZwQuerySystemInformation(SystemModuleInformation, NULL, 0, &Length);
    if (Status != STATUS_INFO_LENGTH_MISMATCH || Length == 0)
        return NULL;

    Modules = ExAllocatePoolWithTag(PagedPool, Length, 'iWkD');
    if (Modules == NULL)
        return NULL;

    Status = ZwQuerySystemInformation(SystemModuleInformation, Modules, Length, &Length);
    for (Index = 0; NT_SUCCESS(Status) && Index < Modules->NumberOfModules; Index++)
    {
        PRTL_PROCESS_MODULE_INFORMATION Module = &Modules->Modules[Index];

        if (_stricmp((PCSTR)Module->FullPathName + Module->OffsetToFileName, "dxgkrnl.sys") == 0)
        {
            Base = Module->ImageBase;
            break;
        }
    }

    ExFreePoolWithTag(Modules, 'iWkD');
    return Base;
}

START_TEST(DxgkWin32kImports)
{
    PVOID Base;
    ULONG Group, Index;

    Base = FindGraphicsKernel();
    ok(Base != NULL, "the graphics kernel is not loaded\n");
    if (Base == NULL)
        return;

    for (Group = 0; Group < RTL_NUMBER_OF(Groups); Group++)
    {
        for (Index = 0; Index < Groups[Group].Count; Index++)
        {
            ok(RtlFindExportedRoutineByName(Base, Groups[Group].Names[Index]) != NULL,
               "%s from %s is not exported\n", Groups[Group].Names[Index], Groups[Group].Module);
        }
    }
}
