/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the DXCore ordinal export table
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winuser.h>

static const struct
{
    WORD Ordinal;
    PCSTR Target;
    BOOL Own;
} Exports[] =
{
    {1, NULL, TRUE},
    {2, "NtGdiDdDDICreateAllocation", FALSE},
    {3, "NtGdiDdDDIQueryResourceInfo", FALSE},
    {4, "NtGdiDdDDIQueryResourceInfoFromNtHandle", FALSE},
    {5, "NtGdiDdDDIShareObjects", FALSE},
    {6, "NtGdiDdDDIOpenNtHandleFromName", FALSE},
    {7, "NtGdiDdDDIOpenResourceFromNtHandle", FALSE},
    {8, "NtGdiDdDDIOpenSyncObjectFromNtHandle", FALSE},
    {9, NULL, TRUE},
    {10, "NtGdiDdDDIOpenResource", FALSE},
    {11, "NtGdiDdDDIDestroyAllocation", FALSE},
    {12, "NtGdiDdDDISetAllocationPriority", FALSE},
    {13, "NtGdiDdDDIQueryAllocationResidency", FALSE},
    {14, "NtGdiDdDDICreateDevice", FALSE},
    {15, "NtGdiDdDDIDestroyDevice", FALSE},
    {16, "NtGdiDdDDICreateContext", FALSE},
    {17, "NtGdiDdDDIDestroyContext", FALSE},
    {18, NULL, TRUE},
    {19, "NtGdiDdDDICreateSynchronizationObject", FALSE},
    {20, "NtGdiDdDDIOpenSynchronizationObject", FALSE},
    {21, "NtGdiDdDDIDestroySynchronizationObject", FALSE},
    {22, NULL, TRUE},
    {23, "NtGdiDdDDIWaitForSynchronizationObject", FALSE},
    {24, NULL, TRUE},
    {25, "NtGdiDdDDISignalSynchronizationObject", FALSE},
    {26, "NtGdiDdDDILock", FALSE},
    {27, "NtGdiDdDDIUnlock", FALSE},
    {28, "NtGdiDdDDIGetDisplayModeList", FALSE},
    {29, "NtGdiDdDDISetDisplayMode", FALSE},
    {30, "NtGdiDdDDIGetMultisampleMethodList", FALSE},
    {31, "NtGdiDdDDIPresent", FALSE},
    {32, "NtGdiDdDDIRender", FALSE},
    {33, "NtGdiDdDDIGetRuntimeData", FALSE},
    {34, "NtGdiDdDDIQueryAdapterInfo", FALSE},
    {35, "NtGdiDdDDIOpenAdapterFromDeviceName", FALSE},
    {36, "NtGdiDdDDICloseAdapter", FALSE},
    {37, "NtGdiDdDDIGetSharedPrimaryHandle", FALSE},
    {38, "NtGdiDdDDIEscape", FALSE},
    {39, "NtGdiDdDDIQueryStatistics", FALSE},
    {40, NULL, TRUE},
    {41, "NtGdiDdDDIGetPresentHistory", FALSE},
    {42, "NtGdiDdDDIGetPresentQueueEvent", FALSE},
    {43, "NtGdiDdDDICreateOverlay", FALSE},
    {44, "NtGdiDdDDIUpdateOverlay", FALSE},
    {45, "NtGdiDdDDIFlipOverlay", FALSE},
    {46, "NtGdiDdDDIDestroyOverlay", FALSE},
    {47, "NtGdiDdDDIWaitForVerticalBlankEvent", FALSE},
    {48, "NtGdiDdDDISetGammaRamp", FALSE},
    {49, "NtGdiDdDDIGetDeviceState", FALSE},
    {50, "NtGdiDdDDIGetContextInProcessSchedulingPriority", FALSE},
    {51, "NtGdiDdDDISetContextSchedulingPriority", FALSE},
    {52, "NtGdiDdDDIGetContextSchedulingPriority", FALSE},
    {53, "NtGdiDdDDISetProcessSchedulingPriorityClass", FALSE},
    {54, "NtGdiDdDDIGetProcessSchedulingPriorityClass", FALSE},
    {55, "NtGdiDdDDIReleaseProcessVidPnSourceOwners", FALSE},
    {56, "NtGdiDdDDIGetScanLine", FALSE},
    {57, "NtGdiDdDDISetQueuedLimit", FALSE},
    {58, "NtGdiDdDDIPollDisplayChildren", FALSE},
    {59, "NtGdiDdDDIInvalidateActiveVidPn", FALSE},
    {60, "NtGdiDdDDICheckOcclusion", FALSE},
    {61, "NtGdiDdDDIWaitForIdle", FALSE},
    {62, "NtGdiDdDDICheckMonitorPowerState", FALSE},
    {63, "NtGdiDdDDICheckExclusiveOwnership", FALSE},
    {64, "NtGdiDdDDICheckVidPnExclusiveOwnership", FALSE},
    {65, NULL, TRUE},
    {66, "NtGdiDdDDISharedPrimaryLockNotification", FALSE},
    {67, "NtGdiDdDDISharedPrimaryUnLockNotification", FALSE},
    {68, "NtGdiDdDDICreateKeyedMutex", FALSE},
    {69, "NtGdiDdDDICreateKeyedMutex2", FALSE},
    {70, "NtGdiDdDDIOpenKeyedMutex", FALSE},
    {71, "NtGdiDdDDIOpenKeyedMutex2", FALSE},
    {72, "NtGdiDdDDIDestroyKeyedMutex", FALSE},
    {73, "NtGdiDdDDIAcquireKeyedMutex", FALSE},
    {74, "NtGdiDdDDIAcquireKeyedMutex2", FALSE},
    {75, "NtGdiDdDDIReleaseKeyedMutex", FALSE},
    {76, "NtGdiDdDDIReleaseKeyedMutex2", FALSE},
    {77, "NtGdiDdDDIConfigureSharedResource", FALSE},
    {78, "NtGdiDdDDIGetOverlayState", FALSE},
    {79, "NtGdiDdDDICheckSharedResourceAccess", FALSE},
    {80, "NtGdiDdDDIOfferAllocations", FALSE},
    {81, "NtGdiDdDDIReclaimAllocations", FALSE},
    {82, "NtGdiDdDDICreateOutputDupl", FALSE},
    {83, "NtGdiDdDDIDestroyOutputDupl", FALSE},
    {84, "NtGdiDdDDIOutputDuplGetFrameInfo", FALSE},
    {85, "NtGdiDdDDIOutputDuplGetMetaData", FALSE},
    {86, "NtGdiDdDDIOutputDuplGetPointerShapeData", FALSE},
    {87, "NtGdiDdDDIOutputDuplReleaseFrame", FALSE},
    {88, "NtGdiDdDDIOutputDuplPresent", FALSE},
    {89, "NtGdiDdDDIGetSharedResourceAdapterLuid", FALSE},
    {90, "NtGdiDdDDISetStereoEnabled", FALSE},
    {91, "NtGdiDdDDIGetCachedHybridQueryValue", FALSE},
    {92, "NtGdiDdDDICacheHybridQueryValue", FALSE},
    {93, "NtGdiDdDDINetDispGetNextChunkInfo", FALSE},
    {94, "NtGdiDdDDINetDispQueryMiracastDisplayDeviceSupport", FALSE},
    {95, NULL, TRUE},
    {96, NULL, TRUE},
    {97, "NtGdiDdDDINetDispStartMiracastDisplayDevice", FALSE},
    {98, "NtGdiDdDDINetDispStopMiracastDisplayDevice", FALSE},
    {99, "NtGdiDdDDINetDispQueryMiracastDisplayDeviceStatus", FALSE},
    {100, "NtGdiDdDDIDestroyAllocation2", FALSE},
    {101, "NtGdiDdDDIMakeResident", FALSE},
    {102, "NtGdiDdDDIEvict", FALSE},
    {103, "NtGdiDdDDIUpdateAllocationProperty", FALSE},
    {104, "NtGdiDdDDIWaitForSynchronizationObjectFromCpu", FALSE},
    {105, "NtGdiDdDDISignalSynchronizationObjectFromCpu", FALSE},
    {106, "NtGdiDdDDIWaitForSynchronizationObjectFromGpu", FALSE},
    {107, "NtGdiDdDDISignalSynchronizationObjectFromGpu", FALSE},
    {108, "NtGdiDdDDISignalSynchronizationObjectFromGpu2", FALSE},
    {109, "NtGdiDdDDICreatePagingQueue", FALSE},
    {110, "NtGdiDdDDIDestroyPagingQueue", FALSE},
    {111, "NtGdiDdDDILock2", FALSE},
    {112, "NtGdiDdDDIUnlock2", FALSE},
    {113, "NtGdiDdDDIInvalidateCache", FALSE},
    {114, "NtGdiDdDDIMapGpuVirtualAddress", FALSE},
    {115, "NtGdiDdDDIReserveGpuVirtualAddress", FALSE},
    {116, "NtGdiDdDDIFreeGpuVirtualAddress", FALSE},
    {117, "NtGdiDdDDIUpdateGpuVirtualAddress", FALSE},
    {118, "NtGdiDdDDIGetResourcePresentPrivateDriverData", FALSE},
    {119, "NtGdiDdDDICreateContextVirtual", FALSE},
    {120, "NtGdiDdDDISubmitCommand", FALSE},
    {121, "NtGdiDdDDIReclaimAllocations2", FALSE},
    {122, "NtGdiDdDDIQueryVidPnExclusiveOwnership", FALSE},
    {123, "NtGdiDdDDIAdjustFullscreenGamma", FALSE},
    {124, "NtGdiDdDDIOpenAdapterFromLuid", FALSE},
    {125, "NtGdiDdDDISetVidPnSourceHwProtection", FALSE},
    {126, "NtGdiDdDDIMarkDeviceAsError", FALSE},
    {127, "NtGdiDdDDIFlushHeapTransitions", FALSE},
    {128, "NtGdiDdDDISetHwProtectionTeardownRecovery", FALSE},
    {129, "NtGdiDdDDIOpenSyncObjectFromNtHandle2", FALSE},
    {130, "NtGdiDdDDIOpenSyncObjectNtHandleFromName", FALSE},
    {131, "NtGdiDdDDIQueryVideoMemoryInfo", FALSE},
    {132, "NtGdiDdDDIChangeVideoMemoryReservation", FALSE},
    {133, NULL, TRUE},
    {134, NULL, TRUE},
    {135, NULL, TRUE},
    {136, NULL, TRUE},
    {137, "NtGdiDdDDICheckMultiPlaneOverlaySupport", FALSE},
    {138, "NtGdiDdDDIPresentMultiPlaneOverlay", FALSE},
    {139, "NtGdiDdDDICheckMultiPlaneOverlaySupport2", FALSE},
    {140, "NtGdiDdDDIPresentMultiPlaneOverlay2", FALSE},
    {141, "NtGdiDdDDISetStablePowerState", FALSE},
    {142, "NtGdiDdDDIQueryClockCalibration", FALSE},
    {143, "NtGdiDdDDIEnumAdapters", FALSE},
    {144, "NtGdiDdDDIEnumAdapters2", FALSE},
    {145, "NtGdiDdDDIQueryProcessOfferInfo", FALSE},
    {146, "NtGdiDdDDITrimProcessCommitment", FALSE},
    {147, "NtGdiDdDDICheckMultiPlaneOverlaySupport3", FALSE},
    {148, "NtGdiDdDDIPresentMultiPlaneOverlay3", FALSE},
    {149, "NtGdiDdDDICreateSwapChain", FALSE},
    {150, "NtGdiDdDDIOpenSwapChain", FALSE},
    {151, "NtGdiDdDDIAcquireSwapChain", FALSE},
    {152, "NtGdiDdDDIReleaseSwapChain", FALSE},
    {153, "NtGdiDdDDIGetSetSwapChainMetadata", FALSE},
    {154, "NtGdiDdDDIAbandonSwapChain", FALSE},
    {155, "NtGdiDdDDISetDodIndirectSwapchain", FALSE},
    {156, "NtGdiDdDDISetFSEBlock", FALSE},
    {157, "NtGdiDdDDIQueryFSEBlock", FALSE},
    {158, "NtGdiDdDDICreateHwContext", FALSE},
    {159, "NtGdiDdDDIDestroyHwContext", FALSE},
    {160, "NtGdiDdDDICreateHwQueue", FALSE},
    {161, "NtGdiDdDDIDestroyHwQueue", FALSE},
    {162, "NtGdiDdDDISubmitCommandToHwQueue", FALSE},
    {163, "NtGdiDdDDISubmitWaitForSyncObjectsToHwQueue", FALSE},
    {164, "NtGdiDdDDISubmitSignalSyncObjectsToHwQueue", FALSE},
    {165, NULL, TRUE},
    {166, "NtGdiDdDDIWaitForVerticalBlankEvent2", FALSE},
    {167, "NtGdiDdDDISetSyncRefreshCountWaitTarget", FALSE},
    {168, "NtGdiDdDDIGetDWMVerticalBlankEvent", FALSE},
    {169, "NtGdiDdDDIGetAllocationPriority", FALSE},
    {170, "NtGdiDdDDIGetMultiPlaneOverlayCaps", FALSE},
    {171, "NtGdiDdDDIGetPostCompositionCaps", FALSE},
    {172, "NtGdiDdDDISetYieldPercentage", FALSE},
    {173, "NtGdiDdDDISetProcessSchedulingPriorityBand", FALSE},
    {174, "NtGdiDdDDISetMemoryBudgetTarget", FALSE},
    {175, "NtGdiDdDDIGetYieldPercentage", FALSE},
    {176, "NtGdiDdDDIGetProcessSchedulingPriorityBand", FALSE},
    {177, "NtGdiDdDDIGetMemoryBudgetTarget", FALSE},
    {178, "NtGdiDdDDIDDisplayEnum", FALSE},
    {179, "NtGdiDdDDIDispMgrCreate", FALSE},
    {180, "NtGdiDdDDIDispMgrTargetOperation", FALSE},
    {181, "NtGdiDdDDIDispMgrSourceOperation", FALSE},
    {182, "NtGdiDdDDISetVidPnSourceOwner", FALSE},
    {183, "NtGdiDdDDISetMonitorColorSpaceTransform", FALSE},
    {184, "NtGdiDdDDICreateProtectedSession", FALSE},
    {185, "NtGdiDdDDIDestroyProtectedSession", FALSE},
    {186, "NtGdiDdDDIQueryProtectedSessionStatus", FALSE},
    {187, "NtGdiDdDDIQueryProtectedSessionInfoFromNtHandle", FALSE},
    {188, "NtGdiDdDDIOpenProtectedSessionFromNtHandle", FALSE},
    {189, "NtGdiDdDDICreateBundleObject", FALSE},
    {190, "NtGdiDdDDIExtractBundleObject", FALSE},
    {191, "NtGdiDdDDISetProcessDeviceRemovalSupport", FALSE},
    {192, "NtGdiDdDDIGetProcessDeviceRemovalSupport", FALSE},
    {193, "NtGdiDdDDIPresentRedirected", FALSE},
    {194, "NtGdiDdDDIAddSurfaceToSwapChain", FALSE},
    {195, "NtGdiDdDDIRemoveSurfaceFromSwapChain", FALSE},
    {196, "NtGdiDdDDIUnOrderedPresentSwapChain", FALSE},
    {197, "NtGdiDdDDIOpenKeyedMutexFromNtHandle", FALSE},
    {198, "NtDxgkRegisterVailProcess", FALSE},
    {199, "NtDxgkVailConnect", FALSE},
    {200, "NtDxgkVailDisconnect", FALSE},
    {201, "NtDxgkVailPromoteCompositionSurface", FALSE},
    {202, "NtDxgkSubmitPresentBltToHwQueue", FALSE},
    {203, "NtDxgkGetProcessList", FALSE},
    {204, "NtGdiDdDDIOpenBundleObjectNtHandleFromName", FALSE},
    {205, "NtGdiDdDDISetContextInProcessSchedulingPriority", FALSE},
    {206, "NtDxgkSubmitPresentToHwQueue", FALSE},
    {207, "NtDxgkCreateTrackedWorkload", FALSE},
    {208, "NtDxgkDestroyTrackedWorkload", FALSE},
    {209, "NtDxgkGetAvailableTrackedWorkloadIndex", FALSE},
    {210, "NtDxgkUpdateTrackedWorkload", FALSE},
    {211, NULL, TRUE},
    {212, "NtDxgkGetTrackedWorkloadStatistics", FALSE},
    {213, "NtDxgkResetTrackedWorkloadStatistics", FALSE},
    {214, "NtDxgkOutputDuplPresentToHwQueue", FALSE},
    {215, "NtDxgkDispMgrOperation", FALSE},
    {216, "NtDxgkDuplicateHandle", FALSE},
    {217, "NtDxgkEnumAdapters3", FALSE},
    {218, NULL, TRUE},
    {219, NULL, FALSE},
    {220, "NtDxgkPinResources", FALSE},
    {221, "NtDxgkUnpinResources", FALSE},
    {222, "NtDxgkDisplayPortOperation", FALSE},
    {223, "NtDxgkSetProperties", FALSE},
    {224, "NtDxgkGetProperties", FALSE},
    {225, "NtGdiDdDDIGetSwapChainSurfacePhysicalAddress", FALSE},
    {226, "NtDxgkCheckSinglePlaneForMultiPlaneOverlaySupport", FALSE},
    {227, "NtDxgkCancelPresents", FALSE},
    {228, "NtDxgkEnumProcesses", FALSE},
    {229, "NtDxgkCreateNativeFence", FALSE},
    {230, "NtDxgkOpenNativeFenceFromNtHandle", FALSE},
    {231, "NtDxgkCreateDoorbell", FALSE},
    {232, "NtDxgkConnectDoorbell", FALSE},
    {233, "NtDxgkDestroyDoorbell", FALSE},
    {234, "NtDxgkNotifyWorkSubmission", FALSE},
    {235, NULL, FALSE},
    {236, NULL, FALSE},
    {237, NULL, FALSE},
    {238, NULL, FALSE},
    {239, NULL, FALSE},
    {240, NULL, FALSE},
    {241, NULL, FALSE},
    {242, NULL, FALSE},
    {243, NULL, FALSE},
    {244, NULL, FALSE},
    {245, NULL, FALSE},
    {246, NULL, FALSE},
    {247, NULL, FALSE},
    {248, NULL, FALSE},
    {249, NULL, FALSE},
    {250, NULL, FALSE},
};

static BOOL OwnEntryMissing(WORD Ordinal)
{
    return Ordinal == 95 || Ordinal == 96 || Ordinal == 135 || Ordinal == 136 || Ordinal == 218;
}

START_TEST(Exports)
{
    HMODULE DXCore = GetModuleHandleW(L"dxcore.dll");
    HMODULE Win32u = LoadLibraryW(L"win32u.dll");
    FARPROC ByName;
    UINT i;

    ok(DXCore != NULL, "dxcore.dll is not loaded\n");
    ok(Win32u != NULL, "win32u.dll cannot be loaded: %lu\n", GetLastError());
    if (!DXCore || !Win32u)
        return;

    for (i = 0; i < ARRAYSIZE(Exports); i++)
    {
        FARPROC Entry = GetProcAddress(DXCore, MAKEINTRESOURCEA(Exports[i].Ordinal));

        if (Exports[i].Target)
        {
            FARPROC Expected = GetProcAddress(Win32u, Exports[i].Target);

            if (!Expected)
            {
                skip("ordinal %u: win32u has no %s\n", Exports[i].Ordinal, Exports[i].Target);
                continue;
            }
            ok(Entry == Expected, "ordinal %u: %p, expected win32u!%s %p\n",
               Exports[i].Ordinal, Entry, Exports[i].Target, Expected);
        }
        else if (Exports[i].Own)
        {
            HMODULE Owner = NULL;

            if (Entry)
                GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   (LPCWSTR)Entry, &Owner);
            todo_ros_if(OwnEntryMissing(Exports[i].Ordinal))
            ok(Entry != NULL && Owner == DXCore, "ordinal %u: %p in module %p, expected dxcore.dll %p\n",
               Exports[i].Ordinal, Entry, Owner, DXCore);
        }
        else
        {
            ok(Entry == NULL, "ordinal %u: %p, expected no export\n", Exports[i].Ordinal, Entry);
        }
    }

    ByName = GetProcAddress(DXCore, "DXCoreCreateAdapterFactory");
    ok(ByName != NULL && ByName == GetProcAddress(DXCore, MAKEINTRESOURCEA(211)),
       "DXCoreCreateAdapterFactory %p is not ordinal 211\n", ByName);
    ok(GetProcAddress(DXCore, "D3DKMTCreateAllocation") == NULL, "D3DKMTCreateAllocation is exported by name\n");
    ok(GetProcAddress(DXCore, "D3DKMTCreateAllocation2") == NULL, "D3DKMTCreateAllocation2 is exported by name\n");
    ok(GetProcAddress(DXCore, "DXCoreCreateInternalFactory") == NULL, "DXCoreCreateInternalFactory is exported\n");
    FreeLibrary(Win32u);
}
