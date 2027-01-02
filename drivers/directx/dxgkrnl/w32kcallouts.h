/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The callouts the graphics kernel hands the window manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The adapter behind a display device; the graphics kernel fills the three outputs */
typedef struct _DXGKP_WIN32K_OPEN_ADAPTER
{
    PDEVICE_OBJECT DisplayDevice;
    D3DKMT_HANDLE hAdapter;
    LUID AdapterLuid;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    /* FIXME: the members after the outputs are unmeasured; they are left as the caller gave them */
    UCHAR Reserved[0x28];
} DXGKP_WIN32K_OPEN_ADAPTER, *PDXGKP_WIN32K_OPEN_ADAPTER;

C_ASSERT(FIELD_OFFSET(DXGKP_WIN32K_OPEN_ADAPTER, hAdapter) == 0x08 || sizeof(PVOID) != 8);
C_ASSERT(FIELD_OFFSET(DXGKP_WIN32K_OPEN_ADAPTER, AdapterLuid) == 0x0C || sizeof(PVOID) != 8);
C_ASSERT(FIELD_OFFSET(DXGKP_WIN32K_OPEN_ADAPTER, VidPnSourceId) == 0x14 || sizeof(PVOID) != 8);
C_ASSERT(sizeof(DXGKP_WIN32K_OPEN_ADAPTER) == 0x40 || sizeof(PVOID) != 8);

#define DXGKP_PATHS_MODALITY_HEADER_SIZE 0x38
#define DXGKP_PATH_MODALITY_SIZE 0x128
#define DXGKP_PATHS_MODALITY_QUERY_PERSISTED 0x01000000
#define DXGKP_PATHS_MODALITY_SIZE(Count) (DXGKP_PATHS_MODALITY_HEADER_SIZE + (Count) * DXGKP_PATH_MODALITY_SIZE)

/* A path set the window manager allocates: a header, then Capacity path records */
typedef struct _DXGKP_PATHS_MODALITY
{
    ULONG Reserved;
    UCHAR SetId[16];
    USHORT Count;
    USHORT Capacity;
    /* FIXME: the rest of the header and the path records are unmeasured */
    UCHAR Unmeasured[DXGKP_PATHS_MODALITY_HEADER_SIZE - 0x18];
} DXGKP_PATHS_MODALITY, *PDXGKP_PATHS_MODALITY;

C_ASSERT(FIELD_OFFSET(DXGKP_PATHS_MODALITY, Count) == 0x14);
C_ASSERT(FIELD_OFFSET(DXGKP_PATHS_MODALITY, Capacity) == 0x16);
C_ASSERT(sizeof(DXGKP_PATHS_MODALITY) == DXGKP_PATHS_MODALITY_HEADER_SIZE);

struct _DXGK_DIAG_HEADER;
struct _D3DKMT_PROCESS_STATUS_INTERNAL;
struct _PORT_MESSAGE;
struct _ALPC_MESSAGE_ATTRIBUTES;
struct D3DKMT_HASH;
struct DISPLAYCONFIG_PATH_INFO_INTERNAL;

VOID __cdecl DxgkpHandOverNotifyProcessFreezeCallout(_In_ PEPROCESS Process);
VOID __cdecl DxgkpHandOverNotifyProcessThawCallout(_In_ PEPROCESS Process);
LONG __cdecl DxgkpHandOverOpenAdapter(_Inout_ PDXGKP_WIN32K_OPEN_ADAPTER Open);
LONG __cdecl DxgkpHandOverEnumAdapters2Impl(_Inout_ D3DKMT_ENUMADAPTERS2 *Enum,
                                           _In_ KPROCESSOR_MODE BufferMode,
                                           _In_ UCHAR Unmeasured,
                                           _In_ KWAIT_REASON WaitReason);
LONG __cdecl DxgkpHandOverCloseAdapterImpl(_In_ CONST D3DKMT_CLOSEADAPTER *Close, _In_ KPROCESSOR_MODE Mode);
LONG __cdecl DxgkpHandOverDestroyDevice(_In_ CONST D3DKMT_DESTROYDEVICE *Destroy);
LONG __cdecl DxgkpHandOverEscape(_In_ CONST D3DKMT_ESCAPE *Escape);
LONG __cdecl DxgkpHandOverCleanupPresentHistoryInternal(VOID);
LONG __cdecl DxgkpHandOverReleaseProcessVidPnSourceOwners(VOID);
LONG __cdecl DxgkpHandOverPollDisplayChildrenInternal(_In_ CONST D3DKMT_POLLDISPLAYCHILDREN *Poll);
LONG __cdecl DxgkpHandOverFlushPresentHistory(VOID);
LONG __cdecl DxgkpHandOverGetPathsModality(_In_ ULONG Flags,
                                          _Inout_ PDXGKP_PATHS_MODALITY Paths,
                                          _Inout_opt_ PVOID Context,
                                          _In_ ULONG_PTR Argument4,
                                          _In_ ULONG_PTR Argument5);
LONG __cdecl DxgkpHandOverFunctionalizePathsModality(_In_ ULONG Flags,
                                                    _Inout_ PDXGKP_PATHS_MODALITY Paths,
                                                    _In_opt_ PVOID Context,
                                                    _In_opt_ PVOID Result);
LONG __cdecl DxgkpHandOverApplyPathsModality(_In_ ULONG Flags,
                                            _In_ PDXGKP_PATHS_MODALITY Paths,
                                            _In_opt_ PVOID Context,
                                            _In_ ULONG_PTR Argument4,
                                            _In_ ULONG_PTR Argument5,
                                            _In_ ULONG_PTR Argument6,
                                            _In_ ULONG_PTR Argument7,
                                            _In_opt_ PVOID Argument8,
                                            _In_ ULONG_PTR Argument9);
LONG __cdecl DxgkpHandOverFinalizePathsModality(_In_ PDXGKP_PATHS_MODALITY Paths,
                                               _In_opt_ PVOID Context,
                                               _In_opt_ PVOID Result);
LONG __cdecl DxgkpHandOverPersistPathsModality(_In_ ULONG Flags,
                                              _In_ PDXGKP_PATHS_MODALITY Paths,
                                              _In_opt_ PVOID Context,
                                              _In_ ULONG_PTR Argument4);
ULONG __cdecl DxgkpHandOverFreePathsModality(_In_opt_ PDXGKP_PATHS_MODALITY Paths);
LONG __cdecl DxgkpHandOverAugmentCdsj(VOID);
LONG __cdecl DxgkpHandOverGetPresentHistoryReadyEvent(VOID);
LONG __cdecl DxgkpHandOverGetDisplayConfigBufferSizes(VOID);
LONG __cdecl DxgkpHandOverQueryDisplayConfig(VOID);
LONG __cdecl DxgkpHandOverHandleForceProjectionMonitor(VOID);
LONG __cdecl DxgkpHandOverUpdateCddDevmodeExtraData(VOID);
LONG __cdecl DxgkpHandOverProcessDisplayCalloutBatch(VOID);
LONG __cdecl DxgkpHandOverDisplayConfigDeviceInfo(VOID);
LONG __cdecl DxgkpHandOverGetAdapterDeviceDesc(VOID);
LONG __cdecl DxgkpHandOverGetMonitorInternalInfo(VOID);
LONG __cdecl DxgkpHandOverBeginTopologyTransition(VOID);
LONG __cdecl DxgkpHandOverCompleteTopologyTransition(VOID);
BOOLEAN __cdecl DxgkpHandOverNeedToEnableCddPrimary(VOID);
LONG __cdecl DxgkpHandOverInvalidateMonitorConnections(VOID);
LONG __cdecl DxgkpHandOverWriteDiagEntry(_In_ struct _DXGK_DIAG_HEADER *Entry, _In_ ULONG64 Size);
LONG __cdecl DxgkpHandOverGetAdapterDefaultScaling(VOID);
LONG __cdecl DxgkpHandOverConvertDisplayConfigCScalingToDdiScaling(VOID);
BOOLEAN __cdecl DxgkpHandOverGetGlobalRawmodeFlag(VOID);
LONG __cdecl DxgkpHandOverSetGlobalRawmodeFlag(_In_ BOOLEAN Rawmode);
LONG __cdecl DxgkpHandOverQueryModeListCacheLuid(VOID);
LONG __cdecl DxgkpHandOverSessionConnected(VOID);
LONG __cdecl DxgkpHandOverPreSessionDisconnected(VOID);
LONG __cdecl DxgkpHandOverSessionDisconnected(VOID);
LONG __cdecl DxgkpHandOverSessionReconnected(VOID);
LONG __cdecl DxgkpHandOverGetAdapter(VOID);
LONG __cdecl DxgkpHandOverReleaseAdapter(VOID);
LONG __cdecl DxgkpHandOverDesktopSwitch(VOID);
LONG __cdecl DxgkpHandOverStatusChangeNotify(VOID);
LONG __cdecl DxgkpHandOverEnableUnorderedWaitsForDevice(VOID);
LONG __cdecl DxgkpHandOverCddVerifyCddDevMode(VOID);
BOOLEAN __cdecl DxgkpHandOverIsVidPnSourceOwnerDwm(VOID);
BOOLEAN __cdecl DxgkpHandOverIsVidPnSourceOwnerExclusive(VOID);
LONG __cdecl DxgkpHandOverGetMonitorDeviceObject(_In_ CONST LUID *AdapterLuid,
                                                _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
                                                _Outptr_ PFILE_OBJECT *FileObject,
                                                _Outptr_ PDEVICE_OBJECT *DeviceObject);
LONG __cdecl DxgkpHandOverRegisterDwmProcess(VOID);
LONG __cdecl DxgkpHandOverGetSharedResourceAdapterLuid(_Inout_ D3DKMT_GETSHAREDRESOURCEADAPTERLUID *Query);
POBJECT_TYPE __cdecl DxgkpHandOverGetSharedAllocationObjectType(VOID);
POBJECT_TYPE __cdecl DxgkpHandOverGetSharedSyncObjectType(VOID);
POBJECT_TYPE __cdecl DxgkpHandOverGetDisplayManagerObjectType(VOID);
LONG __cdecl DxgkpHandOverGetProcessInterferenceCount(VOID);
LONG __cdecl DxgkpHandOverGetGpuUsageStatistics(VOID);
LONG __cdecl DxgkpHandOverUpdateGdiInfo(VOID);
LONG __cdecl DxgkpHandOverSetPresenterViewMode(VOID);
LONG __cdecl DxgkpHandOverGetPresenterViewMode(VOID);
VOID __cdecl DxgkpHandOverSetProcessStatus(_In_ struct _D3DKMT_PROCESS_STATUS_INTERNAL *Status);
LONG __cdecl DxgkpHandOverConvertLegacyQDCAdapterAndIdToActual(VOID);
LONG __cdecl DxgkpHandOverDisplayOnOff(VOID);
BOOLEAN __cdecl DxgkpHandOverIsVirtualizationDisabledForTarget(VOID);
BOOLEAN __cdecl DxgkpHandOverIsSourceInHardwareClone(VOID);
LONG __cdecl DxgkpHandOverProcessLockScreen(VOID);
LONG __cdecl DxgkpHandOverCopyPathsModality(VOID);
LONG __cdecl DxgkpHandOverApplyCdsjToPathsModality(VOID);
LONG __cdecl DxgkpHandOverUpdateDpiInfoForNewOverride(VOID);
LONG __cdecl DxgkpHandOverInitializeDpi(VOID);
LONG __cdecl DxgkpHandOverGetDpiOverrideForSource(VOID);
LONG __cdecl DxgkpHandOverGetLegacyDpiInfo(VOID);
LONG __cdecl DxgkpHandOverWin32kSetPointerPosition(VOID);
LONG __cdecl DxgkpHandOverWin32kSetPointerShape(VOID);
BOOLEAN __cdecl DxgkpHandOverGetUseHWGPUInRemoteSession(VOID);
LONG __cdecl DxgkpHandOverChangeD3RequestsState(VOID);
LONG __cdecl DxgkpHandOverGetMonitorEdid(VOID);
LONG __cdecl DxgkpHandOverConvertPathsModalityToDisplayConfig(VOID);
LONG __cdecl DxgkpHandOverConvertDisplayConfigToDevMode(VOID);
LONG __cdecl DxgkpHandOverDDisplayEnumInternal(VOID);
LONG __cdecl DxgkpHandOverGetMonitorDisplayId(VOID);
LONG __cdecl DxgkpHandOverEnumerateModesForPathsModality(VOID);
LONG __cdecl DxgkpHandOverCreateLiveDumpWithWdLogs(_In_ ULONG BugCheckCode,
                                                  _In_ ULONG_PTR Parameter1,
                                                  _In_ ULONG_PTR Parameter2,
                                                  _In_ ULONG_PTR Parameter3,
                                                  _In_ ULONG_PTR Parameter4,
                                                  _In_ ULONG Flags);
LONG __cdecl DxgkpHandOverDispMgrReferenceObjectByHandle(VOID);
BOOLEAN __cdecl DxgkpHandOverDispMgrIsTargetOwned(VOID);
LONG __cdecl DxgkpHandOverCheckDisplayState(VOID);
LONG __cdecl DxgkpHandOverSetKernelDisplayPolicy(_In_ ULONG Policy, _In_ LONG Enable);
LONG __cdecl DxgkpHandOverSendDisplayBrokerMessage(_In_ ULONG Flags,
                                                  _In_ struct _PORT_MESSAGE *Message,
                                                  _In_opt_ struct _ALPC_MESSAGE_ATTRIBUTES *SendAttributes,
                                                  _Out_opt_ struct _PORT_MESSAGE *Reply,
                                                  _Inout_opt_ PULONG64 ReplyLength,
                                                  _Out_opt_ struct _ALPC_MESSAGE_ATTRIBUTES *ReplyAttributes,
                                                  _In_opt_ PLARGE_INTEGER Timeout);
LONG __cdecl DxgkpHandOverGetWddmRemoteSessionGdiViewRange(VOID);
LONG __cdecl DxgkpHandOverGetVirtualRefreshRateInfo(VOID);
LONG __cdecl DxgkpHandOverGetMonitorHash(_In_ LUID AdapterLuid,
                                        _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
                                        _Inout_ PULONG HashSize,
                                        _Out_opt_ struct D3DKMT_HASH *Hash);
LONG __cdecl DxgkpHandOverLogAndUpdateQDCCacheForDatabaseQuery(_In_ ULONG Flags,
                                                              _In_ LONG Status,
                                                              _In_ ULONG Argument3,
                                                              _In_ ULONG Argument4,
                                                              _In_ ULONG PathCount,
                                                              _In_opt_ struct DISPLAYCONFIG_PATH_INFO_INTERNAL *Paths,
                                                              _In_ ULONG Topology,
                                                              _In_ ULONG64 Argument8);
LONG __cdecl DxgkpHandOverQueryDatabaseFromQDCCache(_In_ ULONG Flags,
                                                   _Inout_ PULONG PathCount,
                                                   _Out_opt_ struct DISPLAYCONFIG_PATH_INFO_INTERNAL *Paths,
                                                   _Out_opt_ PULONG Topology,
                                                   _Out_opt_ PULONG Argument5);
