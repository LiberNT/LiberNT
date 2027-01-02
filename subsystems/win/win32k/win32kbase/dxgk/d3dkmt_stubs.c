/*
 * PROJECT:     LiberNT Display Driver Model - Win32k/dxgkrnl Bridge
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3DKMT kernel-mode entry points (IOCTL bridge to dxgkrnl)
 * COPYRIGHT:   Copyright 2025 LiberNT Contributors
 *
 * OVERVIEW
 * --------
 * This file provides the win32k-side D3DKMT* functions that marshal
 * parameters into METHOD_BUFFERED IOCTLs and send them to dxgkrnl via
 * WddmBridgeSendIoctl.
 *
 * The call chain is:
 *
 *   User-mode D3D/DXGI runtime
 *       |  NtGdiDdDDI* syscall
 *       v
 *   ntgdi_dxg.c                  (dispatch via callback table)
 *       |  D3DKMT* call (this file)
 *       v
 *   WddmBridgeSendIoctl  ->  \Device\DxgKrnl  (dxgkrnl.sys)
 */

#include <ntifs.h>
#include <ndk/obtypes.h>
#include <ndk/setypes.h>
#include <ndk/sefuncs.h>
#include <windef.h>
#include <pseh/pseh2.h>
#include <ntstrsafe.h>
#include "wddm_bridge.h"
#include <d3dkmthk.h>
#include <libernt/rddm/rxgkinterface.h>
#include <libernt/rddm/rxgkioctl.h>
#include <libernt/rddm/rxgktarget.h>
#include <libernt/ntdcomp.h>

struct _D3DKMT_ISFEATUREENABLED;
struct _D3DKMT_QUERYFSEBLOCK;
struct _D3DKMT_SETFSEBLOCK;

#define NDEBUG
#include <debug.h>

extern const NTKERNELAPI PVOID MmHighestUserAddress;

C_ASSERT(sizeof(RXGK_CREATECONTEXTVIRTUAL_PACKET) == RXGK_CREATECONTEXTVIRTUAL_PACKET_V1_SIZE);
C_ASSERT(sizeof(RXGK_SHAREOBJECTS_PACKET) == RXGK_SHAREOBJECTS_PACKET_V3_SIZE);
C_ASSERT(sizeof(RXGK_RESOLVESHAREDRESOURCENTHANDLE_PACKET) == RXGK_RESOLVESHAREDRESOURCENTHANDLE_PACKET_V1_SIZE);
C_ASSERT(sizeof(RXGK_OPENSHAREDBUNDLE_PACKET) == RXGK_OPENSHAREDBUNDLE_PACKET_V1_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, Size) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, Version) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, DeviceHandle) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, NodeOrdinal) == 12);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, EngineAffinity) == 16);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, Flags) == 20);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, ClientHint) == 24);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, PrivateDriverDataSize) == 28);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, PrivateDriverDataOffset) == 32);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, ContextHandle) == 36);
C_ASSERT(FIELD_OFFSET(RXGK_CREATECONTEXTVIRTUAL_PACKET, Reserved) == 40);
C_ASSERT(sizeof(RXGK_SUBMITCOMMAND_PACKET) == RXGK_SUBMITCOMMAND_PACKET_V1_SIZE);
C_ASSERT(sizeof(RXGK_SUBMITCOMMAND_PACKET_V2) == RXGK_SUBMITCOMMAND_PACKET_V2_SIZE);
C_ASSERT(RXGK_SUBMITCOMMAND_MAX_PRIMARIES == D3DDDI_MAX_WRITTEN_PRIMARIES);
C_ASSERT(FIELD_OFFSET(RXGK_SUBMITCOMMAND_PACKET, Size) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_SUBMITCOMMAND_PACKET, Version) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_SUBMITCOMMAND_PACKET, Commands) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_SUBMITCOMMAND_PACKET, CommandLength) == 16);
C_ASSERT(FIELD_OFFSET(RXGK_SUBMITCOMMAND_PACKET, Flags) == 20);
C_ASSERT(FIELD_OFFSET(RXGK_SUBMITCOMMAND_PACKET, PresentHistoryToken) == 24);
C_ASSERT(FIELD_OFFSET(RXGK_SUBMITCOMMAND_PACKET, ContextHandle) == 32);
C_ASSERT(FIELD_OFFSET(RXGK_SUBMITCOMMAND_PACKET, PrivateDriverDataSize) == 36);
C_ASSERT(FIELD_OFFSET(RXGK_SUBMITCOMMAND_PACKET, PrivateDriverDataOffset) == 40);
C_ASSERT(FIELD_OFFSET(RXGK_SUBMITCOMMAND_PACKET, Reserved) == 44);
#if (LIBERNT_WDDM_TARGET_LEVEL >= 3200)
C_ASSERT(sizeof(RXGK_ISFEATUREENABLED_PACKET) == RXGK_ISFEATUREENABLED_PACKET_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_ISFEATUREENABLED_PACKET, AdapterHandle) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_ISFEATUREENABLED_PACKET, FeatureId) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_ISFEATUREENABLED_PACKET, ResultVersion) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_ISFEATUREENABLED_PACKET, ResultValue) == 10);
#endif
C_ASSERT(sizeof(RXGK_GETRESOURCEPRESENTPRIVATE_PACKET) == RXGK_GETRESOURCEPRESENTPRIVATE_PACKET_V1_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_GETRESOURCEPRESENTPRIVATE_PACKET, Size) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_GETRESOURCEPRESENTPRIVATE_PACKET, Version) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_GETRESOURCEPRESENTPRIVATE_PACKET, ResourceHandle) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_GETRESOURCEPRESENTPRIVATE_PACKET, PrivateDriverDataSize) == 12);
C_ASSERT(FIELD_OFFSET(RXGK_GETRESOURCEPRESENTPRIVATE_PACKET, PrivateDriverDataOffset) == 16);
C_ASSERT(FIELD_OFFSET(RXGK_GETRESOURCEPRESENTPRIVATE_PACKET, Reserved) == 20);
C_ASSERT(sizeof(RXGK_INVALIDATECACHE_PACKET) == RXGK_INVALIDATECACHE_PACKET_V1_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_INVALIDATECACHE_PACKET, Size) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_INVALIDATECACHE_PACKET, Version) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_INVALIDATECACHE_PACKET, DeviceHandle) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_INVALIDATECACHE_PACKET, AllocationHandle) == 12);
C_ASSERT(FIELD_OFFSET(RXGK_INVALIDATECACHE_PACKET, Offset) == 16);
C_ASSERT(FIELD_OFFSET(RXGK_INVALIDATECACHE_PACKET, Length) == 24);
#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
C_ASSERT(sizeof(RXGK_GETDWMVERTICALBLANKEVENT_PACKET) ==
         RXGK_GETDWMVERTICALBLANKEVENT_PACKET_V1_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_GETDWMVERTICALBLANKEVENT_PACKET, Size) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_GETDWMVERTICALBLANKEVENT_PACKET, Version) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_GETDWMVERTICALBLANKEVENT_PACKET, AdapterHandle) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_GETDWMVERTICALBLANKEVENT_PACKET, DeviceHandle) == 12);
C_ASSERT(FIELD_OFFSET(RXGK_GETDWMVERTICALBLANKEVENT_PACKET, VidPnSourceId) == 16);
C_ASSERT(FIELD_OFFSET(RXGK_GETDWMVERTICALBLANKEVENT_PACKET, Reserved) == 20);
C_ASSERT(FIELD_OFFSET(RXGK_GETDWMVERTICALBLANKEVENT_PACKET, EventHandle) == 24);
C_ASSERT(sizeof(RXGK_SETSYNCREFRESHCOUNTWAITTARGET_PACKET) ==
         RXGK_SETSYNCREFRESHCOUNTWAITTARGET_PACKET_V1_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_SETSYNCREFRESHCOUNTWAITTARGET_PACKET, Size) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_SETSYNCREFRESHCOUNTWAITTARGET_PACKET, Version) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_SETSYNCREFRESHCOUNTWAITTARGET_PACKET, AdapterHandle) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_SETSYNCREFRESHCOUNTWAITTARGET_PACKET, DeviceHandle) == 12);
C_ASSERT(FIELD_OFFSET(RXGK_SETSYNCREFRESHCOUNTWAITTARGET_PACKET, VidPnSourceId) == 16);
C_ASSERT(FIELD_OFFSET(RXGK_SETSYNCREFRESHCOUNTWAITTARGET_PACKET, TargetSyncRefreshCount) == 20);
C_ASSERT(sizeof(RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET) ==
         RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET_V1_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET, Size) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET, Version) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET, GlobalShareHandle) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET, Reserved) == 12);
C_ASSERT(FIELD_OFFSET(RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET, NtHandle) == 16);
C_ASSERT(FIELD_OFFSET(RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET, AdapterLuidLowPart) == 24);
C_ASSERT(FIELD_OFFSET(RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET, AdapterLuidHighPart) == 28);
#endif
C_ASSERT(sizeof(RXGK_RECLAIMALLOCATIONS2_PACKET) == RXGK_RECLAIMALLOCATIONS2_PACKET_V1_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS2_PACKET, Size) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS2_PACKET, Version) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS2_PACKET, PagingQueueHandle) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS2_PACKET, NumAllocations) == 12);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS2_PACKET, Flags) == 16);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS2_PACKET, HandlesOffset) == 20);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS2_PACKET, DiscardedOffset) == 24);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS2_PACKET, Reserved) == 28);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS2_PACKET, PagingFenceValue) == 32);
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2100)
C_ASSERT(sizeof(RXGK_UPDATEALLOCATIONPROPERTY_PACKET) == RXGK_UPDATEALLOCATIONPROPERTY_PACKET_V1_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_UPDATEALLOCATIONPROPERTY_PACKET, Size) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_UPDATEALLOCATIONPROPERTY_PACKET, Version) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_UPDATEALLOCATIONPROPERTY_PACKET, PagingQueueHandle) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_UPDATEALLOCATIONPROPERTY_PACKET, AllocationHandle) == 12);
C_ASSERT(FIELD_OFFSET(RXGK_UPDATEALLOCATIONPROPERTY_PACKET, SupportedSegmentSet) == 16);
C_ASSERT(FIELD_OFFSET(RXGK_UPDATEALLOCATIONPROPERTY_PACKET, PreferredSegmentValue) == 20);
C_ASSERT(FIELD_OFFSET(RXGK_UPDATEALLOCATIONPROPERTY_PACKET, PropertyFlagsValue) == 24);
C_ASSERT(FIELD_OFFSET(RXGK_UPDATEALLOCATIONPROPERTY_PACKET, PropertyMaskValue) == 28);
C_ASSERT(FIELD_OFFSET(RXGK_UPDATEALLOCATIONPROPERTY_PACKET, PagingFenceValue) == 32);
C_ASSERT(sizeof(RXGK_RECLAIMALLOCATIONS3_PACKET) == RXGK_RECLAIMALLOCATIONS3_PACKET_V1_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS3_PACKET, Size) == 0);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS3_PACKET, Version) == 4);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS3_PACKET, PagingQueueHandle) == 8);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS3_PACKET, NumAllocations) == 12);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS3_PACKET, Flags) == 16);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS3_PACKET, HandlesOffset) == 20);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS3_PACKET, ResultsOffset) == 24);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS3_PACKET, Reserved) == 28);
C_ASSERT(FIELD_OFFSET(RXGK_RECLAIMALLOCATIONS3_PACKET, PagingFenceValue) == 32);
#endif
C_ASSERT(sizeof(BOOL) == sizeof(ULONG));
C_ASSERT(sizeof(RXGK_PUBLIC_OPERATION_PACKET) == RXGK_PUBLIC_OPERATION_PACKET_V1_SIZE);
C_ASSERT(FIELD_OFFSET(RXGK_PUBLIC_OPERATION_PACKET, Pointer0) == 32);
C_ASSERT(FIELD_OFFSET(RXGK_PUBLIC_OPERATION_PACKET, Value0) == 40);
#if (LIBERNT_WDDM_TARGET_LEVEL >= 3200) && \
    (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_2)
C_ASSERT(sizeof(DXGK_ISFEATUREENABLED_RESULT) == 4);
C_ASSERT(sizeof(D3DKMT_ISFEATUREENABLED) == RXGK_ISFEATUREENABLED_PACKET_SIZE);
C_ASSERT(FIELD_OFFSET(D3DKMT_ISFEATUREENABLED, hAdapter) == 0);
C_ASSERT(FIELD_OFFSET(D3DKMT_ISFEATUREENABLED, FeatureId) == 4);
C_ASSERT(FIELD_OFFSET(D3DKMT_ISFEATUREENABLED, Result) == 8);
#endif
C_ASSERT(DXGKRNL_INTERFACE_VERSION_1_SIZE == FIELD_OFFSET(WIN32K_DXGKRNL_INTERFACE, W32kPfnCreateContextVirtual));
C_ASSERT(DXGKRNL_INTERFACE_VERSION_2_SIZE == FIELD_OFFSET(WIN32K_DXGKRNL_INTERFACE, W32kPfnCreateAllocation2));
C_ASSERT(DXGKRNL_INTERFACE_VERSION_3_SIZE == FIELD_OFFSET(WIN32K_DXGKRNL_INTERFACE, W32kPfnGetAllocationPriority));
C_ASSERT(DXGKRNL_INTERFACE_VERSION_6_SIZE == FIELD_OFFSET(WIN32K_DXGKRNL_INTERFACE, W32kPfnGetDwmVerticalBlankEvent));
C_ASSERT(DXGKRNL_INTERFACE_VERSION_7_SIZE == FIELD_OFFSET(WIN32K_DXGKRNL_INTERFACE, W32kPfnDispatchKmtIoctl));
C_ASSERT(DXGKRNL_INTERFACE_VERSION_8_SIZE == sizeof(WIN32K_DXGKRNL_INTERFACE));
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO, hAllocation) == 0);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, hAllocation) == 0);
#if defined(_WIN64)
C_ASSERT(DXGKRNL_INTERFACE_VERSION_1_SIZE == 536);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_2_SIZE == 552);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_3_SIZE == 560);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_4_SIZE == 568);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_5_SIZE == 576);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_6_SIZE == 600);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_7_SIZE == 616);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_8_SIZE == 624);
C_ASSERT(sizeof(D3DDDI_ALLOCATIONINFO) == 40);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO, pSystemMem) == 8);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO, pPrivateDriverData) == 16);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO, Flags) == 32);
C_ASSERT(sizeof(D3DDDI_ALLOCATIONINFO2) == 96);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, pSystemMem) == 8);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, pPrivateDriverData) == 16);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, Flags) == 32);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, GpuVirtualAddress) == 40);
#if ((DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_2) || (D3D_UMD_INTERFACE_VERSION >= D3D_UMD_INTERFACE_VERSION_WDDM2_2))
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, Reserved) == 56);
#else
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, Reserved) == 48);
#endif
C_ASSERT(sizeof(D3DKMT_DESTROYALLOCATION2) == 24);
C_ASSERT(FIELD_OFFSET(D3DKMT_DESTROYALLOCATION2, phAllocationList) == 8);
C_ASSERT(FIELD_OFFSET(D3DKMT_DESTROYALLOCATION2, Flags) == 20);
C_ASSERT(sizeof(D3DKMT_LOCK2) == 24);
C_ASSERT(FIELD_OFFSET(D3DKMT_LOCK2, pData) == 16);
#else
C_ASSERT(DXGKRNL_INTERFACE_VERSION_1_SIZE == 268);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_2_SIZE == 276);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_3_SIZE == 280);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_4_SIZE == 284);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_5_SIZE == 288);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_6_SIZE == 300);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_7_SIZE == 308);
C_ASSERT(DXGKRNL_INTERFACE_VERSION_8_SIZE == 312);
C_ASSERT(sizeof(D3DDDI_ALLOCATIONINFO) == 24);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO, pSystemMem) == 4);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO, pPrivateDriverData) == 8);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO, Flags) == 20);
C_ASSERT(sizeof(D3DDDI_ALLOCATIONINFO2) == 56);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, pSystemMem) == 4);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, pPrivateDriverData) == 8);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, Flags) == 20);
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, GpuVirtualAddress) == 24);
#if ((DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_2) || (D3D_UMD_INTERFACE_VERSION >= D3D_UMD_INTERFACE_VERSION_WDDM2_2))
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, Reserved) == 36);
#else
C_ASSERT(FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, Reserved) == 32);
#endif
C_ASSERT(sizeof(D3DKMT_DESTROYALLOCATION2) == 20);
C_ASSERT(FIELD_OFFSET(D3DKMT_DESTROYALLOCATION2, phAllocationList) == 8);
C_ASSERT(FIELD_OFFSET(D3DKMT_DESTROYALLOCATION2, Flags) == 16);
C_ASSERT(sizeof(D3DKMT_LOCK2) == 16);
C_ASSERT(FIELD_OFFSET(D3DKMT_LOCK2, pData) == 12);
#endif
C_ASSERT(sizeof(D3DKMT_UNLOCK2) == 8);

/* Import the IOCTL code definitions from dxgkrnl */
#define DXGKRNL_DEVICE_TYPE     0x23

#define IOCTL_D3DKMT_OPENADAPTERFROMHDC \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x110, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x111, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_OPENADAPTERFROMDEVICENAME \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x112, METHOD_BUFFERED, FILE_ANY_ACCESS)
/* Must match DXGKP_PROCESS_PRIORITY_REQUEST in dxgkrnl's d3dkmt.h: the two
 * sides only ever see this through the ioctl buffer. */
typedef struct _DXGKP_PROCESS_PRIORITY_REQUEST
{
    HANDLE hProcess;
    D3DKMT_SCHEDULINGPRIORITYCLASS Class;
} DXGKP_PROCESS_PRIORITY_REQUEST;

#define IOCTL_D3DKMT_SETPROCESSSCHEDULINGPRIORITYCLASS \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x127, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETPROCESSSCHEDULINGPRIORITYCLASS \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x128, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_QUERYCLOCKCALIBRATION \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x19E, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CHANGEVIDEOMEMORYRESERVATION \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x19F, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SETSTABLEPOWERSTATE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x1D9, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CREATEHWQUEUE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x19B, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_DESTROYHWQUEUE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x19C, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SUBMITCOMMANDTOHWQUEUE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x19D, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SUBMITWAITFORSYNCOBJECTSTOHWQUEUE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x1C8, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SUBMITSIGNALSYNCOBJECTSTOHWQUEUE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x1C9, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SUBMITPRESENTBLTTOHWQUEUE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x1CA, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SUBMITPRESENTTOHWQUEUE \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x1CB, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_REGISTERTRIMNOTIFICATION \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x199, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_UNREGISTERTRIMNOTIFICATION \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x19A, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CREATEKEYEDMUTEX \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x190, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_DESTROYKEYEDMUTEX \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x191, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_OPENKEYEDMUTEX \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x192, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_ACQUIREKEYEDMUTEX \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x193, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_RELEASEKEYEDMUTEX \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x194, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CREATEKEYEDMUTEX2 \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x195, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_OPENKEYEDMUTEX2 \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x196, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_ACQUIREKEYEDMUTEX2 \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x197, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_RELEASEKEYEDMUTEX2 \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x198, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CLOSEADAPTER \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x103, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_QUERYADAPTERINFO \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x104, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CREATEDEVICE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x120, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_DESTROYDEVICE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x121, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CREATEALLOCATION \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x130, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CREATEALLOCATION2 \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x138, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_DESTROYALLOCATION \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x131, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_LOCK \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x132, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_LOCK2 \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x139, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_UNLOCK \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x133, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_QUERYRESOURCEINFO \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x134, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_OPENRESOURCE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x135, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETSHAREDPRIMARYHANDLE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x136, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_RENDER \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x140, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_PRESENT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x141, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_PRESENTOVERLAYS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x144, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_WAITFORSYNCHRONIZATIONOBJECT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x150, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x151, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETDISPLAYMODELIST \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x105, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SETDISPLAYMODE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x160, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define IOCTL_D3DKMT_CREATECONTEXT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x122, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_DESTROYCONTEXT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x123, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CREATESYNCHRONIZATIONOBJECT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x152, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_DESTROYSYNCHRONIZATIONOBJECT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x153, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_ESCAPE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x170, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SETVIDPNSOURCEOWNER \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x161, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETDEVICESTATE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x124, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define TAG_WDDM_BRIDGE             'BmdW'
#define D3DKMT_BRIDGE_MAX_ALLOCATIONS 4096U
#define D3DKMT_BRIDGE_MAX_PRIVATE_BYTES RXGK_WDDM_MAX_PRIVATE_DRIVER_DATA
#define D3DKMT_BRIDGE_MAX_FIXED_BYTES 65536U
#define D3DKMT_BRIDGE_MAX_ENUM_ADAPTERS 256U
#define D3DKMT_BRIDGE_MAX_PRESENT_SUBRECTS 64U

/*
 * Windows 11 reports an unreadable or unwritable caller buffer as
 * STATUS_INVALID_PARAMETER on most D3DKMT entry points rather than letting the
 * access violation reach the caller.  The rule is not uniform -- OpenResource
 * still surfaces STATUS_ACCESS_VIOLATION -- so this is applied at the entry
 * points measured to diverge, never inside the shared capture helpers.
 */
static NTSTATUS
WddmBridgeRejectBadBuffer(
    _In_ NTSTATUS Status)
{
    return (Status == STATUS_ACCESS_VIOLATION) ? STATUS_INVALID_PARAMETER : Status;
}

static LIST_ENTRY WddmBridgeTrustedBuffers = { &WddmBridgeTrustedBuffers, &WddmBridgeTrustedBuffers };
static KSPIN_LOCK WddmBridgeTrustedBuffersLock;

VOID
WddmBridgeTrustKernelBuffer(
    _Out_ PWDDM_BRIDGE_TRUSTED_BUFFER Trusted,
    _In_reads_bytes_(Size) CONST VOID *Buffer,
    _In_ SIZE_T Size)
{
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Trusted != NULL);
    ASSERT(Buffer != NULL);
    ASSERT((PVOID)Buffer > MmHighestUserAddress);
    ASSERT(Size != 0);
    ASSERT((ULONG_PTR)Buffer <= MAXULONG_PTR - Size);

    Trusted->Thread = PsGetCurrentThread();
    Trusted->Start = (ULONG_PTR)Buffer;
    Trusted->End = (ULONG_PTR)Buffer + Size;
    KeAcquireSpinLock(&WddmBridgeTrustedBuffersLock, &OldIrql);
    InsertHeadList(&WddmBridgeTrustedBuffers, &Trusted->Link);
    KeReleaseSpinLock(&WddmBridgeTrustedBuffersLock, OldIrql);
}

VOID
WddmBridgeDistrustKernelBuffer(
    _Inout_ PWDDM_BRIDGE_TRUSTED_BUFFER Trusted)
{
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Trusted != NULL);
    ASSERT(Trusted->Thread == PsGetCurrentThread());
    ASSERT(Trusted->Start < Trusted->End);

    KeAcquireSpinLock(&WddmBridgeTrustedBuffersLock, &OldIrql);
    ASSERT(!IsListEmpty(&WddmBridgeTrustedBuffers));
    RemoveEntryList(&Trusted->Link);
    KeReleaseSpinLock(&WddmBridgeTrustedBuffersLock, OldIrql);
}

static BOOLEAN
WddmBridgeIsTrustedKernelBuffer(
    _In_ CONST VOID *Address,
    _In_ SIZE_T Size)
{
    PETHREAD Thread = PsGetCurrentThread();
    ULONG_PTR Start = (ULONG_PTR)Address;
    PLIST_ENTRY Entry;
    BOOLEAN Trusted = FALSE;
    KIRQL OldIrql;

    KeAcquireSpinLock(&WddmBridgeTrustedBuffersLock, &OldIrql);
    for (Entry = WddmBridgeTrustedBuffers.Flink; Entry != &WddmBridgeTrustedBuffers; Entry = Entry->Flink)
    {
        PWDDM_BRIDGE_TRUSTED_BUFFER Buffer = CONTAINING_RECORD(Entry, WDDM_BRIDGE_TRUSTED_BUFFER, Link);

        ASSERT(Buffer->Start < Buffer->End);
        if (Buffer->Thread == Thread && Start >= Buffer->Start && Start < Buffer->End && Size <= Buffer->End - Start)
        {
            Trusted = TRUE;
            break;
        }
    }
    KeReleaseSpinLock(&WddmBridgeTrustedBuffersLock, OldIrql);
    return Trusted;
}

/* For a user-mode caller only win32k's own copies registered as trusted escape the probe */
static
BOOLEAN
WddmBridgeNeedsProbe(
    _In_opt_ CONST VOID *Address,
    _In_ SIZE_T Size)
{
    if (ExGetPreviousMode() == KernelMode)
        return FALSE;
    if (Address == NULL || (PVOID)Address <= MmHighestUserAddress)
        return TRUE;
    return !WddmBridgeIsTrustedKernelBuffer(Address, Size);
}

static NTSTATUS
WddmBridgeSafeCopyFrom(
    _Out_writes_bytes_(Size) PVOID Destination,
    _In_reads_bytes_(Size) CONST VOID *Source,
    _In_ SIZE_T Size)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Size == 0)
        return STATUS_SUCCESS;

    if (Destination == NULL || Source == NULL)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (WddmBridgeNeedsProbe(Source, Size))
            ProbeForRead(Source, Size, 1);
        RtlCopyMemory(Destination, Source, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

static NTSTATUS
WddmBridgeSafeCopyTo(
    _Out_writes_bytes_(Size) PVOID Destination,
    _In_reads_bytes_(Size) CONST VOID *Source,
    _In_ SIZE_T Size)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Size == 0)
        return STATUS_SUCCESS;

    if (Destination == NULL || Source == NULL)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (WddmBridgeNeedsProbe(Destination, Size))
            ProbeForWrite(Destination, Size, 1);
        RtlCopyMemory(Destination, Source, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

static NTSTATUS
WddmBridgeSafeProbeForWrite(
    _Out_writes_bytes_(Size) PVOID Destination,
    _In_ SIZE_T Size)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Size == 0)
        return STATUS_SUCCESS;

    if (Destination == NULL)
        return STATUS_INVALID_PARAMETER;

    if (!WddmBridgeNeedsProbe(Destination, Size))
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite(Destination, Size, 1);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

static NTSTATUS
WddmBridgeSizeAdd(
    _In_ SIZE_T Left,
    _In_ SIZE_T Right,
    _Out_ SIZE_T *Size)
{
    if (Size == NULL || Left > ((SIZE_T)-1) - Right)
        return STATUS_INVALID_PARAMETER;

    *Size = Left + Right;
    if (*Size > MAXULONG)
        return STATUS_INVALID_PARAMETER;

    return STATUS_SUCCESS;
}

static NTSTATUS
WddmBridgeSizeForCount(
    _In_ UINT Count,
    _In_ SIZE_T ElementSize,
    _Out_ SIZE_T *Size)
{
    if (Size == NULL || ElementSize == 0)
        return STATUS_INVALID_PARAMETER;

    if ((SIZE_T)Count > (((SIZE_T)-1) / ElementSize))
        return STATUS_INVALID_PARAMETER;

    *Size = (SIZE_T)Count * ElementSize;
    return STATUS_SUCCESS;
}

C_ASSERT(RXGK_GPU_SYNC_MAX_VALUES >= D3DDDI_MAX_OBJECT_WAITED_ON);
C_ASSERT(RXGK_GPU_SYNC_MAX_VALUES >= D3DDDI_MAX_OBJECT_SIGNALED);

static VOID
WddmBridgeCaptureGpuSyncValues(
    _In_opt_ CONST UINT64 *ValueArray,
    _In_ UINT ObjectCount,
    _Out_ PRXGK_GPU_SYNC_VALUES Values)
{
    SIZE_T Size = 0;

    RtlZeroMemory(Values, sizeof(*Values));
    if (ValueArray == NULL || ObjectCount > RXGK_GPU_SYNC_MAX_VALUES)
    {
        Values->CaptureStatus = STATUS_INVALID_PARAMETER;
        return;
    }
    Values->CaptureStatus = WddmBridgeSizeForCount(ObjectCount, sizeof(Values->Values[0]), &Size);
    if (NT_SUCCESS(Values->CaptureStatus))
        Values->CaptureStatus = WddmBridgeSafeCopyFrom(Values->Values, ValueArray, Size);
}

static NTSTATUS
WddmBridgeCaptureFixedIoctl(
    _In_ ULONG IoControlCode,
    _Inout_updates_bytes_(Size) PVOID UserData,
    _In_ ULONG Size,
    _In_ BOOLEAN CopyBack)
{
    PVOID Captured;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (UserData == NULL || Size == 0 || Size > D3DKMT_BRIDGE_MAX_FIXED_BYTES)
        return STATUS_INVALID_PARAMETER;

    Captured = ExAllocatePoolWithTag(NonPagedPool, Size, TAG_WDDM_BRIDGE);
    if (Captured == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = WddmBridgeSafeCopyFrom(Captured, UserData, Size);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    if (CopyBack)
    {
        Status = WddmBridgeSafeProbeForWrite(UserData, Size);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }

    Status = WddmBridgeSendIoctlWithInformation(IoControlCode, Captured, Size, CopyBack ? Captured : NULL, CopyBack ? Size : 0, &Information);
    if (NT_SUCCESS(Status) && CopyBack && Information != Size)
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status) && CopyBack)
        Status = WddmBridgeSafeCopyTo(UserData, Captured, Size);

Cleanup:
    ExFreePoolWithTag(Captured, TAG_WDDM_BRIDGE);
    return Status;
}

static NTSTATUS
WddmBridgeCaptureArray(
    _In_opt_ CONST VOID *UserBuffer,
    _In_ UINT Count,
    _In_ SIZE_T ElementSize,
    _In_ UINT MaximumCount,
    _In_ BOOLEAN CopyInput,
    _In_ BOOLEAN ProbeOutput,
    _Outptr_result_bytebuffer_(*BufferSize) PVOID *CapturedBuffer,
    _Out_ SIZE_T *BufferSize)
{
    NTSTATUS Status;

    if (CapturedBuffer == NULL || BufferSize == NULL)
        return STATUS_INVALID_PARAMETER;

    *CapturedBuffer = NULL;
    *BufferSize = 0;
    if (Count == 0)
        return STATUS_SUCCESS;
    if (Count > MaximumCount || UserBuffer == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSizeForCount(Count, ElementSize, BufferSize);
    if (!NT_SUCCESS(Status))
        return Status;

    if (ProbeOutput)
    {
        Status = WddmBridgeSafeProbeForWrite((PVOID)UserBuffer, *BufferSize);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    *CapturedBuffer = ExAllocatePoolWithTag(NonPagedPool, *BufferSize, TAG_WDDM_BRIDGE);
    if (*CapturedBuffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(*CapturedBuffer, *BufferSize);
    if (!CopyInput)
        return STATUS_SUCCESS;

    Status = WddmBridgeSafeCopyFrom(*CapturedBuffer, UserBuffer, *BufferSize);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*CapturedBuffer, TAG_WDDM_BRIDGE);
        *CapturedBuffer = NULL;
        *BufferSize = 0;
    }

    return Status;
}

static BOOLEAN
WddmBridgeIsKernelPointerForUser(
    _In_opt_ CONST VOID *Pointer)
{
    return ExGetPreviousMode() != KernelMode && Pointer != NULL && Pointer > MmHighestUserAddress;
}

static NTSTATUS
WddmBridgeOpenAdapterIoctl(
    _In_ ULONG IoControlCode,
    _Inout_updates_bytes_(Size) PVOID UserData,
    _In_ ULONG Size,
    _In_ ULONG HandleOffset)
{
    D3DKMT_CLOSEADAPTER CloseAdapter;
    D3DKMT_HANDLE AdapterHandle = 0;
    PVOID Captured;
    ULONG_PTR Information = 0;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;

    if (UserData == NULL || Size < sizeof(AdapterHandle) || Size > D3DKMT_BRIDGE_MAX_FIXED_BYTES || HandleOffset > Size - sizeof(AdapterHandle))
        return STATUS_INVALID_PARAMETER;

    Captured = ExAllocatePoolWithTag(NonPagedPool, Size, TAG_WDDM_BRIDGE);
    if (Captured == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = WddmBridgeSafeCopyFrom(Captured, UserData, Size);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeSafeProbeForWrite(UserData, Size);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    *(D3DKMT_HANDLE *)((PUCHAR)Captured + HandleOffset) = 0;
    Status = WddmBridgeSendIoctlWithInformation(IoControlCode, Captured, Size, Captured, Size, &Information);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    AdapterHandle = *(D3DKMT_HANDLE *)((PUCHAR)Captured + HandleOffset);
    if (Information != Size || AdapterHandle == 0)
    {
        Status = Information != Size ? STATUS_INFO_LENGTH_MISMATCH : STATUS_INVALID_HANDLE;
        goto Rollback;
    }

    Status = WddmBridgeSafeCopyTo(UserData, Captured, Size);
    if (NT_SUCCESS(Status))
        goto Cleanup;

Rollback:
    if (AdapterHandle != 0)
    {
        CloseAdapter.hAdapter = AdapterHandle;
        CleanupStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_CLOSEADAPTER, &CloseAdapter, sizeof(CloseAdapter), NULL, 0);
        if (!NT_SUCCESS(CleanupStatus))
            DPRINT1("WddmBridgeOpenAdapterIoctl: rollback of adapter 0x%X failed with 0x%08lX\n", AdapterHandle, CleanupStatus);
    }

Cleanup:
    ExFreePoolWithTag(Captured, TAG_WDDM_BRIDGE);
    return Status;
}

/* ---- Adapter management -------------------------------------------------- */

/* The device object that shows the display \\.\DISPLAYn */
static
NTSTATUS
WddmBridgeDisplayDeviceName(
    _In_ PCWSTR DisplayName,
    _Out_writes_(Count) PWCHAR DeviceName,
    _In_ SIZE_T Count)
{
    static const WCHAR Prefix[] = L"\\\\.\\DISPLAY";
    const SIZE_T PrefixLength = RTL_NUMBER_OF(Prefix) - 1;
    ULONG Number = 0;
    PCWSTR Digit;

    PAGED_CODE();

    if (_wcsnicmp(DisplayName, Prefix, PrefixLength) != 0)
        return STATUS_INVALID_PARAMETER;
    for (Digit = DisplayName + PrefixLength; *Digit >= L'0' && *Digit <= L'9' && Number < MAXUSHORT; Digit++)
        Number = Number * 10 + (*Digit - L'0');
    if (*Digit != UNICODE_NULL || Number == 0)
        return STATUS_INVALID_PARAMETER;
    return RtlStringCchPrintfW(DeviceName, Count, L"\\Device\\Video%lu", Number - 1);
}

/* Opens the adapter and source that scan a display out. A display device that is not a source of its adapter scans out the first one. */
NTSTATUS
WddmBridgeOpenDisplay(
    _Inout_ D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *Open)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME ByDisplay;
    D3DKMT_OPENADAPTERFROMDEVICENAME ByDevice;
    D3DKMT_CLOSEADAPTER CloseAdapter;
    ULONG_PTR Information = 0;
    ULONG_PTR Expected;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(wcsnlen(Open->DeviceName, RTL_NUMBER_OF(Open->DeviceName)) < RTL_NUMBER_OF(Open->DeviceName));

    Open->hAdapter = 0;
    RtlZeroMemory(&ByDisplay, sizeof(ByDisplay));
    Status = WddmBridgeDisplayDeviceName(Open->DeviceName, ByDisplay.DeviceName, RTL_NUMBER_OF(ByDisplay.DeviceName));
    if (!NT_SUCCESS(Status))
        return Status;

    Expected = sizeof(ByDisplay);
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME, &ByDisplay, sizeof(ByDisplay),
                                                &ByDisplay, sizeof(ByDisplay), &Information);
    if (!NT_SUCCESS(Status))
    {
        RtlZeroMemory(&ByDevice, sizeof(ByDevice));
        ByDevice.pDeviceName = ByDisplay.DeviceName;
        Expected = sizeof(ByDevice);
        Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_OPENADAPTERFROMDEVICENAME, &ByDevice, sizeof(ByDevice),
                                                    &ByDevice, sizeof(ByDevice), &Information);
        if (!NT_SUCCESS(Status))
            return Status;
        ByDisplay.hAdapter = ByDevice.hAdapter;
        ByDisplay.AdapterLuid = ByDevice.AdapterLuid;
        ByDisplay.VidPnSourceId = 0;
    }
    if (ByDisplay.hAdapter == 0)
        return STATUS_INVALID_HANDLE;
    if (Information != Expected)
    {
        CloseAdapter.hAdapter = ByDisplay.hAdapter;
        (VOID)WddmBridgeSendIoctl(IOCTL_D3DKMT_CLOSEADAPTER, &CloseAdapter, sizeof(CloseAdapter), NULL, 0);
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    Open->hAdapter = ByDisplay.hAdapter;
    Open->AdapterLuid = ByDisplay.AdapterLuid;
    Open->VidPnSourceId = ByDisplay.VidPnSourceId;
    return STATUS_SUCCESS;
}

NTSTATUS
WddmBridgeQueryDisplaySource(
    _In_ PCWSTR DeviceName,
    _Out_ LUID *AdapterLuid,
    _Out_ ULONG *VidPnSourceId)
{
    return WddmBridgeQueryDisplayTarget(DeviceName, AdapterLuid, VidPnSourceId, NULL);
}

/* The target is the one the committed topology joins to the source; its Size is 0 when the adapter does not name one */
NTSTATUS
WddmBridgeQueryDisplayTarget(
    _In_ PCWSTR DeviceName,
    _Out_ LUID *AdapterLuid,
    _Out_ ULONG *VidPnSourceId,
    _Out_opt_ RXGK_TARGET_INFO_PACKET *Target)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME OpenAdapter;
    D3DKMT_CLOSEADAPTER CloseAdapter;
    D3DKMT_ESCAPE Escape;
    NTSTATUS Status;
    size_t Length;

    if (DeviceName == NULL || AdapterLuid == NULL || VidPnSourceId == NULL)
        return STATUS_INVALID_PARAMETER;
    if (!NT_SUCCESS(RtlStringCchLengthW(DeviceName, RTL_NUMBER_OF(OpenAdapter.DeviceName), &Length)))
        return STATUS_NAME_TOO_LONG;
    ASSERT(Length < RTL_NUMBER_OF(OpenAdapter.DeviceName));

    RtlZeroMemory(&OpenAdapter, sizeof(OpenAdapter));
    RtlCopyMemory(OpenAdapter.DeviceName, DeviceName, Length * sizeof(WCHAR));
    Status = WddmBridgeOpenDisplay(&OpenAdapter);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(OpenAdapter.hAdapter != 0);

    if (Target != NULL)
    {
        RtlZeroMemory(Target, sizeof(*Target));
        Target->Size = sizeof(*Target);
        Target->Version = RXGK_TARGET_INFO_VERSION_1;
        Target->VidPnSourceId = OpenAdapter.VidPnSourceId;
        RtlZeroMemory(&Escape, sizeof(Escape));
        Escape.hAdapter = OpenAdapter.hAdapter;
        Escape.Type = (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_TARGET_INFO;
        Escape.pPrivateDriverData = Target;
        Escape.PrivateDriverDataSize = sizeof(*Target);
        if (!NT_SUCCESS(WddmBridgeSendIoctl(IOCTL_D3DKMT_ESCAPE, &Escape, sizeof(Escape), NULL, 0)))
            RtlZeroMemory(Target, sizeof(*Target));
    }

    CloseAdapter.hAdapter = OpenAdapter.hAdapter;
    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_CLOSEADAPTER, &CloseAdapter, sizeof(CloseAdapter), NULL, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    *AdapterLuid = OpenAdapter.AdapterLuid;
    *VidPnSourceId = OpenAdapter.VidPnSourceId;
    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
D3DKMTOpenAdapterFromHdc(
    _Inout_ D3DKMT_OPENADAPTERFROMHDC *pData)
{
    return WddmBridgeOpenAdapterIoctl(IOCTL_D3DKMT_OPENADAPTERFROMHDC, pData, sizeof(*pData), FIELD_OFFSET(D3DKMT_OPENADAPTERFROMHDC, hAdapter));
}

NTSTATUS
APIENTRY
D3DKMTOpenAdapterFromDeviceName(
    _Inout_ D3DKMT_OPENADAPTERFROMDEVICENAME *pData)
{
    D3DKMT_OPENADAPTERFROMDEVICENAME Captured;
    D3DKMT_CLOSEADAPTER CloseAdapter;
    PCWSTR UserDeviceName;
    WCHAR DeviceName[260];
    ULONG_PTR Information = 0;
    ULONG Index;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    UserDeviceName = Captured.pDeviceName;
    if (UserDeviceName == NULL || WddmBridgeIsKernelPointerForUser(UserDeviceName) || (ULONG_PTR)UserDeviceName > MAXULONG_PTR - sizeof(DeviceName))
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < RTL_NUMBER_OF(DeviceName); ++Index)
    {
        Status = WddmBridgeSafeCopyFrom(&DeviceName[Index], &UserDeviceName[Index], sizeof(DeviceName[Index]));
        if (!NT_SUCCESS(Status))
            return Status;
        if (DeviceName[Index] == L'\0')
            break;
    }
    if (Index == 0 || Index == RTL_NUMBER_OF(DeviceName))
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeProbeForWrite(pData, sizeof(*pData));
    if (!NT_SUCCESS(Status))
        return Status;
    Captured.pDeviceName = DeviceName;
    Captured.hAdapter = 0;
    RtlZeroMemory(&Captured.AdapterLuid, sizeof(Captured.AdapterLuid));
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_OPENADAPTERFROMDEVICENAME, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Captured) || Captured.hAdapter == 0)
        Status = Information != sizeof(Captured) ? STATUS_INFO_LENGTH_MISMATCH : STATUS_INVALID_HANDLE;
    if (NT_SUCCESS(Status))
    {
        Captured.pDeviceName = UserDeviceName;
        Status = WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured));
    }
    if (!NT_SUCCESS(Status) && Captured.hAdapter != 0)
    {
        CloseAdapter.hAdapter = Captured.hAdapter;
        CleanupStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_CLOSEADAPTER, &CloseAdapter, sizeof(CloseAdapter), NULL, 0);
        if (!NT_SUCCESS(CleanupStatus))
            DPRINT1("D3DKMTOpenAdapterFromDeviceName: rollback of adapter 0x%X failed with 0x%08lX\n", Captured.hAdapter, CleanupStatus);
    }
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTCloseAdapter(
    _In_ CONST D3DKMT_CLOSEADAPTER *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_CLOSEADAPTER, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTQueryAdapterInfo(
    _In_ CONST D3DKMT_QUERYADAPTERINFO *pData)
{
    D3DKMT_QUERYADAPTERINFO Captured;
    PVOID PrivateDriverData = NULL;
    PVOID UserPrivateDriverData;
    SIZE_T PrivateDriverDataSize = 0;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    UserPrivateDriverData = Captured.pPrivateDriverData;
    Status = WddmBridgeCaptureArray(UserPrivateDriverData, Captured.PrivateDriverDataSize, sizeof(UCHAR), D3DKMT_BRIDGE_MAX_PRIVATE_BYTES, TRUE, TRUE, &PrivateDriverData, &PrivateDriverDataSize);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.pPrivateDriverData = PrivateDriverData;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_QUERYADAPTERINFO, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(Captured))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status) && PrivateDriverData != NULL)
        Status = WddmBridgeSafeCopyTo(UserPrivateDriverData, PrivateDriverData, PrivateDriverDataSize);

    /* An adapter without an ICD answers KMTQAITYPE_UMOPENGLINFO with
     * STATUS_OBJECT_NAME_NOT_FOUND by contract; every OpenGL client asks
     * every adapter, so that answer is not worth a line.  Clock, thermal and
     * GPU-version telemetry is optional too; system monitors poll those
     * classes and a lower-version miniport legitimately refuses them. */
    if (!NT_SUCCESS(Status) &&
        !(Status == STATUS_OBJECT_NAME_NOT_FOUND &&
          (Captured.Type == KMTQAITYPE_UMOPENGLINFO ||
           Captured.Type == KMTQAITYPE_UMDRIVERNAME ||
           Captured.Type == KMTQAITYPE_QUERYREGISTRY ||
           Captured.Type == KMTQAITYPE_ADAPTERREGISTRYINFO ||
           Captured.Type == KMTQAITYPE_ADAPTERREGISTRYINFO_RENDER)) &&
        !(Status == STATUS_INVALID_PARAMETER &&
          (Captured.Type == KMTQAITYPE_ADAPTERADDRESS ||
           Captured.Type == KMTQAITYPE_PHYSICALADAPTERDEVICEIDS ||
           Captured.Type == KMTQAITYPE_NODEPERFDATA ||
           Captured.Type == KMTQAITYPE_ADAPTERPERFDATA ||
           Captured.Type == KMTQAITYPE_ADAPTERPERFDATA_CAPS ||
           Captured.Type == KMTQUITYPE_GPUVERSION)))
    {
        DPRINT1("D3DKMTQueryAdapterInfo failed: handle=0x%X type=%u size=%u status=0x%08lX\n",
                Captured.hAdapter,
                (UINT)Captured.Type,
                Captured.PrivateDriverDataSize,
                Status);
    }

    if (PrivateDriverData != NULL)
        ExFreePoolWithTag(PrivateDriverData, TAG_WDDM_BRIDGE);
    return Status;
}

/* ---- Device management --------------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTCreateDevice(
    _Inout_ D3DKMT_CREATEDEVICE *pData)
{
    D3DKMT_CREATEDEVICE Captured;
    D3DKMT_DESTROYDEVICE DestroyDevice;
    ULONG_PTR Information = 0;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite(pData, sizeof(*pData));
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.hDevice = 0;
    Captured.pCommandBuffer = NULL;
    Captured.CommandBufferSize = 0;
    Captured.pAllocationList = NULL;
    Captured.AllocationListSize = 0;
    Captured.pPatchLocationList = NULL;
    Captured.PatchLocationListSize = 0;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_CREATEDEVICE, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Captured) || Captured.hDevice == 0)
        Status = Information != sizeof(Captured) ? STATUS_INFO_LENGTH_MISMATCH : STATUS_INVALID_HANDLE;
    else if (WddmBridgeIsKernelPointerForUser(Captured.pCommandBuffer) || WddmBridgeIsKernelPointerForUser(Captured.pAllocationList) || WddmBridgeIsKernelPointerForUser(Captured.pPatchLocationList))
        Status = STATUS_INVALID_ADDRESS;
    else
        Status = WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured));

    if (!NT_SUCCESS(Status) && Captured.hDevice != 0)
    {
        DestroyDevice.hDevice = Captured.hDevice;
        CleanupStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYDEVICE, &DestroyDevice, sizeof(DestroyDevice), NULL, 0);
        if (!NT_SUCCESS(CleanupStatus))
            DPRINT1("D3DKMTCreateDevice: rollback of device 0x%X failed with 0x%08lX\n", Captured.hDevice, CleanupStatus);
    }
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTDestroyDevice(
    _In_ CONST D3DKMT_DESTROYDEVICE *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_DESTROYDEVICE, (PVOID)pData, sizeof(*pData), FALSE);
}

/* ---- Allocation management ----------------------------------------------- */

typedef struct _WDDM_BRIDGE_ALLOCATION_INFO_VIEW
{
    D3DKMT_HANDLE hAllocation;
    PVOID pSystemMem;
    PVOID pPrivateDriverData;
    UINT PrivateDriverDataSize;
    UINT Flags;
    D3DGPU_VIRTUAL_ADDRESS GpuVirtualAddress;
} WDDM_BRIDGE_ALLOCATION_INFO_VIEW, *PWDDM_BRIDGE_ALLOCATION_INFO_VIEW;

/* Decode the raw transport word because this tree deliberately carries newer
 * WDDM bits even when the compilation target exposes them as Reserved. */
C_ASSERT(sizeof(D3DKMT_CREATEALLOCATIONFLAGS) == sizeof(UINT));
#define WDDM_CA_FLAG_CREATE_RESOURCE       0x00000001U
#define WDDM_CA_FLAG_CREATE_SHARED         0x00000002U
#define WDDM_CA_FLAG_NON_SECURE            0x00000004U
#define WDDM_CA_FLAG_RESTRICT_SHARED_ACCESS 0x00000010U
#define WDDM_CA_FLAG_READ_ONLY             0x00000080U
#define WDDM_CA_FLAG_SWAPCHAIN_BACK_BUFFER 0x00000400U
#define WDDM_CA_FLAG_PHYSICALLY_CONTIGUOUS 0x00080000U
#define WDDM_CA_FLAG_SHARED_DISPLAYABLE    0x00200000U
#define WDDM_CA_FLAG_NO_IMPLICIT_SYNC      0x00400000U
#define WDDM_CA_FLAG_NT_SECURITY_SHARING   0x00000040U
#define WDDM_CA_FLAG_EXISTING_SYSMEM       0x00000020U
#define WDDM_CA_FLAG_CROSS_ADAPTER         0x00000800U
#define WDDM_CA_FLAG_STANDARD_ALLOCATION   0x00010000U
#define WDDM_CA_FLAG_EXISTING_SECTION      0x00020000U
/* AllowNotZeroed is an OS memory-policy hint (the caller tolerates unzeroed
 * backing), not a capability: dxgkrnl accepts it at every WDDM level and may
 * still zero.  Newer user-mode drivers set it on ordinary and on NT-shared
 * allocations alike; refusing it here stops every such allocation. */
#define WDDM_CA_FLAG_ALLOW_NOT_ZEROED      0x00040000U
#define WDDM_CA_KNOWN_FLAGS_MASK           0x003FFFFFU
/* Keep documented-but-unimplemented inputs out of this mask so they reach the
 * STATUS_NOT_SUPPORTED gate instead of being misclassified as malformed. */
#define WDDM_CA_INVALID_INPUT_FLAGS_MASK   0x00001308U
#define WDDM_CA_SUPPORTED_BASE_FLAGS_MASK  (WDDM_CA_FLAG_CREATE_RESOURCE | WDDM_CA_FLAG_CREATE_SHARED | WDDM_CA_FLAG_NT_SECURITY_SHARING | \
                                            WDDM_CA_FLAG_RESTRICT_SHARED_ACCESS | WDDM_CA_FLAG_ALLOW_NOT_ZEROED | \
                                            WDDM_CA_FLAG_NON_SECURE | WDDM_CA_FLAG_READ_ONLY | WDDM_CA_FLAG_SWAPCHAIN_BACK_BUFFER | \
                                            WDDM_CA_FLAG_PHYSICALLY_CONTIGUOUS | WDDM_CA_FLAG_SHARED_DISPLAYABLE | \
                                            WDDM_CA_FLAG_NO_IMPLICIT_SYNC)
#define WDDM_CA_STANDARD_REQUIRED_MASK     (WDDM_CA_FLAG_CREATE_SHARED | WDDM_CA_FLAG_CROSS_ADAPTER | WDDM_CA_FLAG_STANDARD_ALLOCATION)
#define WDDM_CA_STANDARD_SOURCE_MASK       (WDDM_CA_FLAG_EXISTING_SYSMEM | WDDM_CA_FLAG_EXISTING_SECTION)

static NTSTATUS
WddmBridgeValidateCreateAllocationFlags(
    _In_ CONST D3DKMT_CREATEALLOCATIONFLAGS *Flags,
    _Out_ PBOOLEAN StandardAllocation)
{
    UINT RawFlags;
    UINT StandardSources;

    RtlCopyMemory(&RawFlags, Flags, sizeof(RawFlags));
    *StandardAllocation = (RawFlags & WDDM_CA_FLAG_STANDARD_ALLOCATION) != 0;
    if ((RawFlags & ~WDDM_CA_KNOWN_FLAGS_MASK) != 0 || (RawFlags & WDDM_CA_INVALID_INPUT_FLAGS_MASK) != 0)
        return STATUS_INVALID_PARAMETER;
    if ((RawFlags & WDDM_CA_FLAG_CREATE_SHARED) != 0 && (RawFlags & WDDM_CA_FLAG_CREATE_RESOURCE) == 0)
        return STATUS_INVALID_PARAMETER;
    if ((RawFlags & WDDM_CA_FLAG_NT_SECURITY_SHARING) != 0 &&
        (RawFlags & WDDM_CA_FLAG_CREATE_SHARED) == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (*StandardAllocation)
    {
        StandardSources = RawFlags & WDDM_CA_STANDARD_SOURCE_MASK;
        if ((RawFlags & WDDM_CA_STANDARD_REQUIRED_MASK) != WDDM_CA_STANDARD_REQUIRED_MASK || StandardSources == 0 || StandardSources == WDDM_CA_STANDARD_SOURCE_MASK)
            return STATUS_INVALID_PARAMETER;
        return STATUS_SUCCESS;
    }
    if ((RawFlags & WDDM_CA_STANDARD_SOURCE_MASK) != 0)
        return STATUS_INVALID_PARAMETER;
    if ((RawFlags & ~WDDM_CA_SUPPORTED_BASE_FLAGS_MASK) != 0)
        return STATUS_NOT_SUPPORTED;
    return STATUS_SUCCESS;
}

static VOID
WddmBridgeReadAllocationInfo(
    _In_ PVOID AllocationInfo,
    _In_ BOOLEAN UseAllocationInfo2,
    _In_ UINT Index,
    _Out_ PWDDM_BRIDGE_ALLOCATION_INFO_VIEW View)
{
    RtlZeroMemory(View, sizeof(*View));
    if (UseAllocationInfo2)
    {
        D3DDDI_ALLOCATIONINFO2 *Info = &((D3DDDI_ALLOCATIONINFO2 *)AllocationInfo)[Index];

        View->hAllocation = Info->hAllocation;
        View->pSystemMem = (PVOID)Info->pSystemMem;
        View->pPrivateDriverData = Info->pPrivateDriverData;
        View->PrivateDriverDataSize = Info->PrivateDriverDataSize;
        View->Flags = Info->Flags.Value;
        View->GpuVirtualAddress = Info->GpuVirtualAddress;
    }
    else
    {
        D3DDDI_ALLOCATIONINFO *Info = &((D3DDDI_ALLOCATIONINFO *)AllocationInfo)[Index];

        View->hAllocation = Info->hAllocation;
        View->pSystemMem = (PVOID)Info->pSystemMem;
        View->pPrivateDriverData = Info->pPrivateDriverData;
        View->PrivateDriverDataSize = Info->PrivateDriverDataSize;
        View->Flags = Info->Flags.Value;
    }
}

static VOID
WddmBridgeSetAllocationPrivateData(
    _Inout_ PVOID AllocationInfo,
    _In_ BOOLEAN UseAllocationInfo2,
    _In_ UINT Index,
    _In_opt_ PVOID PrivateDriverData)
{
    if (UseAllocationInfo2)
        ((D3DDDI_ALLOCATIONINFO2 *)AllocationInfo)[Index].pPrivateDriverData = PrivateDriverData;
    else
        ((D3DDDI_ALLOCATIONINFO *)AllocationInfo)[Index].pPrivateDriverData = PrivateDriverData;
}

static NTSTATUS
WddmBridgeValidateAllocationInfo(
    _In_ CONST D3DDDI_ALLOCATIONINFO *Info)
{
    if ((Info->Flags.Value & ~0x3U) != 0 || ((Info->Flags.Value & 0x2U) != 0 && (Info->Flags.Value & 0x1U) == 0))
        return STATUS_INVALID_PARAMETER;
    if ((Info->Flags.Value & 0x2U) != 0)
        return STATUS_NOT_SUPPORTED;
    return STATUS_SUCCESS;
}

static NTSTATUS
WddmBridgeValidateAllocationInfo2(
    _Inout_ D3DDDI_ALLOCATIONINFO2 *Info)
{
    CONST ULONG_PTR *Tail = (CONST ULONG_PTR *)((CONST UCHAR *)Info + sizeof(*Info) - (6 * sizeof(ULONG_PTR)));
    UINT Index;

    if ((Info->Flags.Value & ~0x7U) != 0)
        return STATUS_INVALID_PARAMETER;
    for (Index = 1; Index < 6; ++Index)
    {
        if (Tail[Index] != 0)
            return STATUS_INVALID_PARAMETER;
    }
    if ((Info->Flags.Value & 0x4U) == 0 && Tail[0] != 0)
        return STATUS_INVALID_PARAMETER;
    if ((Info->Flags.Value & 0x2U) != 0 && (Info->Flags.Value & 0x1U) == 0)
        return STATUS_INVALID_PARAMETER;
    if ((Info->Flags.Value & 0x2U) != 0)
        return STATUS_NOT_SUPPORTED;

    /* This field is output-only.  Zero is the physical-addressing/common-prefix
     * result, not a fabricated mapping. Virtual-only inputs above stay gated
     * until dxgkrnl can return a real process GPU virtual address. */
    Info->GpuVirtualAddress = 0;
    return STATUS_SUCCESS;
}

static VOID
WddmBridgeScrubCreateAllocationOutputs(
    _Inout_ D3DKMT_CREATEALLOCATION *UserCreateAllocation,
    _Inout_updates_bytes_(AllocationCount * AllocationInfoStride) PVOID UserAllocationInfo,
    _In_ UINT AllocationCount,
    _In_ SIZE_T AllocationInfoStride,
    _In_ BOOLEAN UseAllocationInfo2,
    _In_ D3DKMT_HANDLE SafeResourceHandle)
{
    D3DKMT_HANDLE ZeroHandle = 0;
    D3DGPU_VIRTUAL_ADDRESS ZeroGpuVirtualAddress = 0;
    UINT Index;

    for (Index = 0; Index < AllocationCount; ++Index)
    {
        (VOID)WddmBridgeSafeCopyTo((PUCHAR)UserAllocationInfo + ((SIZE_T)Index * AllocationInfoStride), &ZeroHandle, sizeof(ZeroHandle));
        if (UseAllocationInfo2)
            (VOID)WddmBridgeSafeCopyTo((PUCHAR)UserAllocationInfo + ((SIZE_T)Index * AllocationInfoStride) + FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, GpuVirtualAddress), &ZeroGpuVirtualAddress, sizeof(ZeroGpuVirtualAddress));
    }
    (VOID)WddmBridgeSafeCopyTo((PUCHAR)UserCreateAllocation + FIELD_OFFSET(D3DKMT_CREATEALLOCATION, hResource), &SafeResourceHandle, sizeof(SafeResourceHandle));
    (VOID)WddmBridgeSafeCopyTo((PUCHAR)UserCreateAllocation + FIELD_OFFSET(D3DKMT_CREATEALLOCATION, hGlobalShare), &ZeroHandle, sizeof(ZeroHandle));
}

static NTSTATUS
WddmBridgeCreateAllocation(
    _Inout_ D3DKMT_CREATEALLOCATION *pData,
    _In_ BOOLEAN UseAllocationInfo2)
{
    typedef struct _WDDM_ALLOCATION_PRIVATE_CAPTURE { PVOID UserBuffer; PVOID OriginalBuffer; UINT Size; } *PWDDM_ALLOCATION_PRIVATE_CAPTURE;
    D3DKMT_CREATEALLOCATION Captured;
    D3DKMT_DESTROYALLOCATION DestroyAllocation;
    PVOID AllocationInfo = NULL;
    PVOID UserAllocationInfo;
    D3DKMT_HANDLE *CreatedHandles = NULL;
    PVOID *AllocationPrivateBuffers = NULL;
    PWDDM_ALLOCATION_PRIVATE_CAPTURE AllocationPrivateCapture = NULL;
    PVOID PrivateDriverData = NULL;
    PVOID PrivateRuntimeData = NULL;
    SIZE_T AllocationInfoSize;
    SIZE_T AllocationPrivateCaptureSize;
    SIZE_T CreatedHandlesSize;
    SIZE_T PointerArraySize;
    SIZE_T AllocationInfoStride;
    SIZE_T TotalPrivateSize = 0;
    ULONG_PTR Information = 0;
    D3DKMT_HANDLE InputDevice;
    D3DKMT_HANDLE InputResource;
    UINT InputAllocationCount;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;
    BOOLEAN IoctlSucceeded = FALSE;
    BOOLEAN InputCreatesResource;
    BOOLEAN StandardAllocation;
    UINT i;

    if (!pData)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WddmBridgeValidateCreateAllocationFlags(&Captured.Flags, &StandardAllocation);
    if (!NT_SUCCESS(Status))
        return Status;

    UserAllocationInfo = UseAllocationInfo2 ? (PVOID)Captured.pAllocationInfo2 : (PVOID)Captured.pAllocationInfo;
    InputDevice = Captured.hDevice;
    InputResource = Captured.hResource;
    InputAllocationCount = Captured.NumAllocations;
    InputCreatesResource = Captured.Flags.CreateResource != 0;

    if (Captured.NumAllocations == 0 ||
        Captured.NumAllocations > D3DKMT_BRIDGE_MAX_ALLOCATIONS ||
        UserAllocationInfo == NULL ||
        (InputCreatesResource && InputResource != 0))
    {
        return STATUS_INVALID_PARAMETER;
    }

    AllocationInfoStride = UseAllocationInfo2 ? sizeof(D3DDDI_ALLOCATIONINFO2) : sizeof(D3DDDI_ALLOCATIONINFO);
    Status = WddmBridgeSizeForCount(InputAllocationCount, AllocationInfoStride, &AllocationInfoSize);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WddmBridgeSizeForCount(InputAllocationCount, sizeof(*AllocationPrivateBuffers), &PointerArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSizeForCount(InputAllocationCount, sizeof(*AllocationPrivateCapture), &AllocationPrivateCaptureSize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSizeForCount(InputAllocationCount, sizeof(*CreatedHandles), &CreatedHandlesSize);
    if (!NT_SUCCESS(Status))
        return Status;

    AllocationInfo = ExAllocatePoolWithTag(NonPagedPool, AllocationInfoSize, TAG_WDDM_BRIDGE);
    if (AllocationInfo == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    AllocationPrivateBuffers = ExAllocatePoolWithTag(NonPagedPool, PointerArraySize, TAG_WDDM_BRIDGE);
    if (AllocationPrivateBuffers == NULL)
    {
        ExFreePoolWithTag(AllocationInfo, TAG_WDDM_BRIDGE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    AllocationPrivateCapture = ExAllocatePoolWithTag(NonPagedPool, AllocationPrivateCaptureSize, TAG_WDDM_BRIDGE);
    if (AllocationPrivateCapture == NULL)
    {
        ExFreePoolWithTag(AllocationPrivateBuffers, TAG_WDDM_BRIDGE);
        ExFreePoolWithTag(AllocationInfo, TAG_WDDM_BRIDGE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    CreatedHandles = ExAllocatePoolWithTag(NonPagedPool, CreatedHandlesSize, TAG_WDDM_BRIDGE);
    if (CreatedHandles == NULL)
    {
        ExFreePoolWithTag(AllocationPrivateCapture, TAG_WDDM_BRIDGE);
        ExFreePoolWithTag(AllocationPrivateBuffers, TAG_WDDM_BRIDGE);
        ExFreePoolWithTag(AllocationInfo, TAG_WDDM_BRIDGE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(AllocationPrivateBuffers, PointerArraySize);
    RtlZeroMemory(AllocationPrivateCapture, AllocationPrivateCaptureSize);
    RtlZeroMemory(CreatedHandles, CreatedHandlesSize);

    Status = WddmBridgeSafeCopyFrom(AllocationInfo, UserAllocationInfo, AllocationInfoSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = WddmBridgeSafeProbeForWrite(UserAllocationInfo, AllocationInfoSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATEALLOCATION, hResource), sizeof(Captured.hResource));
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATEALLOCATION, hGlobalShare), sizeof(Captured.hGlobalShare));
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    for (i = 0; i < InputAllocationCount; ++i)
    {
        Status = UseAllocationInfo2 ? WddmBridgeValidateAllocationInfo2(&((D3DDDI_ALLOCATIONINFO2 *)AllocationInfo)[i]) : WddmBridgeValidateAllocationInfo(&((D3DDDI_ALLOCATIONINFO *)AllocationInfo)[i]);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }

    if (StandardAllocation)
    {
        if (Captured.pStandardAllocation == NULL || Captured.PrivateDriverDataSize != 0)
        {
            Status = STATUS_INVALID_PARAMETER;
            goto Cleanup;
        }
        PrivateDriverData = ExAllocatePoolWithTag(NonPagedPool, sizeof(D3DKMT_CREATESTANDARDALLOCATION), TAG_WDDM_BRIDGE);
        if (PrivateDriverData == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Cleanup;
        }
        Status = WddmBridgeSafeCopyFrom(PrivateDriverData, Captured.pStandardAllocation, sizeof(D3DKMT_CREATESTANDARDALLOCATION));
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        if (((CONST D3DKMT_CREATESTANDARDALLOCATION *)PrivateDriverData)->Flags.Value != 0 ||
            ((CONST D3DKMT_CREATESTANDARDALLOCATION *)PrivateDriverData)->Type < D3DKMT_STANDARDALLOCATIONTYPE_EXISTINGHEAP ||
            ((CONST D3DKMT_CREATESTANDARDALLOCATION *)PrivateDriverData)->Type >= D3DKMT_STANDARDALLOCATIONTYPE_MAX ||
            Captured.NumAllocations != 1 || Captured.hResource != 0)
        {
            Status = STATUS_INVALID_PARAMETER;
            goto Cleanup;
        }
        Status = STATUS_NOT_SUPPORTED;
        goto Cleanup;
    }
    else if (Captured.PrivateDriverDataSize != 0)
    {
        if (Captured.pPrivateDriverData == NULL ||
            Captured.PrivateDriverDataSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES)
        {
            Status = STATUS_INVALID_PARAMETER;
            goto Cleanup;
        }

        PrivateDriverData = ExAllocatePoolWithTag(NonPagedPool, Captured.PrivateDriverDataSize, TAG_WDDM_BRIDGE);
        if (PrivateDriverData == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Cleanup;
        }

        Status = WddmBridgeSafeCopyFrom(PrivateDriverData, Captured.pPrivateDriverData, Captured.PrivateDriverDataSize);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        Captured.pPrivateDriverData = PrivateDriverData;
        TotalPrivateSize += Captured.PrivateDriverDataSize;
    }
    else
    {
        Captured.pPrivateDriverData = NULL;
    }

    if (Captured.PrivateRuntimeDataSize != 0)
    {
        if (Captured.pPrivateRuntimeData == NULL ||
            Captured.PrivateRuntimeDataSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES ||
            TotalPrivateSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES - Captured.PrivateRuntimeDataSize)
        {
            Status = STATUS_INVALID_PARAMETER;
            goto Cleanup;
        }

        PrivateRuntimeData = ExAllocatePoolWithTag(NonPagedPool, Captured.PrivateRuntimeDataSize, TAG_WDDM_BRIDGE);
        if (PrivateRuntimeData == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Cleanup;
        }

        Status = WddmBridgeSafeCopyFrom(PrivateRuntimeData, Captured.pPrivateRuntimeData, Captured.PrivateRuntimeDataSize);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        Captured.pPrivateRuntimeData = PrivateRuntimeData;
        TotalPrivateSize += Captured.PrivateRuntimeDataSize;
    }
    else
    {
        Captured.pPrivateRuntimeData = NULL;
    }

    for (i = 0; i < InputAllocationCount; ++i)
    {
        WDDM_BRIDGE_ALLOCATION_INFO_VIEW View;

        WddmBridgeReadAllocationInfo(AllocationInfo, UseAllocationInfo2, i, &View);
        AllocationPrivateCapture[i].UserBuffer = View.pPrivateDriverData;
        AllocationPrivateCapture[i].Size = View.PrivateDriverDataSize;

        if (View.PrivateDriverDataSize == 0)
        {
            WddmBridgeSetAllocationPrivateData(AllocationInfo, UseAllocationInfo2, i, NULL);
            continue;
        }

        if (View.pPrivateDriverData == NULL || View.PrivateDriverDataSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES || TotalPrivateSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES - View.PrivateDriverDataSize)
        {
            Status = STATUS_INVALID_PARAMETER;
            goto Cleanup;
        }

        AllocationPrivateBuffers[i] = ExAllocatePoolWithTag(NonPagedPool, View.PrivateDriverDataSize, TAG_WDDM_BRIDGE);
        if (AllocationPrivateBuffers[i] == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Cleanup;
        }

        Status = WddmBridgeSafeCopyFrom(AllocationPrivateBuffers[i], View.pPrivateDriverData, View.PrivateDriverDataSize);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        AllocationPrivateCapture[i].OriginalBuffer = ExAllocatePoolWithTag(NonPagedPool, View.PrivateDriverDataSize, TAG_WDDM_BRIDGE);
        if (AllocationPrivateCapture[i].OriginalBuffer == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Cleanup;
        }
        RtlCopyMemory(AllocationPrivateCapture[i].OriginalBuffer, AllocationPrivateBuffers[i], View.PrivateDriverDataSize);
        Status = WddmBridgeSafeProbeForWrite(AllocationPrivateCapture[i].UserBuffer, AllocationPrivateCapture[i].Size);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        WddmBridgeSetAllocationPrivateData(AllocationInfo, UseAllocationInfo2, i, AllocationPrivateBuffers[i]);
        TotalPrivateSize += View.PrivateDriverDataSize;
    }

    if (UseAllocationInfo2)
        Captured.pAllocationInfo2 = (D3DDDI_ALLOCATIONINFO2 *)AllocationInfo;
    else
        Captured.pAllocationInfo = (D3DDDI_ALLOCATIONINFO *)AllocationInfo;

    Status = WddmBridgeSendIoctlWithInformation(UseAllocationInfo2 ? IOCTL_D3DKMT_CREATEALLOCATION2 : IOCTL_D3DKMT_CREATEALLOCATION, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    IoctlSucceeded = TRUE;
    for (i = 0; i < InputAllocationCount; ++i)
    {
        WDDM_BRIDGE_ALLOCATION_INFO_VIEW View;

        WddmBridgeReadAllocationInfo(AllocationInfo, UseAllocationInfo2, i, &View);
        CreatedHandles[i] = View.hAllocation;
    }
    if (Information != sizeof(Captured) || Captured.NumAllocations != InputAllocationCount)
    {
        Status = STATUS_INFO_LENGTH_MISMATCH;
        goto Rollback;
    }

    for (i = 0; i < InputAllocationCount; ++i)
    {
        if (CreatedHandles[i] == 0)
        {
            Status = STATUS_INVALID_HANDLE;
            goto Rollback;
        }
    }

    if (Captured.hDevice != InputDevice || (InputCreatesResource && Captured.hResource == 0) || (!InputCreatesResource && Captured.hResource != InputResource))
    {
        Status = STATUS_INVALID_HANDLE;
        goto Rollback;
    }

    for (i = 0; NT_SUCCESS(Status) && i < InputAllocationCount; ++i)
    {
        if (AllocationPrivateCapture[i].Size != 0)
            Status = WddmBridgeSafeCopyTo(AllocationPrivateCapture[i].UserBuffer, AllocationPrivateBuffers[i], AllocationPrivateCapture[i].Size);
    }
    for (i = 0; NT_SUCCESS(Status) && i < InputAllocationCount; ++i)
        Status = WddmBridgeSafeCopyTo((PUCHAR)UserAllocationInfo + ((SIZE_T)i * AllocationInfoStride), &CreatedHandles[i], sizeof(CreatedHandles[i]));
    if (UseAllocationInfo2)
    {
        for (i = 0; NT_SUCCESS(Status) && i < InputAllocationCount; ++i)
        {
            D3DGPU_VIRTUAL_ADDRESS GpuVirtualAddress = ((D3DDDI_ALLOCATIONINFO2 *)AllocationInfo)[i].GpuVirtualAddress;

            Status = WddmBridgeSafeCopyTo((PUCHAR)UserAllocationInfo + ((SIZE_T)i * AllocationInfoStride) + FIELD_OFFSET(D3DDDI_ALLOCATIONINFO2, GpuVirtualAddress), &GpuVirtualAddress, sizeof(GpuVirtualAddress));
        }
    }
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATEALLOCATION, hResource), &Captured.hResource, sizeof(Captured.hResource));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATEALLOCATION, hGlobalShare), &Captured.hGlobalShare, sizeof(Captured.hGlobalShare));
    if (NT_SUCCESS(Status))
        goto Cleanup;

Rollback:
    if (IoctlSucceeded)
    {
        UINT CreatedHandleCount = 0;

        RtlZeroMemory(&DestroyAllocation, sizeof(DestroyAllocation));
        DestroyAllocation.hDevice = InputDevice;
        if (InputCreatesResource && Captured.hResource != 0)
        {
            DestroyAllocation.hResource = Captured.hResource;
            CleanupStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYALLOCATION, &DestroyAllocation, sizeof(DestroyAllocation), NULL, 0);
        }
        else
        {
            for (i = 0; i < InputAllocationCount; ++i)
            {
                if (CreatedHandles[i] != 0)
                    CreatedHandles[CreatedHandleCount++] = CreatedHandles[i];
            }
            DestroyAllocation.phAllocationList = CreatedHandles;
            DestroyAllocation.AllocationCount = CreatedHandleCount;
            CleanupStatus = CreatedHandleCount == 0 ? STATUS_SUCCESS : WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYALLOCATION, &DestroyAllocation, sizeof(DestroyAllocation), NULL, 0);
        }
        if (!NT_SUCCESS(CleanupStatus))
            DPRINT1("D3DKMTCreateAllocation: rollback failed with 0x%08lX\n", CleanupStatus);
        for (i = 0; i < InputAllocationCount; ++i)
        {
            if (AllocationPrivateCapture[i].OriginalBuffer != NULL)
                (VOID)WddmBridgeSafeCopyTo(AllocationPrivateCapture[i].UserBuffer, AllocationPrivateCapture[i].OriginalBuffer, AllocationPrivateCapture[i].Size);
        }
        WddmBridgeScrubCreateAllocationOutputs(pData, UserAllocationInfo, InputAllocationCount, AllocationInfoStride, UseAllocationInfo2, InputCreatesResource ? 0 : InputResource);
    }

Cleanup:
    if (AllocationPrivateBuffers != NULL)
    {
        for (i = 0; i < InputAllocationCount; ++i)
        {
            if (AllocationPrivateCapture != NULL && AllocationPrivateCapture[i].OriginalBuffer != NULL)
                ExFreePoolWithTag(AllocationPrivateCapture[i].OriginalBuffer, TAG_WDDM_BRIDGE);
            if (AllocationPrivateBuffers[i] != NULL)
                ExFreePoolWithTag(AllocationPrivateBuffers[i], TAG_WDDM_BRIDGE);
        }

        ExFreePoolWithTag(AllocationPrivateBuffers, TAG_WDDM_BRIDGE);
    }

    if (AllocationPrivateCapture != NULL)
        ExFreePoolWithTag(AllocationPrivateCapture, TAG_WDDM_BRIDGE);

    if (PrivateRuntimeData != NULL)
        ExFreePoolWithTag(PrivateRuntimeData, TAG_WDDM_BRIDGE);

    if (PrivateDriverData != NULL)
        ExFreePoolWithTag(PrivateDriverData, TAG_WDDM_BRIDGE);

    if (AllocationInfo != NULL)
        ExFreePoolWithTag(AllocationInfo, TAG_WDDM_BRIDGE);

    if (CreatedHandles != NULL)
        ExFreePoolWithTag(CreatedHandles, TAG_WDDM_BRIDGE);

    return Status;
}

NTSTATUS
APIENTRY
D3DKMTCreateAllocation(
    _Inout_ D3DKMT_CREATEALLOCATION *pData)
{
    return WddmBridgeCreateAllocation(pData, FALSE);
}

NTSTATUS
APIENTRY
D3DKMTCreateAllocation2(
    _Inout_ D3DKMT_CREATEALLOCATION *pData)
{
    return WddmBridgeCreateAllocation(pData, TRUE);
}

NTSTATUS
APIENTRY
D3DKMTDestroyAllocation(
    _In_ CONST D3DKMT_DESTROYALLOCATION *pData)
{
    D3DKMT_DESTROYALLOCATION Captured;
    D3DKMT_DESTROYALLOCATION2 DestroyAllocation;
    D3DKMT_HANDLE *AllocationList = NULL;
    SIZE_T AllocationListSize = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WddmBridgeCaptureArray(Captured.phAllocationList, Captured.AllocationCount, sizeof(*AllocationList), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&AllocationList, &AllocationListSize);
    if (!NT_SUCCESS(Status))
        return Status;

    /* The first form's tail padding overlaps the second form's flags. */
    DestroyAllocation.hDevice = Captured.hDevice;
    DestroyAllocation.hResource = Captured.hResource;
    DestroyAllocation.phAllocationList = AllocationList;
    DestroyAllocation.AllocationCount = Captured.AllocationCount;
    DestroyAllocation.Flags.Value = 0;
    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYALLOCATION, &DestroyAllocation, sizeof(DestroyAllocation), NULL, 0);
    if (AllocationList != NULL)
        ExFreePoolWithTag(AllocationList, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTDestroyAllocation2(
    _In_ CONST D3DKMT_DESTROYALLOCATION2 *pData)
{
    D3DKMT_DESTROYALLOCATION2 Captured;
    D3DKMT_DESTROYALLOCATION2 DestroyAllocation;
    D3DKMT_HANDLE *AllocationList = NULL;
    SIZE_T AllocationListSize = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hDevice == 0)
        return STATUS_INVALID_PARAMETER;
    if ((Captured.Flags.Value & ~0x3u) != 0)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeCaptureArray(Captured.phAllocationList, Captured.AllocationCount, sizeof(*AllocationList), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&AllocationList, &AllocationListSize);
    if (!NT_SUCCESS(Status))
        return Status;

    DestroyAllocation.hDevice = Captured.hDevice;
    DestroyAllocation.hResource = Captured.hResource;
    DestroyAllocation.phAllocationList = AllocationList;
    DestroyAllocation.AllocationCount = Captured.AllocationCount;
    DestroyAllocation.Flags = Captured.Flags;
    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYALLOCATION, &DestroyAllocation, sizeof(DestroyAllocation), NULL, 0);
    if (AllocationList != NULL)
        ExFreePoolWithTag(AllocationList, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTQueryResourceInfo(
    _Inout_ D3DKMT_QUERYRESOURCEINFO *pData)
{
    D3DKMT_QUERYRESOURCEINFO Captured;
    PVOID PrivateRuntimeData = NULL;
    PVOID UserPrivateRuntimeData;
    SIZE_T PrivateRuntimeDataSize = 0;
    UINT PrivateRuntimeDataCapacity;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    UserPrivateRuntimeData = Captured.pPrivateRuntimeData;
    PrivateRuntimeDataCapacity = UserPrivateRuntimeData != NULL ? Captured.PrivateRuntimeDataSize : 0;
    Captured.PrivateRuntimeDataSize = PrivateRuntimeDataCapacity;
    Status = WddmBridgeCaptureArray(UserPrivateRuntimeData, PrivateRuntimeDataCapacity, sizeof(UCHAR), D3DKMT_BRIDGE_MAX_PRIVATE_BYTES, TRUE, TRUE, &PrivateRuntimeData, &PrivateRuntimeDataSize);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.pPrivateRuntimeData = PrivateRuntimeData;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYRESOURCEINFO, PrivateRuntimeDataSize), sizeof(Captured.PrivateRuntimeDataSize));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYRESOURCEINFO, TotalPrivateDriverDataSize), sizeof(Captured.TotalPrivateDriverDataSize));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYRESOURCEINFO, ResourcePrivateDriverDataSize), sizeof(Captured.ResourcePrivateDriverDataSize));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYRESOURCEINFO, NumAllocations), sizeof(Captured.NumAllocations));
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_QUERYRESOURCEINFO, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(Captured))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status) && UserPrivateRuntimeData != NULL && Captured.PrivateRuntimeDataSize > PrivateRuntimeDataCapacity)
        Status = STATUS_INVALID_BUFFER_SIZE;
    if (NT_SUCCESS(Status) && UserPrivateRuntimeData != NULL && Captured.PrivateRuntimeDataSize != 0)
        Status = WddmBridgeSafeCopyTo(UserPrivateRuntimeData, PrivateRuntimeData, Captured.PrivateRuntimeDataSize);
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYRESOURCEINFO, PrivateRuntimeDataSize), &Captured.PrivateRuntimeDataSize, sizeof(Captured.PrivateRuntimeDataSize));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYRESOURCEINFO, TotalPrivateDriverDataSize), &Captured.TotalPrivateDriverDataSize, sizeof(Captured.TotalPrivateDriverDataSize));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYRESOURCEINFO, ResourcePrivateDriverDataSize), &Captured.ResourcePrivateDriverDataSize, sizeof(Captured.ResourcePrivateDriverDataSize));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYRESOURCEINFO, NumAllocations), &Captured.NumAllocations, sizeof(Captured.NumAllocations));

Cleanup:
    if (PrivateRuntimeData != NULL)
        ExFreePoolWithTag(PrivateRuntimeData, TAG_WDDM_BRIDGE);
    return Status;
}

/* Of a D3DDDI_OPENALLOCATIONINFO2 entry only the leading D3DDDI_OPENALLOCATIONINFO fields are read and written */
#define D3DKMT_BRIDGE_OPEN_ENTRY2_FIELDS FIELD_OFFSET(D3DDDI_OPENALLOCATIONINFO2, GpuVirtualAddress)

static NTSTATUS
D3dkmtBridgeCaptureOpenEntries2(
    _In_reads_opt_(Count) CONST D3DDDI_OPENALLOCATIONINFO2 *UserEntries,
    _In_ UINT Count,
    _Outptr_result_maybenull_ D3DDDI_OPENALLOCATIONINFO **OpenAllocationInfo)
{
    D3DDDI_OPENALLOCATIONINFO2 Entry;
    D3DDDI_OPENALLOCATIONINFO *Narrow;
    SIZE_T Size;
    NTSTATUS Status;
    UINT Index;

    *OpenAllocationInfo = NULL;
    if (Count == 0)
        return STATUS_SUCCESS;
    if (Count > D3DKMT_BRIDGE_MAX_ALLOCATIONS || UserEntries == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSizeForCount(Count, sizeof(*Narrow), &Size);
    if (!NT_SUCCESS(Status))
        return Status;
    Narrow = ExAllocatePoolWithTag(NonPagedPool, Size, TAG_WDDM_BRIDGE);
    if (Narrow == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (Index = 0; Index < Count; ++Index)
    {
        RtlZeroMemory(&Entry, sizeof(Entry));
        Status = WddmBridgeSafeCopyFrom(&Entry, &UserEntries[Index], D3DKMT_BRIDGE_OPEN_ENTRY2_FIELDS);
        if (NT_SUCCESS(Status))
            Status = WddmBridgeSafeProbeForWrite((PVOID)&UserEntries[Index], D3DKMT_BRIDGE_OPEN_ENTRY2_FIELDS);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Narrow, TAG_WDDM_BRIDGE);
            return Status;
        }
        Narrow[Index].hAllocation = Entry.hAllocation;
        Narrow[Index].pPrivateDriverData = Entry.pPrivateDriverData;
        Narrow[Index].PrivateDriverDataSize = Entry.PrivateDriverDataSize;
    }
    *OpenAllocationInfo = Narrow;
    return STATUS_SUCCESS;
}

static NTSTATUS
D3dkmtBridgeReturnOpenEntries(
    _Out_writes_bytes_(Count * EntrySize) PVOID UserEntries,
    _In_reads_(Count) CONST D3DDDI_OPENALLOCATIONINFO *OpenAllocationInfo,
    _In_ UINT Count,
    _In_ SIZE_T EntrySize)
{
    D3DDDI_OPENALLOCATIONINFO2 *UserEntries2 = UserEntries;
    D3DDDI_OPENALLOCATIONINFO2 Entry;
    NTSTATUS Status;
    UINT Index;

    ASSERT(Count != 0);
    ASSERT(OpenAllocationInfo != NULL);
    ASSERT(EntrySize == sizeof(D3DDDI_OPENALLOCATIONINFO) || EntrySize == sizeof(D3DDDI_OPENALLOCATIONINFO2));
    if (EntrySize == sizeof(D3DDDI_OPENALLOCATIONINFO))
        return WddmBridgeSafeCopyTo(UserEntries, OpenAllocationInfo, (SIZE_T)Count * EntrySize);
    for (Index = 0; Index < Count; ++Index)
    {
        RtlZeroMemory(&Entry, sizeof(Entry));
        Entry.hAllocation = OpenAllocationInfo[Index].hAllocation;
        Entry.pPrivateDriverData = OpenAllocationInfo[Index].pPrivateDriverData;
        Entry.PrivateDriverDataSize = OpenAllocationInfo[Index].PrivateDriverDataSize;
        /* TODO: report the GPU virtual address of an opened allocation that has one */
        Status = WddmBridgeSafeCopyTo(&UserEntries2[Index], &Entry, D3DKMT_BRIDGE_OPEN_ENTRY2_FIELDS);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
D3dkmtBridgeOpenResource(
    _Inout_ D3DKMT_OPENRESOURCE *pData,
    _In_ SIZE_T EntrySize)
{
    D3DKMT_OPENRESOURCE Captured;
    D3DDDI_OPENALLOCATIONINFO *OpenAllocationInfo = NULL;
    PVOID CapturedEntries = NULL;
    PVOID UserOpenAllocationInfo;
    PVOID PrivateRuntimeData = NULL;
    PVOID ResourcePrivateDriverData = NULL;
    PVOID TotalPrivateDriverData = NULL;
    PVOID UserPrivateRuntimeData;
    PVOID UserResourcePrivateDriverData;
    PVOID UserTotalPrivateDriverData;
    SIZE_T OpenAllocationInfoSize = 0;
    SIZE_T PrivateRuntimeDataSize = 0;
    SIZE_T ResourcePrivateDriverDataSize = 0;
    SIZE_T TotalPrivateDriverDataSize = 0;
    UINT AllocationCapacity;
    UINT PrivateRuntimeDataCapacity;
    UINT ResourcePrivateDriverDataCapacity;
    UINT TotalPrivateDriverDataCapacity;
    ULONG_PTR Information = 0;
    BOOLEAN KernelOpenSucceeded = FALSE;
    NTSTATUS Status;
    UINT Index;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    UserOpenAllocationInfo = Captured.pOpenAllocationInfo;
    UserPrivateRuntimeData = Captured.pPrivateRuntimeData;
    UserResourcePrivateDriverData = Captured.pResourcePrivateDriverData;
    UserTotalPrivateDriverData = Captured.pTotalPrivateDriverDataBuffer;
    AllocationCapacity = Captured.NumAllocations;
    PrivateRuntimeDataCapacity = Captured.PrivateRuntimeDataSize;
    ResourcePrivateDriverDataCapacity = Captured.ResourcePrivateDriverDataSize;
    TotalPrivateDriverDataCapacity = Captured.TotalPrivateDriverDataBufferSize;

    ASSERT(EntrySize == sizeof(D3DDDI_OPENALLOCATIONINFO) || EntrySize == sizeof(D3DDDI_OPENALLOCATIONINFO2));
    if (EntrySize == sizeof(D3DDDI_OPENALLOCATIONINFO2))
    {
        Status = D3dkmtBridgeCaptureOpenEntries2(UserOpenAllocationInfo, AllocationCapacity, &OpenAllocationInfo);
    }
    else
    {
        Status = WddmBridgeCaptureArray(UserOpenAllocationInfo, AllocationCapacity, EntrySize, D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, TRUE, &CapturedEntries, &OpenAllocationInfoSize);
        OpenAllocationInfo = CapturedEntries;
    }
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeCaptureArray(UserPrivateRuntimeData, PrivateRuntimeDataCapacity, sizeof(UCHAR), D3DKMT_BRIDGE_MAX_PRIVATE_BYTES, TRUE, TRUE, &PrivateRuntimeData, &PrivateRuntimeDataSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeCaptureArray(UserResourcePrivateDriverData, ResourcePrivateDriverDataCapacity, sizeof(UCHAR), D3DKMT_BRIDGE_MAX_PRIVATE_BYTES, TRUE, TRUE, &ResourcePrivateDriverData, &ResourcePrivateDriverDataSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeCaptureArray(UserTotalPrivateDriverData, TotalPrivateDriverDataCapacity, sizeof(UCHAR), D3DKMT_BRIDGE_MAX_PRIVATE_BYTES, TRUE, TRUE, &TotalPrivateDriverData, &TotalPrivateDriverDataSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Captured.pOpenAllocationInfo = OpenAllocationInfo;
    Captured.pPrivateRuntimeData = PrivateRuntimeData;
    Captured.pResourcePrivateDriverData = ResourcePrivateDriverData;
    Captured.pTotalPrivateDriverDataBuffer = TotalPrivateDriverData;
    Status = WddmBridgeSafeProbeForWrite(pData, sizeof(*pData));
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_OPENRESOURCE, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    KernelOpenSucceeded = TRUE;
    if (Information != sizeof(Captured))
    {
        Status = STATUS_INFO_LENGTH_MISMATCH;
        goto Cleanup;
    }
    if (Captured.NumAllocations > AllocationCapacity || Captured.PrivateRuntimeDataSize > PrivateRuntimeDataCapacity || Captured.ResourcePrivateDriverDataSize > ResourcePrivateDriverDataCapacity || Captured.TotalPrivateDriverDataBufferSize > TotalPrivateDriverDataCapacity)
    {
        Status = STATUS_INVALID_BUFFER_SIZE;
        goto Cleanup;
    }

    for (Index = 0; Index < Captured.NumAllocations; ++Index)
    {
        ULONG_PTR KernelBufferStart = (ULONG_PTR)TotalPrivateDriverData;
        ULONG_PTR KernelBufferEnd;
        ULONG_PTR KernelPrivateData = (ULONG_PTR)OpenAllocationInfo[Index].pPrivateDriverData;
        ULONG_PTR UserBufferStart = (ULONG_PTR)UserTotalPrivateDriverData;
        SIZE_T PrivateDataOffset;

        if (OpenAllocationInfo[Index].pPrivateDriverData == NULL)
        {
            if (OpenAllocationInfo[Index].PrivateDriverDataSize != 0)
            {
                Status = STATUS_INVALID_ADDRESS;
                goto Cleanup;
            }
            continue;
        }
        if (TotalPrivateDriverData == NULL || UserTotalPrivateDriverData == NULL || KernelBufferStart > (ULONG_PTR)-1 - Captured.TotalPrivateDriverDataBufferSize)
        {
            Status = STATUS_INVALID_ADDRESS;
            goto Cleanup;
        }
        KernelBufferEnd = KernelBufferStart + Captured.TotalPrivateDriverDataBufferSize;
        if (KernelPrivateData < KernelBufferStart || KernelPrivateData > KernelBufferEnd || OpenAllocationInfo[Index].PrivateDriverDataSize > KernelBufferEnd - KernelPrivateData)
        {
            Status = STATUS_INVALID_ADDRESS;
            goto Cleanup;
        }
        PrivateDataOffset = KernelPrivateData - KernelBufferStart;
        if (UserBufferStart > (ULONG_PTR)-1 - PrivateDataOffset)
        {
            Status = STATUS_INVALID_ADDRESS;
            goto Cleanup;
        }
        OpenAllocationInfo[Index].pPrivateDriverData = (PVOID)(UserBufferStart + PrivateDataOffset);
    }

    if (Captured.PrivateRuntimeDataSize != 0)
        Status = WddmBridgeSafeCopyTo(UserPrivateRuntimeData, PrivateRuntimeData, Captured.PrivateRuntimeDataSize);
    if (NT_SUCCESS(Status) && Captured.ResourcePrivateDriverDataSize != 0)
        Status = WddmBridgeSafeCopyTo(UserResourcePrivateDriverData, ResourcePrivateDriverData, Captured.ResourcePrivateDriverDataSize);
    if (NT_SUCCESS(Status) && Captured.TotalPrivateDriverDataBufferSize != 0)
        Status = WddmBridgeSafeCopyTo(UserTotalPrivateDriverData, TotalPrivateDriverData, Captured.TotalPrivateDriverDataBufferSize);
    if (NT_SUCCESS(Status) && Captured.NumAllocations != 0)
        Status = D3dkmtBridgeReturnOpenEntries(UserOpenAllocationInfo, OpenAllocationInfo, Captured.NumAllocations, EntrySize);
    if (NT_SUCCESS(Status))
    {
        Captured.pOpenAllocationInfo = UserOpenAllocationInfo;
        Captured.pPrivateRuntimeData = UserPrivateRuntimeData;
        Captured.pResourcePrivateDriverData = UserResourcePrivateDriverData;
        Captured.pTotalPrivateDriverDataBuffer = UserTotalPrivateDriverData;
        Status = WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured));
    }

Cleanup:
    if (KernelOpenSucceeded && !NT_SUCCESS(Status) && Captured.hResource != 0)
    {
        D3DKMT_DESTROYALLOCATION Rollback;
        NTSTATUS RollbackStatus;

        RtlZeroMemory(&Rollback, sizeof(Rollback));
        Rollback.hDevice = Captured.hDevice;
        Rollback.hResource = Captured.hResource;
        RollbackStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYALLOCATION, &Rollback, sizeof(Rollback), NULL, 0);
        if (!NT_SUCCESS(RollbackStatus))
            DPRINT1("D3DKMTOpenResource: rollback of resource 0x%08lx failed 0x%08lx\n", Captured.hResource, RollbackStatus);
    }
    if (TotalPrivateDriverData != NULL)
        ExFreePoolWithTag(TotalPrivateDriverData, TAG_WDDM_BRIDGE);
    if (ResourcePrivateDriverData != NULL)
        ExFreePoolWithTag(ResourcePrivateDriverData, TAG_WDDM_BRIDGE);
    if (PrivateRuntimeData != NULL)
        ExFreePoolWithTag(PrivateRuntimeData, TAG_WDDM_BRIDGE);
    if (OpenAllocationInfo != NULL && OpenAllocationInfo != CapturedEntries)
        ExFreePoolWithTag(OpenAllocationInfo, TAG_WDDM_BRIDGE);
    if (CapturedEntries != NULL)
        ExFreePoolWithTag(CapturedEntries, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTOpenResource(
    _Inout_ D3DKMT_OPENRESOURCE *pData)
{
    return D3dkmtBridgeOpenResource(pData, sizeof(D3DDDI_OPENALLOCATIONINFO));
}

NTSTATUS
APIENTRY
D3dkmtBridgeOpenResourceEntries2(
    _Inout_ D3DKMT_OPENRESOURCE *pData)
{
    return D3dkmtBridgeOpenResource(pData, sizeof(D3DDDI_OPENALLOCATIONINFO2));
}

#if defined(LIBERNT_WDDM_TARGET_LEVEL) && (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
NTSTATUS
APIENTRY
D3DKMTGetResourcePresentPrivateDriverData(
    _Inout_ D3DDDI_GETRESOURCEPRESENTPRIVATEDRIVERDATA *pData)
{
    D3DDDI_GETRESOURCEPRESENTPRIVATEDRIVERDATA Captured;
    PRXGK_GETRESOURCEPRESENTPRIVATE_PACKET Packet = NULL;
    PVOID UserPrivateDriverData;
    SIZE_T PacketSize;
    UINT Capacity;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    Capacity = Captured.PrivateDriverDataSize;
    UserPrivateDriverData = Captured.pPrivateDriverData;
    if (Captured.hResource == 0 ||
        Capacity > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES ||
        (Capacity != 0 && UserPrivateDriverData == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = WddmBridgeSizeAdd(sizeof(*Packet), Capacity, &PacketSize);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WddmBridgeSafeProbeForWrite(
                 (PUCHAR)pData +
                     FIELD_OFFSET(
                         D3DDDI_GETRESOURCEPRESENTPRIVATEDRIVERDATA,
                         PrivateDriverDataSize),
                 sizeof(Captured.PrivateDriverDataSize));
    if (NT_SUCCESS(Status) && Capacity != 0)
    {
        Status = WddmBridgeSafeProbeForWrite(
                     UserPrivateDriverData,
                     Capacity);
    }
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);

    Packet = ExAllocatePoolWithTag(
                 NonPagedPool,
                 PacketSize,
                 TAG_WDDM_BRIDGE);
    if (Packet == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Packet, PacketSize);
    Packet->Size = (ULONG)PacketSize;
    Packet->Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet->ResourceHandle = Captured.hResource;
    Packet->PrivateDriverDataSize = Capacity;
    Packet->PrivateDriverDataOffset =
        Capacity != 0 ? sizeof(*Packet) : 0;

    Status = WddmBridgeSendIoctlWithInformation(
                 IOCTL_D3DKMT_GETRESOURCEPRESENTPRIVATEDRIVERDATA,
                 Packet,
                 (ULONG)PacketSize,
                 Packet,
                 (ULONG)PacketSize,
                 &Information);
    if ((NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW) &&
        Information != PacketSize)
    {
        Status = STATUS_INFO_LENGTH_MISMATCH;
    }

    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW)
    {
        NTSTATUS CopyStatus;

        CopyStatus = WddmBridgeSafeCopyTo(
                         (PUCHAR)pData +
                             FIELD_OFFSET(
                                 D3DDDI_GETRESOURCEPRESENTPRIVATEDRIVERDATA,
                                 PrivateDriverDataSize),
                         &Packet->PrivateDriverDataSize,
                         sizeof(Packet->PrivateDriverDataSize));
        if (!NT_SUCCESS(CopyStatus))
        {
            Status = WddmBridgeRejectBadBuffer(CopyStatus);
        }
        else if (Status == STATUS_BUFFER_OVERFLOW)
        {
            Status = STATUS_INVALID_BUFFER_SIZE;
        }
        else if (Packet->PrivateDriverDataSize > Capacity)
        {
            Status = STATUS_INFO_LENGTH_MISMATCH;
        }
        else if (Packet->PrivateDriverDataSize != 0)
        {
            Status = WddmBridgeSafeCopyTo(
                         UserPrivateDriverData,
                         (PUCHAR)Packet +
                             Packet->PrivateDriverDataOffset,
                         Packet->PrivateDriverDataSize);
            Status = WddmBridgeRejectBadBuffer(Status);
        }
    }

    ExFreePoolWithTag(Packet, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTInvalidateCache(
    _In_ CONST D3DKMT_INVALIDATECACHE *pData)
{
    D3DKMT_INVALIDATECACHE Captured;
    RXGK_INVALIDATECACHE_PACKET Packet;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hDevice == 0 ||
        Captured.hAllocation == 0 ||
        Captured.Length == 0 ||
        Captured.Offset > (D3DKMT_SIZE_T)-1 - Captured.Length)
    {
        return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = sizeof(Packet);
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.DeviceHandle = Captured.hDevice;
    Packet.AllocationHandle = Captured.hAllocation;
    Packet.Offset = Captured.Offset;
    Packet.Length = Captured.Length;

    return WddmBridgeSendIoctl(
               IOCTL_D3DKMT_INVALIDATECACHE,
               &Packet,
               sizeof(Packet),
               NULL,
               0);
}
#endif

NTSTATUS
APIENTRY
D3DKMTGetSharedPrimaryHandle(
    _Inout_ D3DKMT_GETSHAREDPRIMARYHANDLE *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_GETSHAREDPRIMARYHANDLE, pData, sizeof(*pData), TRUE);
}

/* ---- Rendering ----------------------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTRender(
    _Inout_ D3DKMT_RENDER *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_RENDER, pData, sizeof(*pData), TRUE);
}

NTSTATUS
APIENTRY
D3DKMTPresent(
    _Inout_ D3DKMT_PRESENT *pData)
{
    D3DKMT_PRESENT Captured;
    const ULONG PresentSize = RXGK_D3DKMT_PRESENT_WIRE_SIZE;
    CONST RECT *UserSubRects;
    RECT *CapturedSubRects = NULL;
    D3DKMT_PRESENT_RGNS *UserRegions;
    D3DKMT_PRESENT_RGNS Regions = { 0 };
    D3DKMT_MOVE_RECT *Moves = NULL;
    SIZE_T SubRectBytes = 0;
    SIZE_T MoveBytes = 0;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(&Captured, sizeof(Captured));
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, PresentSize);
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    UserRegions = Captured.pPresentRegions;
    if (UserRegions != NULL)
    {
        Status = WddmBridgeSafeCopyFrom(&Regions, UserRegions, sizeof(Regions));
        if (NT_SUCCESS(Status))
        {
            Status = WddmBridgeCaptureArray(Regions.pMoveRects, Regions.MoveRectCount, sizeof(Moves[0]),
                                            D3DKMT_BRIDGE_MAX_PRESENT_SUBRECTS, TRUE, FALSE, (PVOID *)&Moves, &MoveBytes);
        }
        if (!NT_SUCCESS(Status))
            return WddmBridgeRejectBadBuffer(Status);
    }
    /* TODO: the dirty rectangles of the present regions; the sub rectangles are used alone */
    Regions.DirtyRectCount = 0;
    Regions.pDirtyRects = NULL;
    Regions.pMoveRects = Moves;
    Captured.pPresentRegions = Moves != NULL ? &Regions : NULL;

    UserSubRects = Captured.pSrcSubRects;
    Status = WddmBridgeCaptureArray(
                 UserSubRects,
                 Captured.SubRectCnt,
                 sizeof(CapturedSubRects[0]),
                 D3DKMT_BRIDGE_MAX_PRESENT_SUBRECTS,
                 TRUE,
                 FALSE,
                 (PVOID *)&CapturedSubRects,
                 &SubRectBytes);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    if (Captured.SubRectCnt == 0 && UserSubRects != NULL)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Cleanup;
    }

    Captured.pSrcSubRects = CapturedSubRects;
    Status = WddmBridgeSafeProbeForWrite(pData, PresentSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeSendIoctlWithInformation(
                 IOCTL_D3DKMT_PRESENT,
                 &Captured,
                 PresentSize,
                 &Captured,
                 PresentSize,
                 &Information);
    if (NT_SUCCESS(Status) && Information != PresentSize)
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status))
    {
        Captured.pSrcSubRects = UserSubRects;
        Captured.pPresentRegions = UserRegions;
        Status = WddmBridgeSafeCopyTo(pData, &Captured, PresentSize);
    }

Cleanup:
    if (Moves != NULL)
        ExFreePoolWithTag(Moves, TAG_WDDM_BRIDGE);
    if (CapturedSubRects != NULL)
        ExFreePoolWithTag(CapturedSubRects, TAG_WDDM_BRIDGE);
    return WddmBridgeRejectBadBuffer(Status);
}

NTSTATUS
APIENTRY
D3DKMTPresentWithOverlays(
    _In_ const RXGK_PRESENT_OVERLAYS *Overlays,
    _In_ const D3DKMT_PRESENT *Present)
{
    struct
    {
        RXGK_PRESENT_OVERLAYS Header;
        UCHAR Present[RXGK_D3DKMT_PRESENT_WIRE_SIZE];
    } *Request;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (Overlays == NULL || Present == NULL || Present->SubRectCnt != 0 ||
        Present->pSrcSubRects != NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), TAG_WDDM_BRIDGE);
    if (Request == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(&Request->Header, Overlays, sizeof(Request->Header));
    RtlCopyMemory(Request->Present, Present, sizeof(Request->Present));
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_PRESENTOVERLAYS,
                                                Request, sizeof(*Request),
                                                Request, sizeof(*Request),
                                                &Information);
    ExFreePoolWithTag(Request, TAG_WDDM_BRIDGE);
    return Status;
}

/* ---- Memory locking ------------------------------------------------------ */

NTSTATUS
APIENTRY
D3DKMTLock(
    _Inout_ D3DKMT_LOCK *pData)
{
    D3DKMT_LOCK Captured;
    D3DKMT_UNLOCK Unlock;
    D3DKMT_HANDLE AllocationHandle;
    UINT *Pages = NULL;
    CONST UINT *UserPages;
    SIZE_T PagesSize = 0;
    ULONG_PTR Information = 0;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    UserPages = Captured.pPages;
    Status = WddmBridgeCaptureArray(Captured.pPages, Captured.NumPages, sizeof(*Pages), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&Pages, &PagesSize);
    if (!NT_SUCCESS(Status))
        return Status;
    Captured.pPages = Pages;
    Captured.pData = NULL;
    Captured.GpuVirtualAddress = 0;
    Status = WddmBridgeSafeProbeForWrite(pData, sizeof(*pData));
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_LOCK, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    if (Information != sizeof(Captured))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    else if (Captured.pData == NULL || WddmBridgeIsKernelPointerForUser(Captured.pData))
        Status = STATUS_INVALID_ADDRESS;
    else
    {
        Captured.pPages = UserPages;
        Status = WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured));
    }

    if (!NT_SUCCESS(Status) && Captured.pData != NULL)
    {
        AllocationHandle = Captured.hAllocation;
        Unlock.hDevice = Captured.hDevice;
        Unlock.NumAllocations = 1;
        Unlock.phAllocations = &AllocationHandle;
        CleanupStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_UNLOCK, &Unlock, sizeof(Unlock), NULL, 0);
        if (!NT_SUCCESS(CleanupStatus))
            DPRINT1("D3DKMTLock: rollback of allocation 0x%X failed with 0x%08lX\n", Captured.hAllocation, CleanupStatus);
    }

Cleanup:
    if (Pages != NULL)
        ExFreePoolWithTag(Pages, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTLock2(
    _Inout_ D3DKMT_LOCK2 *pData)
{
    D3DKMT_LOCK2 Captured;
    D3DKMT_LOCK Lock;
    D3DKMT_UNLOCK Unlock;
    D3DKMT_HANDLE AllocationHandle;
    ULONG_PTR Information = 0;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hDevice == 0 || Captured.hAllocation == 0)
        return STATUS_INVALID_PARAMETER;
    if (Captured.Flags.Value != 0)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_LOCK2, pData), sizeof(Captured.pData));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Lock, sizeof(Lock));
    Lock.hDevice = Captured.hDevice;
    Lock.hAllocation = Captured.hAllocation;
    Lock.Flags.LockEntire = 1;
    Lock.Flags.IgnoreSync = 1;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_LOCK2, &Lock, sizeof(Lock), &Lock, sizeof(Lock), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Lock))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    else if (Lock.pData == NULL || WddmBridgeIsKernelPointerForUser(Lock.pData))
        Status = STATUS_INVALID_ADDRESS;
    else
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_LOCK2, pData), &Lock.pData, sizeof(Lock.pData));

    if (!NT_SUCCESS(Status))
    {
        AllocationHandle = Captured.hAllocation;
        Unlock.hDevice = Captured.hDevice;
        Unlock.NumAllocations = 1;
        Unlock.phAllocations = &AllocationHandle;
        CleanupStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_UNLOCK, &Unlock, sizeof(Unlock), NULL, 0);
        if (!NT_SUCCESS(CleanupStatus))
            DPRINT1("D3DKMTLock2: rollback of allocation 0x%X failed with 0x%08lX\n", Captured.hAllocation, CleanupStatus);
    }
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTUnlock(
    _In_ CONST D3DKMT_UNLOCK *pData)
{
    D3DKMT_UNLOCK Captured;
    D3DKMT_HANDLE *AllocationList = NULL;
    SIZE_T AllocationListSize = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeCaptureArray(Captured.phAllocations, Captured.NumAllocations, sizeof(*AllocationList), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&AllocationList, &AllocationListSize);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.phAllocations = AllocationList;
    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_UNLOCK, &Captured, sizeof(Captured), NULL, 0);
    if (AllocationList != NULL)
        ExFreePoolWithTag(AllocationList, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTUnlock2(
    _In_ CONST D3DKMT_UNLOCK2 *pData)
{
    D3DKMT_UNLOCK2 Captured;
    D3DKMT_UNLOCK Unlock;
    D3DKMT_HANDLE AllocationHandle;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hDevice == 0 || Captured.hAllocation == 0)
        return STATUS_INVALID_PARAMETER;

    AllocationHandle = Captured.hAllocation;
    Unlock.hDevice = Captured.hDevice;
    Unlock.NumAllocations = 1;
    Unlock.phAllocations = &AllocationHandle;
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_UNLOCK, &Unlock, sizeof(Unlock), NULL, 0);
}

/* ---- Synchronisation objects --------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTWaitForSynchronizationObject(
    _In_ CONST D3DKMT_WAITFORSYNCHRONIZATIONOBJECT *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_WAITFORSYNCHRONIZATIONOBJECT, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTSignalSynchronizationObject(
    _In_ CONST D3DKMT_SIGNALSYNCHRONIZATIONOBJECT *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECT, (PVOID)pData, sizeof(*pData), FALSE);
}

/* ---- Display mode management --------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTGetDisplayModeList(
    _Inout_ D3DKMT_GETDISPLAYMODELIST *pData)
{
    D3DKMT_GETDISPLAYMODELIST Captured;
    D3DKMT_DISPLAYMODE *ModeList = NULL;
    D3DKMT_DISPLAYMODE *UserModeList;
    SIZE_T ModeListSize = 0;
    UINT Capacity;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    UserModeList = Captured.pModeList;
    Capacity = Captured.ModeCount;
    if (UserModeList != NULL && Capacity != 0)
    {
        Status = WddmBridgeCaptureArray(UserModeList, Capacity, sizeof(*ModeList), D3DKMT_BRIDGE_MAX_ALLOCATIONS, FALSE, TRUE, (PVOID *)&ModeList, &ModeListSize);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Captured.pModeList = ModeList;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_GETDISPLAYMODELIST, ModeCount), sizeof(Captured.ModeCount));
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_GETDISPLAYMODELIST, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (Status == STATUS_BUFFER_OVERFLOW)
        Status = STATUS_BUFFER_TOO_SMALL;
    if ((NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL) && Information != sizeof(Captured))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status) && Captured.ModeCount > Capacity && ModeList != NULL)
        Status = STATUS_INVALID_BUFFER_SIZE;
    if (NT_SUCCESS(Status) && Captured.ModeCount != 0 && ModeList != NULL)
        Status = WddmBridgeSafeCopyTo(UserModeList, ModeList, (SIZE_T)Captured.ModeCount * sizeof(*ModeList));
    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL)
    {
        NTSTATUS CopyStatus = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_GETDISPLAYMODELIST, ModeCount), &Captured.ModeCount, sizeof(Captured.ModeCount));
        if (!NT_SUCCESS(CopyStatus))
            Status = CopyStatus;
    }

Cleanup:
    if (ModeList != NULL)
        ExFreePoolWithTag(ModeList, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTSetDisplayMode(
    _In_ CONST D3DKMT_SETDISPLAYMODE *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SETDISPLAYMODE, (PVOID)pData, sizeof(*pData), FALSE);
}

/* ---- Context management -------------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTCreateContext(
    _Inout_ D3DKMT_CREATECONTEXT *pData)
{
    D3DKMT_CREATECONTEXT Captured;
    D3DKMT_DESTROYCONTEXT DestroyContext;
    PVOID PrivateDriverData = NULL;
    PVOID UserPrivateDriverData;
    SIZE_T PrivateDriverDataSize = 0;
    ULONG_PTR Information = 0;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    UserPrivateDriverData = Captured.pPrivateDriverData;
    Status = WddmBridgeCaptureArray(UserPrivateDriverData, Captured.PrivateDriverDataSize, sizeof(UCHAR), D3DKMT_BRIDGE_MAX_PRIVATE_BYTES, TRUE, FALSE, &PrivateDriverData, &PrivateDriverDataSize);
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.pPrivateDriverData = PrivateDriverData;
    Captured.hContext = 0;
    Captured.pCommandBuffer = NULL;
    Captured.CommandBufferSize = 0;
    Captured.pAllocationList = NULL;
    Captured.AllocationListSize = 0;
    Captured.pPatchLocationList = NULL;
    Captured.PatchLocationListSize = 0;
    Captured.CommandBuffer = 0;
    Status = WddmBridgeSafeProbeForWrite(pData, sizeof(*pData));
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_CREATECONTEXT, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    if (Information != sizeof(Captured) || Captured.hContext == 0)
        Status = Information != sizeof(Captured) ? STATUS_INFO_LENGTH_MISMATCH : STATUS_INVALID_HANDLE;
    else if (WddmBridgeIsKernelPointerForUser(Captured.pCommandBuffer) || WddmBridgeIsKernelPointerForUser(Captured.pAllocationList) || WddmBridgeIsKernelPointerForUser(Captured.pPatchLocationList))
        Status = STATUS_INVALID_ADDRESS;
    else
    {
        Captured.pPrivateDriverData = UserPrivateDriverData;
        Status = WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured));
    }

    if (!NT_SUCCESS(Status) && Captured.hContext != 0)
    {
        DestroyContext.hContext = Captured.hContext;
        CleanupStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYCONTEXT, &DestroyContext, sizeof(DestroyContext), NULL, 0);
        if (!NT_SUCCESS(CleanupStatus))
            DPRINT1("D3DKMTCreateContext: rollback of context 0x%X failed with 0x%08lX\n", Captured.hContext, CleanupStatus);
    }

Cleanup:
    if (PrivateDriverData != NULL)
        ExFreePoolWithTag(PrivateDriverData, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTDestroyContext(
    _In_ CONST D3DKMT_DESTROYCONTEXT *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_DESTROYCONTEXT, (PVOID)pData, sizeof(*pData), FALSE);
}

/* ---- Synchronisation object management ----------------------------------- */

NTSTATUS
APIENTRY
D3DKMTCreateSynchronizationObject(
    _Inout_ D3DKMT_CREATESYNCHRONIZATIONOBJECT *pData)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT Captured;
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT DestroySync;
    ULONG_PTR Information = 0;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite(pData, sizeof(*pData));
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.hSyncObject = 0;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_CREATESYNCHRONIZATIONOBJECT, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Captured) || Captured.hSyncObject == 0)
        Status = Information != sizeof(Captured) ? STATUS_INFO_LENGTH_MISMATCH : STATUS_INVALID_HANDLE;
    else
        Status = WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured));

    if (!NT_SUCCESS(Status) && Captured.hSyncObject != 0)
    {
        DestroySync.hSyncObject = Captured.hSyncObject;
        CleanupStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYSYNCHRONIZATIONOBJECT, &DestroySync, sizeof(DestroySync), NULL, 0);
        if (!NT_SUCCESS(CleanupStatus))
            DPRINT1("D3DKMTCreateSynchronizationObject: rollback of sync object 0x%X failed with 0x%08lX\n", Captured.hSyncObject, CleanupStatus);
    }
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTDestroySynchronizationObject(
    _In_ CONST D3DKMT_DESTROYSYNCHRONIZATIONOBJECT *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_DESTROYSYNCHRONIZATIONOBJECT, (PVOID)pData, sizeof(*pData), FALSE);
}

/* ---- Escape -------------------------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTEscape(
    _In_ CONST D3DKMT_ESCAPE *pData)
{
    D3DKMT_ESCAPE Captured;
    PVOID PrivateDriverData = NULL;
    PVOID UserPrivateDriverData;
    SIZE_T PrivateDriverDataSize = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    UserPrivateDriverData = Captured.pPrivateDriverData;
    Status = WddmBridgeCaptureArray(UserPrivateDriverData, Captured.PrivateDriverDataSize, sizeof(UCHAR), D3DKMT_BRIDGE_MAX_PRIVATE_BYTES, TRUE, FALSE, &PrivateDriverData, &PrivateDriverDataSize);
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.pPrivateDriverData = PrivateDriverData;
    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_ESCAPE, &Captured, sizeof(Captured), NULL, 0);
    if (NT_SUCCESS(Status) && PrivateDriverData != NULL)
        Status = WddmBridgeSafeCopyTo(UserPrivateDriverData, PrivateDriverData, PrivateDriverDataSize);
    if (PrivateDriverData != NULL)
        ExFreePoolWithTag(PrivateDriverData, TAG_WDDM_BRIDGE);
    return Status;
}

/* ---- VidPn source ownership ---------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTSetVidPnSourceOwner(
    _In_ CONST D3DKMT_SETVIDPNSOURCEOWNER *pData)
{
    D3DKMT_SETVIDPNSOURCEOWNER Captured;
    D3DKMT_VIDPNSOURCEOWNER_TYPE *OwnerTypes = NULL;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID *SourceIds = NULL;
    SIZE_T OwnerTypesSize = 0;
    SIZE_T SourceIdsSize = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    /* A zero count is a release-all request; the arrays are then ignored. */
    if (Captured.VidPnSourceCount > D3DKMT_BRIDGE_MAX_ALLOCATIONS ||
        (Captured.VidPnSourceCount != 0 && (Captured.pType == NULL || Captured.pVidPnSourceId == NULL)))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Captured.VidPnSourceCount != 0 && Captured.pType != NULL && Captured.pVidPnSourceId != NULL)
    {
        Status = WddmBridgeCaptureArray(Captured.pType, Captured.VidPnSourceCount, sizeof(*OwnerTypes), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&OwnerTypes, &OwnerTypesSize);
        Status = WddmBridgeRejectBadBuffer(Status);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        Status = WddmBridgeCaptureArray(Captured.pVidPnSourceId, Captured.VidPnSourceCount, sizeof(*SourceIds), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&SourceIds, &SourceIdsSize);
        Status = WddmBridgeRejectBadBuffer(Status);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        Captured.pType = OwnerTypes;
        Captured.pVidPnSourceId = SourceIds;
    }
    else
    {
        Captured.pType = NULL;
        Captured.pVidPnSourceId = NULL;
    }

    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_SETVIDPNSOURCEOWNER, &Captured, sizeof(Captured), NULL, 0);

Cleanup:
    if (SourceIds != NULL)
        ExFreePoolWithTag(SourceIds, TAG_WDDM_BRIDGE);
    if (OwnerTypes != NULL)
        ExFreePoolWithTag(OwnerTypes, TAG_WDDM_BRIDGE);
    return Status;
}

/* ---- Device state -------------------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTGetDeviceState(
    _Inout_ D3DKMT_GETDEVICESTATE *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_GETDEVICESTATE, pData, sizeof(*pData), TRUE);
}

/* ---- Additional D3DKMT operations ---------------------------------------- */
/* These cover the remaining SSDT entries not yet bridged above.              */

/* WDDM 1.2 additions */
#define IOCTL_D3DKMT_ENUMADAPTERS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x100, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_ENUMADAPTERS2 \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x101, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_OPENADAPTERFROMLUID \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x102, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_OFFERALLOCATIONS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1B0, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_RECLAIMALLOCATIONS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1B1, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SETVIDPNSOURCEOWNER1 \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1B2, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SETVIDPNSOURCEOWNER2 \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1B7, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_WAITFORVERTICALBLANKEVENT2 \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1B3, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CREATESYNCHRONIZATIONOBJECT2 \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1B4, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_WAITFORSYNCHRONIZATIONOBJECT2 \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1B5, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2 \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1B6, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_OPENSYNCHRONIZATIONOBJECT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1B8, METHOD_BUFFERED, FILE_ANY_ACCESS)

/* WDDM 2.0 residency / paging queue / video memory */
#define IOCTL_D3DKMT_MAKERESIDENT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x180, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_EVICT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x181, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CREATEPAGINGQUEUE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x186, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_DESTROYPAGINGQUEUE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x187, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_QUERYVIDEOMEMORYINFO \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x188, METHOD_BUFFERED, FILE_ANY_ACCESS)

/* WDDM 2.0 GPU virtual addressing */
#define IOCTL_D3DKMT_MAPGPUVIRTUALADDRESS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x182, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_RESERVEGPUVIRTUALADDRESS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x183, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_FREEGPUVIRTUALADDRESS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x184, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_UPDATEGPUVIRTUALADDRESS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x185, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x189, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1B9, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1BA, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1BB, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x18A, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define IOCTL_D3DKMT_CHECKMONITORPOWERSTATE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x168, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CHECKVIDPNEXCLUSIVEOWNERSHIP \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x165, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CHECKOCCLUSION \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x169, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CHECKEXCLUSIVEOWNERSHIP \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x16A, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CREATEOVERLAY \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1A0, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_DESTROYOVERLAY \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1A1, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_FLIPOVERLAY \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1A2, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_UPDATEOVERLAY \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1A3, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETOVERLAYSTATE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x1A4, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_CHECKSHAREDRESOURCEACCESS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x164, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETCONTEXTSCHEDULINGPRIORITY \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x126, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SETCONTEXTSCHEDULINGPRIORITY \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x125, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETMULTISAMPLEMETHODLIST \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x16F, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETPRESENTHISTORY \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x142, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETRUNTIMEDATA \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x171, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETSCANLINE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x167, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_INVALIDATEACTIVEVIDPN \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x178, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_POLLDISPLAYCHILDREN \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x179, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_QUERYALLOCATIONRESIDENCY \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x163, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_QUERYSTATISTICS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x172, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_RELEASEPROCESSVIDPNSOURCEOWNERS \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x16C, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SETALLOCATIONPRIORITY \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x162, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_GETALLOCATIONPRIORITY \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x18D, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SETDISPLAYPRIVATEDRIVERFORMAT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x177, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SETGAMMARAMP \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x16E, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_SETQUEUEDLIMIT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x16D, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_WAITFORIDLE \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x16B, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_D3DKMT_WAITFORVERTICALBLANKEVENT \
    CTL_CODE(DXGKRNL_DEVICE_TYPE, 0x166, METHOD_BUFFERED, FILE_ANY_ACCESS)

NTSTATUS
APIENTRY
D3DKMTCheckMonitorPowerState(
    _In_ CONST D3DKMT_CHECKMONITORPOWERSTATE *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_CHECKMONITORPOWERSTATE, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTCheckOcclusion(
    _In_ CONST D3DKMT_CHECKOCCLUSION *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_CHECKOCCLUSION, (PVOID)pData, sizeof(*pData), FALSE);
}

BOOLEAN
WddmBridgeCheckExclusiveOwnership(VOID)
{
    ULONG Owned = 0;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_CHECKEXCLUSIVEOWNERSHIP, NULL, 0, &Owned, sizeof(Owned), &Information);
    if (!NT_SUCCESS(Status) || Information != sizeof(Owned))
        return FALSE;
    ASSERT(Owned <= 1);
    return Owned != 0;
}

NTSTATUS
APIENTRY
D3DKMTCreateOverlay(
    _Inout_ D3DKMT_CREATEOVERLAY *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_CREATEOVERLAY, pData, sizeof(*pData), TRUE);
}

NTSTATUS
APIENTRY
D3DKMTDestroyOverlay(
    _In_ CONST D3DKMT_DESTROYOVERLAY *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_DESTROYOVERLAY, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTFlipOverlay(
    _In_ CONST D3DKMT_FLIPOVERLAY *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_FLIPOVERLAY, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTUpdateOverlay(
    _In_ CONST D3DKMT_UPDATEOVERLAY *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_UPDATEOVERLAY, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTCheckSharedResourceAccess(
    _In_ CONST D3DKMT_CHECKSHAREDRESOURCEACCESS *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_CHECKSHAREDRESOURCEACCESS, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTGetOverlayState(
    _Inout_ D3DKMT_GETOVERLAYSTATE *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_GETOVERLAYSTATE, pData, sizeof(*pData), TRUE);
}

NTSTATUS
APIENTRY
D3DKMTGetContextSchedulingPriority(
    _Inout_ D3DKMT_GETCONTEXTSCHEDULINGPRIORITY *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_GETCONTEXTSCHEDULINGPRIORITY, pData, sizeof(*pData), TRUE);
}

NTSTATUS
APIENTRY
D3DKMTSetContextSchedulingPriority(
    _In_ CONST D3DKMT_SETCONTEXTSCHEDULINGPRIORITY *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SETCONTEXTSCHEDULINGPRIORITY, (PVOID)pData, sizeof(*pData), FALSE);
}

#if (LIBERNT_WDDM_TARGET_LEVEL >= 1300)
NTSTATUS
APIENTRY
D3DKMTSetContextInProcessSchedulingPriority(
    _In_ CONST D3DKMT_SETCONTEXTINPROCESSSCHEDULINGPRIORITY *pData)
{
    D3DKMT_SETCONTEXTINPROCESSSCHEDULINGPRIORITY Captured;
    RXGK_CONTEXTINPROCESSPRIORITY_PACKET Packet;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = RXGK_CONTEXTINPROCESSPRIORITY_PACKET_V1_SIZE;
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.ContextHandle = Captured.hContext;
    Packet.Priority = Captured.Priority;

    return WddmBridgeSendIoctl(
               IOCTL_D3DKMT_SETCONTEXTINPROCESSPRIORITY,
               &Packet,
               sizeof(Packet),
               NULL,
               0);
}

NTSTATUS
APIENTRY
D3DKMTGetContextInProcessSchedulingPriority(
    _Inout_ D3DKMT_GETCONTEXTINPROCESSSCHEDULINGPRIORITY *pData)
{
    D3DKMT_GETCONTEXTINPROCESSSCHEDULINGPRIORITY Captured;
    RXGK_CONTEXTINPROCESSPRIORITY_PACKET Packet;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite(
                 (PUCHAR)pData +
                     FIELD_OFFSET(
                         D3DKMT_GETCONTEXTINPROCESSSCHEDULINGPRIORITY,
                         Priority),
                 sizeof(Captured.Priority));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = RXGK_CONTEXTINPROCESSPRIORITY_PACKET_V1_SIZE;
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.ContextHandle = Captured.hContext;

    Status = WddmBridgeSendIoctlWithInformation(
                 IOCTL_D3DKMT_GETCONTEXTINPROCESSPRIORITY,
                 &Packet,
                 sizeof(Packet),
                 &Packet,
                 sizeof(Packet),
                 &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(Packet))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status))
    {
        Status = WddmBridgeSafeCopyTo(
                     (PUCHAR)pData +
                         FIELD_OFFSET(
                             D3DKMT_GETCONTEXTINPROCESSSCHEDULINGPRIORITY,
                             Priority),
                     &Packet.Priority,
                     sizeof(Packet.Priority));
    }
    return Status;
}
#endif

NTSTATUS
APIENTRY
D3DKMTGetMultisampleMethodList(
    _Inout_ D3DKMT_GETMULTISAMPLEMETHODLIST *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_GETMULTISAMPLEMETHODLIST, pData, sizeof(*pData), TRUE);
}

NTSTATUS
APIENTRY
D3DKMTGetPresentHistory(
    _Inout_ D3DKMT_GETPRESENTHISTORY *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_GETPRESENTHISTORY, pData, sizeof(*pData), TRUE);
}

NTSTATUS
APIENTRY
D3DKMTGetRuntimeData(
    _In_ CONST D3DKMT_GETRUNTIMEDATA *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_GETRUNTIMEDATA, (PVOID)pData, sizeof(*pData), TRUE);
}

NTSTATUS
APIENTRY
D3DKMTGetScanLine(
    _Inout_ D3DKMT_GETSCANLINE *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_GETSCANLINE, pData, sizeof(*pData), TRUE);
}

NTSTATUS
APIENTRY
D3DKMTInvalidateActiveVidPn(
    _In_ CONST D3DKMT_INVALIDATEACTIVEVIDPN *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_INVALIDATEACTIVEVIDPN, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTPollDisplayChildren(
    _In_ CONST D3DKMT_POLLDISPLAYCHILDREN *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_POLLDISPLAYCHILDREN, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTQueryAllocationResidency(
    _In_ CONST D3DKMT_QUERYALLOCATIONRESIDENCY *pData)
{
    D3DKMT_QUERYALLOCATIONRESIDENCY Captured;
    D3DKMT_HANDLE *AllocationList = NULL;
    D3DKMT_ALLOCATIONRESIDENCYSTATUS *ResidencyStatus = NULL;
    D3DKMT_ALLOCATIONRESIDENCYSTATUS *UserResidencyStatus;
    SIZE_T AllocationListSize = 0;
    SIZE_T ResidencyStatusSize = 0;
    UINT ResidencyStatusCount;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    if ((Captured.hResource != 0 && (Captured.AllocationCount != 0 || Captured.phAllocationList != NULL || Captured.pResidencyStatus == NULL)) || (Captured.hResource == 0 && (Captured.AllocationCount == 0 || Captured.AllocationCount > D3DKMT_BRIDGE_MAX_ALLOCATIONS || Captured.phAllocationList == NULL || Captured.pResidencyStatus == NULL)))
        return STATUS_INVALID_PARAMETER;

    UserResidencyStatus = Captured.pResidencyStatus;
    ResidencyStatusCount = Captured.hResource != 0 ? 1 : Captured.AllocationCount;
    Status = WddmBridgeCaptureArray(Captured.phAllocationList, Captured.AllocationCount, sizeof(*AllocationList), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&AllocationList, &AllocationListSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeCaptureArray(UserResidencyStatus, ResidencyStatusCount, sizeof(*ResidencyStatus), D3DKMT_BRIDGE_MAX_ALLOCATIONS, FALSE, TRUE, (PVOID *)&ResidencyStatus, &ResidencyStatusSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Captured.phAllocationList = AllocationList;
    Captured.pResidencyStatus = ResidencyStatus;
    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_QUERYALLOCATIONRESIDENCY, &Captured, sizeof(Captured), NULL, 0);
    if (NT_SUCCESS(Status) && ResidencyStatus != NULL)
        Status = WddmBridgeSafeCopyTo(UserResidencyStatus, ResidencyStatus, ResidencyStatusSize);

Cleanup:
    if (ResidencyStatus != NULL)
        ExFreePoolWithTag(ResidencyStatus, TAG_WDDM_BRIDGE);
    if (AllocationList != NULL)
        ExFreePoolWithTag(AllocationList, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTQueryStatistics(
    _In_ CONST D3DKMT_QUERYSTATISTICS *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_QUERYSTATISTICS, (PVOID)pData, sizeof(*pData), TRUE);
}

NTSTATUS
APIENTRY
D3DKMTReleaseProcessVidPnSourceOwners(
    _In_ HANDLE hProcess)
{
    if (!hProcess) return STATUS_INVALID_PARAMETER;
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_RELEASEPROCESSVIDPNSOURCEOWNERS,
                               &hProcess, sizeof(hProcess), NULL, 0);
}

NTSTATUS
APIENTRY
D3DKMTGetAllocationPriority(
    _In_ CONST D3DKMT_GETALLOCATIONPRIORITY *pData)
{
    D3DKMT_GETALLOCATIONPRIORITY Captured;
    D3DKMT_HANDLE *AllocationList = NULL;
    UINT *Priorities = NULL;
    UINT *UserPriorities;
    UINT PriorityCount;
    SIZE_T AllocationListSize = 0;
    SIZE_T PrioritiesSize = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if ((Captured.hResource != 0 && (Captured.AllocationCount != 0 || Captured.phAllocationList != NULL || Captured.pPriorities == NULL)) || (Captured.hResource == 0 && (Captured.AllocationCount == 0 || Captured.AllocationCount > D3DKMT_BRIDGE_MAX_ALLOCATIONS || Captured.phAllocationList == NULL || Captured.pPriorities == NULL)))
        return STATUS_INVALID_PARAMETER;
    UserPriorities = Captured.pPriorities;
    PriorityCount = Captured.hResource != 0 ? 1 : Captured.AllocationCount;
    Status = WddmBridgeCaptureArray(Captured.phAllocationList, Captured.AllocationCount, sizeof(*AllocationList), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&AllocationList, &AllocationListSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeCaptureArray(UserPriorities, PriorityCount, sizeof(*Priorities), D3DKMT_BRIDGE_MAX_ALLOCATIONS, FALSE, TRUE, (PVOID *)&Priorities, &PrioritiesSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Captured.phAllocationList = AllocationList;
    Captured.pPriorities = Priorities;
    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_GETALLOCATIONPRIORITY, &Captured, sizeof(Captured), NULL, 0);
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo(UserPriorities, Priorities, PrioritiesSize);

Cleanup:
    if (Priorities != NULL)
        ExFreePoolWithTag(Priorities, TAG_WDDM_BRIDGE);
    if (AllocationList != NULL)
        ExFreePoolWithTag(AllocationList, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTSetAllocationPriority(
    _In_ CONST D3DKMT_SETALLOCATIONPRIORITY *pData)
{
    D3DKMT_SETALLOCATIONPRIORITY Captured;
    D3DKMT_HANDLE *AllocationList = NULL;
    UINT *Priorities = NULL;
    SIZE_T AllocationListSize = 0;
    SIZE_T PrioritiesSize = 0;
    UINT PriorityCount;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    if ((Captured.hResource != 0 && (Captured.AllocationCount != 0 || Captured.phAllocationList != NULL || Captured.pPriorities == NULL)) || (Captured.hResource == 0 && (Captured.AllocationCount == 0 || Captured.AllocationCount > D3DKMT_BRIDGE_MAX_ALLOCATIONS || Captured.phAllocationList == NULL || Captured.pPriorities == NULL)))
        return STATUS_INVALID_PARAMETER;

    PriorityCount = Captured.hResource != 0 ? 1 : Captured.AllocationCount;
    Status = WddmBridgeCaptureArray(Captured.phAllocationList, Captured.AllocationCount, sizeof(*AllocationList), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&AllocationList, &AllocationListSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeCaptureArray(Captured.pPriorities, PriorityCount, sizeof(*Priorities), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&Priorities, &PrioritiesSize);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Captured.phAllocationList = AllocationList;
    Captured.pPriorities = Priorities;
    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_SETALLOCATIONPRIORITY, &Captured, sizeof(Captured), NULL, 0);

Cleanup:
    if (Priorities != NULL)
        ExFreePoolWithTag(Priorities, TAG_WDDM_BRIDGE);
    if (AllocationList != NULL)
        ExFreePoolWithTag(AllocationList, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTSetDisplayPrivateDriverFormat(
    _In_ CONST D3DKMT_SETDISPLAYPRIVATEDRIVERFORMAT *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SETDISPLAYPRIVATEDRIVERFORMAT, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTSetGammaRamp(
    _In_ CONST D3DKMT_SETGAMMARAMP *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SETGAMMARAMP, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTSetQueuedLimit(
    _In_ CONST D3DKMT_SETQUEUEDLIMIT *pData)
{
    /* D3DKMT_GET_QUEUEDLIMIT_* returns the limit in the same struct, so the
     * result has to travel back to the caller. */
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SETQUEUEDLIMIT, (PVOID)pData, sizeof(*pData), TRUE);
}

NTSTATUS
APIENTRY
D3DKMTWaitForIdle(
    _In_ CONST D3DKMT_WAITFORIDLE *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_WAITFORIDLE, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTWaitForVerticalBlankEvent(
    _In_ CONST D3DKMT_WAITFORVERTICALBLANKEVENT *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_WAITFORVERTICALBLANKEVENT, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTCheckVidPnExclusiveOwnership(
    _In_ CONST D3DKMT_CHECKVIDPNEXCLUSIVEOWNERSHIP *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_CHECKVIDPNEXCLUSIVEOWNERSHIP, (PVOID)pData, sizeof(*pData), FALSE);
}

/* ---- WDDM 1.2 additions ------------------------------------------------ */

NTSTATUS
APIENTRY
D3DKMTEnumAdapters(
    _Inout_ CONST D3DKMT_ENUMADAPTERS *pData)
{
    D3DKMT_ENUMADAPTERS Captured;
    D3DKMT_CLOSEADAPTER CloseAdapter;
    ULONG_PTR Information = 0;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;
    ULONG Index;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PVOID)pData, sizeof(*pData));
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.NumAdapters = 0;
    RtlZeroMemory(Captured.Adapters, sizeof(Captured.Adapters));
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_ENUMADAPTERS, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (NT_SUCCESS(Status) && (Information != sizeof(Captured) || Captured.NumAdapters > MAX_ENUM_ADAPTERS))
        Status = Information != sizeof(Captured) ? STATUS_INFO_LENGTH_MISMATCH : STATUS_INVALID_BUFFER_SIZE;
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PVOID)pData, &Captured, sizeof(Captured));

    if (!NT_SUCCESS(Status))
    {
        for (Index = 0; Index < MAX_ENUM_ADAPTERS; ++Index)
        {
            if (Captured.Adapters[Index].hAdapter == 0)
                continue;
            CloseAdapter.hAdapter = Captured.Adapters[Index].hAdapter;
            CleanupStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_CLOSEADAPTER, &CloseAdapter, sizeof(CloseAdapter), NULL, 0);
            if (!NT_SUCCESS(CleanupStatus))
                DPRINT1("D3DKMTEnumAdapters: rollback of adapter 0x%X failed with 0x%08lX\n", CloseAdapter.hAdapter, CleanupStatus);
        }
    }
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTOpenAdapterFromLuid(
    _Inout_ CONST D3DKMT_OPENADAPTERFROMLUID *pData)
{
    return WddmBridgeOpenAdapterIoctl(IOCTL_D3DKMT_OPENADAPTERFROMLUID, (PVOID)pData, sizeof(*pData), FIELD_OFFSET(D3DKMT_OPENADAPTERFROMLUID, hAdapter));
}

#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
NTSTATUS
APIENTRY
D3DKMTGetSharedResourceAdapterLuid(
    _Inout_ D3DKMT_GETSHAREDRESOURCEADAPTERLUID *pData)
{
    D3DKMT_GETSHAREDRESOURCEADAPTERLUID Captured;
    RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET Packet;
    LUID AdapterLuid;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite(
                 (PUCHAR)pData +
                     FIELD_OFFSET(
                         D3DKMT_GETSHAREDRESOURCEADAPTERLUID,
                         AdapterLuid),
                 sizeof(AdapterLuid));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size =
        RXGK_GETSHAREDRESOURCEADAPTERLUID_PACKET_V1_SIZE;
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.GlobalShareHandle = Captured.hGlobalShare;
    Packet.NtHandle = (ULONGLONG)(ULONG_PTR)Captured.hNtHandle;

    Status = WddmBridgeSendIoctlWithInformation(
                 IOCTL_D3DKMT_GETSHAREDRESOURCEADAPTERLUID,
                 &Packet,
                 sizeof(Packet),
                 &Packet,
                 sizeof(Packet),
                 &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(Packet))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (!NT_SUCCESS(Status))
        return Status;

    AdapterLuid.LowPart = Packet.AdapterLuidLowPart;
    AdapterLuid.HighPart = Packet.AdapterLuidHighPart;
    return WddmBridgeSafeCopyTo(
               (PUCHAR)pData +
                   FIELD_OFFSET(
                       D3DKMT_GETSHAREDRESOURCEADAPTERLUID,
                       AdapterLuid),
               &AdapterLuid,
               sizeof(AdapterLuid));
}
#endif

/*
 * D3DKMTEnumAdapters2 — two-pass enumeration into a caller-provided array.
 *
 * Unlike EnumAdapters (which carries an inline Adapters[] array marshalled by
 * METHOD_BUFFERED), EnumAdapters2 uses an external pAdapters pointer.  Marshal
 * it through a nonpaged kernel buffer so dxgkrnl writes to a kernel address,
 * then copy the result back into the caller's array under SEH.
 */
NTSTATUS
APIENTRY
D3DKMTEnumAdapters2(
    _Inout_ CONST D3DKMT_ENUMADAPTERS2 *pData)
{
    D3DKMT_ENUMADAPTERS2 Captured;
    D3DKMT_ADAPTERINFO  *KernelAdapters = NULL;
    D3DKMT_ADAPTERINFO  *UserAdapters;
    SIZE_T               BufSize;
    ULONG_PTR            Information = 0;
    ULONG                Capacity;
    ULONG                Index;
    NTSTATUS             Status;

    if (!pData)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    UserAdapters = Captured.pAdapters;
    Capacity = Captured.NumAdapters;

    /* Pass 1: count query (no output array). */
    if (Captured.pAdapters == NULL)
    {
        Captured.pAdapters = NULL;
        Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_ENUMADAPTERS2, NumAdapters), sizeof(Captured.NumAdapters));
        if (!NT_SUCCESS(Status))
            return Status;
        Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_ENUMADAPTERS2, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
        if (Status == STATUS_BUFFER_OVERFLOW)
            Status = STATUS_BUFFER_TOO_SMALL;
        if ((NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL) && Information != sizeof(Captured))
            Status = STATUS_INFO_LENGTH_MISMATCH;
        if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL)
        {
            NTSTATUS CopyStatus = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_ENUMADAPTERS2, NumAdapters), &Captured.NumAdapters, sizeof(Captured.NumAdapters));
            if (!NT_SUCCESS(CopyStatus))
                Status = CopyStatus;
        }
        return Status;
    }

    if (Captured.NumAdapters == 0)
        return STATUS_BUFFER_TOO_SMALL;

    if (Captured.NumAdapters > 256)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSizeForCount(Captured.NumAdapters, sizeof(D3DKMT_ADAPTERINFO), &BufSize);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WddmBridgeSafeProbeForWrite(UserAdapters, BufSize);
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_ENUMADAPTERS2, NumAdapters), sizeof(Captured.NumAdapters));
    if (!NT_SUCCESS(Status))
        return Status;

    KernelAdapters = ExAllocatePoolWithTag(NonPagedPool, BufSize, TAG_WDDM_BRIDGE);
    if (KernelAdapters == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(KernelAdapters, BufSize);
    Captured.pAdapters = KernelAdapters;

    /* Pass 2: fill the (kernel) buffer, then copy back to the user array. */
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_ENUMADAPTERS2, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (Status == STATUS_BUFFER_OVERFLOW)
        Status = STATUS_BUFFER_TOO_SMALL;
    if ((NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL) && Information != sizeof(Captured))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status) && Captured.NumAdapters > Capacity)
        Status = STATUS_INVALID_BUFFER_SIZE;
    if (NT_SUCCESS(Status))
    {
        Status = WddmBridgeSafeCopyTo(UserAdapters, KernelAdapters, (SIZE_T)Captured.NumAdapters * sizeof(D3DKMT_ADAPTERINFO));
    }
    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL)
    {
        NTSTATUS CopyStatus = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_ENUMADAPTERS2, NumAdapters), &Captured.NumAdapters, sizeof(Captured.NumAdapters));
        if (!NT_SUCCESS(CopyStatus))
            Status = CopyStatus;
    }

    if (!NT_SUCCESS(Status))
    {
        for (Index = 0; Index < Capacity; ++Index)
        {
            D3DKMT_CLOSEADAPTER CloseAdapter;

            if (KernelAdapters[Index].hAdapter == 0)
                continue;
            CloseAdapter.hAdapter = KernelAdapters[Index].hAdapter;
            WddmBridgeSendIoctl(IOCTL_D3DKMT_CLOSEADAPTER, &CloseAdapter, sizeof(CloseAdapter), NULL, 0);
        }
    }

    ExFreePoolWithTag(KernelAdapters, TAG_WDDM_BRIDGE);
    return Status;
}

/*
 * D3DKMTEnumAdapters3 -- WDDM 2.7 filtered enumeration.
 *
 * EnumAdapters2 reports every adapter.  The filter here removes the two classes
 * Windows leaves out of a default enumeration so that older applications do not
 * trip over adapters they cannot use: compute-only adapters, and display-only
 * adapters (display support without render support).  An adapter that is
 * filtered out still had a handle opened for it by the enumeration, so it must
 * be closed here rather than leaked back to the caller.
 */
static BOOLEAN
WddmBridgeAdapterPassesFilter(
    _In_ D3DKMT_HANDLE hAdapter,
    _In_ D3DKMT_ENUMADAPTERS_FILTER Filter)
{
    D3DKMT_QUERYADAPTERINFO Query;
    D3DKMT_ADAPTERTYPE AdapterType;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    RtlZeroMemory(&AdapterType, sizeof(AdapterType));
    RtlZeroMemory(&Query, sizeof(Query));
    Query.hAdapter = hAdapter;
    Query.Type = KMTQAITYPE_ADAPTERTYPE;
    Query.pPrivateDriverData = &AdapterType;
    Query.PrivateDriverDataSize = sizeof(AdapterType);

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_QUERYADAPTERINFO, &Query, sizeof(Query), &Query, sizeof(Query), &Information);
    /* An adapter that cannot describe itself is not one of the classes the
     * filter excludes, so keep it rather than silently dropping it. */
    if (!NT_SUCCESS(Status))
        return TRUE;

    if (AdapterType.ComputeOnly && !Filter.IncludeComputeOnly)
        return FALSE;
    if (AdapterType.DisplaySupported && !AdapterType.RenderSupported && !Filter.IncludeDisplayOnly)
        return FALSE;
    return TRUE;
}

NTSTATUS
APIENTRY
D3DKMTEnumAdapters3(
    _Inout_ D3DKMT_ENUMADAPTERS3 *pData)
{
    D3DKMT_ENUMADAPTERS3 Captured;
    D3DKMT_ENUMADAPTERS2 Query;
    D3DKMT_ADAPTERINFO *KernelAdapters = NULL;
    D3DKMT_ADAPTERINFO *UserAdapters;
    D3DKMT_CLOSEADAPTER CloseAdapter;
    SIZE_T BufSize;
    ULONG_PTR Information = 0;
    ULONG Capacity;
    ULONG Enumerated;
    ULONG Kept = 0;
    ULONG Index;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;
    /* TODO: virtual-GPU-only adapters; none exist here, so IncludeVirtualGpuOnly selects nothing more */
    if (Captured.Filter.Reserved != 0)
        return STATUS_INVALID_PARAMETER;

    UserAdapters = Captured.pAdapters;
    Capacity = Captured.NumAdapters;

    /*
     * Enumerate into a kernel array first even for a count-only query: the
     * count the caller wants is the count *after* filtering, which cannot be
     * known without looking at each adapter.
     */
    Status = WddmBridgeSizeForCount(D3DKMT_BRIDGE_MAX_ENUM_ADAPTERS, sizeof(D3DKMT_ADAPTERINFO), &BufSize);
    if (!NT_SUCCESS(Status))
        return Status;
    KernelAdapters = ExAllocatePoolWithTag(NonPagedPool, BufSize, TAG_WDDM_BRIDGE);
    if (KernelAdapters == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(KernelAdapters, BufSize);

    RtlZeroMemory(&Query, sizeof(Query));
    Query.NumAdapters = D3DKMT_BRIDGE_MAX_ENUM_ADAPTERS;
    Query.pAdapters = KernelAdapters;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_ENUMADAPTERS2, &Query, sizeof(Query), &Query, sizeof(Query), &Information);
    if (Status == STATUS_BUFFER_OVERFLOW)
        Status = STATUS_BUFFER_TOO_SMALL;
    if (NT_SUCCESS(Status) && Information != sizeof(Query))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Enumerated = Query.NumAdapters;
    if (Enumerated > D3DKMT_BRIDGE_MAX_ENUM_ADAPTERS)
    {
        Status = STATUS_INFO_LENGTH_MISMATCH;
        goto Cleanup;
    }

    /* Compact the survivors to the front and close what the filter removed. */
    for (Index = 0; Index < Enumerated; ++Index)
    {
        if (KernelAdapters[Index].hAdapter == 0)
            continue;
        if (WddmBridgeAdapterPassesFilter(KernelAdapters[Index].hAdapter, Captured.Filter))
        {
            KernelAdapters[Kept++] = KernelAdapters[Index];
            continue;
        }
        CloseAdapter.hAdapter = KernelAdapters[Index].hAdapter;
        WddmBridgeSendIoctl(IOCTL_D3DKMT_CLOSEADAPTER, &CloseAdapter, sizeof(CloseAdapter), NULL, 0);
    }

    if (UserAdapters == NULL || Capacity == 0)
    {
        /* Count-only query: nothing is handed out, so nothing may stay open. */
        Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_ENUMADAPTERS3, NumAdapters), sizeof(Captured.NumAdapters));
        Status = WddmBridgeRejectBadBuffer(Status);
        if (NT_SUCCESS(Status))
        {
            Captured.NumAdapters = Kept;
            Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_ENUMADAPTERS3, NumAdapters), &Captured.NumAdapters, sizeof(Captured.NumAdapters));
        }
        for (Index = 0; Index < Kept; ++Index)
        {
            CloseAdapter.hAdapter = KernelAdapters[Index].hAdapter;
            WddmBridgeSendIoctl(IOCTL_D3DKMT_CLOSEADAPTER, &CloseAdapter, sizeof(CloseAdapter), NULL, 0);
        }
        goto Cleanup;
    }

    if (Capacity < Kept)
    {
        Status = STATUS_BUFFER_TOO_SMALL;
        goto CloseKept;
    }

    Status = WddmBridgeSizeForCount(Kept, sizeof(D3DKMT_ADAPTERINFO), &BufSize);
    if (!NT_SUCCESS(Status))
        goto CloseKept;
    Status = WddmBridgeSafeProbeForWrite(UserAdapters, BufSize);
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        goto CloseKept;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_ENUMADAPTERS3, NumAdapters), sizeof(Captured.NumAdapters));
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        goto CloseKept;

    Status = WddmBridgeSafeCopyTo(UserAdapters, KernelAdapters, BufSize);
    if (!NT_SUCCESS(Status))
        goto CloseKept;
    Captured.NumAdapters = Kept;
    Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_ENUMADAPTERS3, NumAdapters), &Captured.NumAdapters, sizeof(Captured.NumAdapters));
    if (NT_SUCCESS(Status))
        goto Cleanup;

CloseKept:
    /* The caller never received these handles, so it can never close them. */
    for (Index = 0; Index < Kept; ++Index)
    {
        CloseAdapter.hAdapter = KernelAdapters[Index].hAdapter;
        WddmBridgeSendIoctl(IOCTL_D3DKMT_CLOSEADAPTER, &CloseAdapter, sizeof(CloseAdapter), NULL, 0);
    }

Cleanup:
    ExFreePoolWithTag(KernelAdapters, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTOfferAllocations(
    _In_ CONST D3DKMT_OFFERALLOCATIONS *pData)
{
    D3DKMT_OFFERALLOCATIONS Captured;
    D3DKMT_HANDLE *Handles = NULL;
    SIZE_T HandlesSize = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.NumAllocations > D3DKMT_BRIDGE_MAX_ALLOCATIONS)
        return STATUS_INVALID_PARAMETER;

    if (Captured.pResources != NULL && Captured.HandleList == NULL)
    {
        Status = WddmBridgeCaptureArray(Captured.pResources, Captured.NumAllocations, sizeof(*Handles), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&Handles, &HandlesSize);
        if (NT_SUCCESS(Status))
            Captured.pResources = Handles;
    }
    else if (Captured.HandleList != NULL && Captured.pResources == NULL)
    {
        Status = WddmBridgeCaptureArray(Captured.HandleList, Captured.NumAllocations, sizeof(*Handles), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&Handles, &HandlesSize);
        if (NT_SUCCESS(Status))
            Captured.HandleList = Handles;
    }
    else
    {
        Status = STATUS_INVALID_PARAMETER;
    }

    if (NT_SUCCESS(Status))
        Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_OFFERALLOCATIONS, &Captured, sizeof(Captured), NULL, 0);
    if (Handles != NULL)
        ExFreePoolWithTag(Handles, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTReclaimAllocations(
    _Inout_ CONST D3DKMT_RECLAIMALLOCATIONS *pData)
{
    D3DKMT_RECLAIMALLOCATIONS Captured;
    D3DKMT_HANDLE *Handles = NULL;
    BOOL *Discarded = NULL;
    BOOL *UserDiscarded;
    SIZE_T HandlesSize = 0;
    SIZE_T DiscardedSize = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.NumAllocations > D3DKMT_BRIDGE_MAX_ALLOCATIONS)
        return STATUS_INVALID_PARAMETER;

    UserDiscarded = Captured.pDiscarded;
    if (Captured.pResources != NULL && Captured.HandleList == NULL)
    {
        Status = WddmBridgeCaptureArray(Captured.pResources, Captured.NumAllocations, sizeof(*Handles), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&Handles, &HandlesSize);
        if (NT_SUCCESS(Status))
            Captured.pResources = Handles;
    }
    else if (Captured.HandleList != NULL && Captured.pResources == NULL)
    {
        Status = WddmBridgeCaptureArray(Captured.HandleList, Captured.NumAllocations, sizeof(*Handles), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&Handles, &HandlesSize);
        if (NT_SUCCESS(Status))
            Captured.HandleList = Handles;
    }
    else
    {
        Status = STATUS_INVALID_PARAMETER;
    }

    if (NT_SUCCESS(Status) && UserDiscarded != NULL)
    {
        Status = WddmBridgeCaptureArray(UserDiscarded, Captured.NumAllocations, sizeof(*Discarded), D3DKMT_BRIDGE_MAX_ALLOCATIONS, FALSE, TRUE, (PVOID *)&Discarded, &DiscardedSize);
        if (NT_SUCCESS(Status))
            Captured.pDiscarded = Discarded;
    }
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_RECLAIMALLOCATIONS, &Captured, sizeof(Captured), NULL, 0);
    if (NT_SUCCESS(Status) && Discarded != NULL)
        Status = WddmBridgeSafeCopyTo(UserDiscarded, Discarded, DiscardedSize);

    if (Discarded != NULL)
        ExFreePoolWithTag(Discarded, TAG_WDDM_BRIDGE);
    if (Handles != NULL)
        ExFreePoolWithTag(Handles, TAG_WDDM_BRIDGE);
    return Status;
}

#if defined(LIBERNT_WDDM_TARGET_LEVEL) && (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
NTSTATUS
APIENTRY
D3DKMTReclaimAllocations2(
    _Inout_ D3DKMT_RECLAIMALLOCATIONS2 *pData)
{
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2100)
    D3DKMT_RECLAIMALLOCATIONS2 Captured;
    PRXGK_RECLAIMALLOCATIONS3_PACKET Packet = NULL;
    CONST D3DKMT_HANDLE *UserHandles;
    D3DDDI_RECLAIM_RESULT *UserResults;
    PULONG PacketResults;
    SIZE_T HandlesSize;
    SIZE_T PacketSize;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    C_ASSERT(sizeof(D3DDDI_RECLAIM_RESULT) == sizeof(ULONG));

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hPagingQueue == 0 ||
        Captured.NumAllocations == 0 ||
        Captured.NumAllocations > D3DKMT_BRIDGE_MAX_ALLOCATIONS ||
        (Captured.pResources == NULL) == (Captured.HandleList == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    UserHandles = Captured.pResources != NULL
                      ? Captured.pResources
                      : Captured.HandleList;
    UserResults = Captured.pResults;

    Status = WddmBridgeSizeForCount(
                 Captured.NumAllocations,
                 sizeof(D3DKMT_HANDLE),
                 &HandlesSize);
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSizeAdd(
                     sizeof(*Packet),
                     HandlesSize,
                     &PacketSize);
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSizeAdd(
                     PacketSize,
                     HandlesSize,
                     &PacketSize);
    if (!NT_SUCCESS(Status) ||
        PacketSize > D3DKMT_BRIDGE_MAX_FIXED_BYTES)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = WddmBridgeSafeProbeForWrite(
                 (PUCHAR)pData +
                     FIELD_OFFSET(
                         D3DKMT_RECLAIMALLOCATIONS2,
                         PagingFenceValue),
                 sizeof(Captured.PagingFenceValue));
    if (NT_SUCCESS(Status) && UserResults != NULL)
    {
        Status = WddmBridgeSafeProbeForWrite(
                     UserResults,
                     HandlesSize);
    }
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    Packet = ExAllocatePoolWithTag(
                 NonPagedPool,
                 PacketSize,
                 TAG_WDDM_BRIDGE);
    if (Packet == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Packet, PacketSize);
    Packet->Size = (ULONG)PacketSize;
    Packet->Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet->PagingQueueHandle = Captured.hPagingQueue;
    Packet->NumAllocations = Captured.NumAllocations;
    Packet->HandlesOffset = sizeof(*Packet);
    Packet->ResultsOffset =
        (ULONG)(sizeof(*Packet) + HandlesSize);
    if (Captured.pResources != NULL)
    {
        Packet->Flags |=
            RXGK_RECLAIMALLOCATIONS3_FLAG_RESOURCE_LIST;
    }
    PacketResults =
        (PULONG)((PUCHAR)Packet + Packet->ResultsOffset);

    Status = WddmBridgeSafeCopyFrom(
                 (PUCHAR)Packet + Packet->HandlesOffset,
                 UserHandles,
                 HandlesSize);
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        goto Cleanup2100;

    Status = WddmBridgeSendIoctlWithInformation(
                 IOCTL_D3DKMT_RECLAIMALLOCATIONS3,
                 Packet,
                 (ULONG)PacketSize,
                 Packet,
                 (ULONG)PacketSize,
                 &Information);
    if (NT_SUCCESS(Status) && Information != PacketSize)
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (!NT_SUCCESS(Status))
        goto Cleanup2100;

    if (UserResults != NULL)
    {
        Status = WddmBridgeSafeCopyTo(
                     UserResults,
                     PacketResults,
                     HandlesSize);
        Status = WddmBridgeRejectBadBuffer(Status);
    }
    if (NT_SUCCESS(Status))
    {
        Status = WddmBridgeSafeCopyTo(
                     (PUCHAR)pData +
                         FIELD_OFFSET(
                             D3DKMT_RECLAIMALLOCATIONS2,
                             PagingFenceValue),
                     &Packet->PagingFenceValue,
                     sizeof(Packet->PagingFenceValue));
        Status = WddmBridgeRejectBadBuffer(Status);
    }

Cleanup2100:
    ExFreePoolWithTag(Packet, TAG_WDDM_BRIDGE);
    return Status;
#else
    D3DKMT_RECLAIMALLOCATIONS2 Captured;
    PRXGK_RECLAIMALLOCATIONS2_PACKET Packet = NULL;
    CONST D3DKMT_HANDLE *UserHandles;
    BOOL *UserDiscarded;
    PULONG PacketDiscarded = NULL;
    SIZE_T HandlesSize;
    SIZE_T PacketSize;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hPagingQueue == 0 ||
        Captured.NumAllocations == 0 ||
        Captured.NumAllocations > D3DKMT_BRIDGE_MAX_ALLOCATIONS ||
        (Captured.pResources == NULL) == (Captured.HandleList == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    UserHandles = Captured.pResources != NULL
                      ? Captured.pResources
                      : Captured.HandleList;
    UserDiscarded = Captured.pDiscarded;

    Status = WddmBridgeSizeForCount(
                 Captured.NumAllocations,
                 sizeof(D3DKMT_HANDLE),
                 &HandlesSize);
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSizeAdd(sizeof(*Packet), HandlesSize, &PacketSize);
    if (NT_SUCCESS(Status) && UserDiscarded != NULL)
        Status = WddmBridgeSizeAdd(PacketSize, HandlesSize, &PacketSize);
    if (!NT_SUCCESS(Status) ||
        PacketSize > D3DKMT_BRIDGE_MAX_FIXED_BYTES)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = WddmBridgeSafeProbeForWrite(
                 (PUCHAR)pData +
                     FIELD_OFFSET(
                         D3DKMT_RECLAIMALLOCATIONS2,
                         PagingFenceValue),
                 sizeof(Captured.PagingFenceValue));
    if (NT_SUCCESS(Status) && UserDiscarded != NULL)
    {
        Status = WddmBridgeSafeProbeForWrite(
                     UserDiscarded,
                     HandlesSize);
    }
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    Packet = ExAllocatePoolWithTag(
                 NonPagedPool,
                 PacketSize,
                 TAG_WDDM_BRIDGE);
    if (Packet == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Packet, PacketSize);
    Packet->Size = (ULONG)PacketSize;
    Packet->Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet->PagingQueueHandle = Captured.hPagingQueue;
    Packet->NumAllocations = Captured.NumAllocations;
    Packet->HandlesOffset = sizeof(*Packet);
    if (Captured.pResources != NULL)
    {
        Packet->Flags |=
            RXGK_RECLAIMALLOCATIONS2_FLAG_RESOURCE_LIST;
    }
    if (UserDiscarded != NULL)
    {
        Packet->Flags |=
            RXGK_RECLAIMALLOCATIONS2_FLAG_RETURN_DISCARDED;
        Packet->DiscardedOffset =
            (ULONG)(sizeof(*Packet) + HandlesSize);
        PacketDiscarded =
            (PULONG)((PUCHAR)Packet + Packet->DiscardedOffset);
    }

    Status = WddmBridgeSafeCopyFrom(
                 (PUCHAR)Packet + Packet->HandlesOffset,
                 UserHandles,
                 HandlesSize);
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = WddmBridgeSendIoctlWithInformation(
                 IOCTL_D3DKMT_RECLAIMALLOCATIONS2,
                 Packet,
                 (ULONG)PacketSize,
                 Packet,
                 (ULONG)PacketSize,
                 &Information);
    if (NT_SUCCESS(Status) && Information != PacketSize)
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    if (PacketDiscarded != NULL)
    {
        Status = WddmBridgeSafeCopyTo(
                     UserDiscarded,
                     PacketDiscarded,
                     HandlesSize);
        Status = WddmBridgeRejectBadBuffer(Status);
    }
    if (NT_SUCCESS(Status))
    {
        Status = WddmBridgeSafeCopyTo(
                     (PUCHAR)pData +
                         FIELD_OFFSET(
                             D3DKMT_RECLAIMALLOCATIONS2,
                             PagingFenceValue),
                     &Packet->PagingFenceValue,
                     sizeof(Packet->PagingFenceValue));
        Status = WddmBridgeRejectBadBuffer(Status);
    }

Cleanup:
    ExFreePoolWithTag(Packet, TAG_WDDM_BRIDGE);
    return Status;
#endif
}
#endif

#if defined(LIBERNT_WDDM_TARGET_LEVEL) && (LIBERNT_WDDM_TARGET_LEVEL >= 2100)
NTSTATUS
APIENTRY
D3DKMTUpdateAllocationProperty(
    _Inout_ D3DDDI_UPDATEALLOCPROPERTY *pData)
{
    D3DDDI_UPDATEALLOCPROPERTY Captured;
    RXGK_UPDATEALLOCATIONPROPERTY_PACKET Packet;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(
                 &Captured,
                 pData,
                 sizeof(Captured));
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WddmBridgeSafeProbeForWrite(
                 (PUCHAR)pData +
                     FIELD_OFFSET(
                         D3DDDI_UPDATEALLOCPROPERTY,
                         PagingFenceValue),
                 sizeof(Captured.PagingFenceValue));
    Status = WddmBridgeRejectBadBuffer(Status);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = sizeof(Packet);
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.PagingQueueHandle = Captured.hPagingQueue;
    Packet.AllocationHandle = Captured.hAllocation;
    Packet.SupportedSegmentSet = Captured.SupportedSegmentSet;
    Packet.PreferredSegmentValue = Captured.PreferredSegment.Value;
    Packet.PropertyFlagsValue = Captured.Flags.Value;
    Packet.PropertyMaskValue = Captured.PropertyMaskValue;

    Status = WddmBridgeSendIoctlWithInformation(
                 IOCTL_D3DKMT_UPDATEALLOCATIONPROPERTY,
                 &Packet,
                 sizeof(Packet),
                 &Packet,
                 sizeof(Packet),
                 &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(Packet))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WddmBridgeSafeCopyTo(
                 (PUCHAR)pData +
                     FIELD_OFFSET(
                         D3DDDI_UPDATEALLOCPROPERTY,
                         PagingFenceValue),
                 &Packet.PagingFenceValue,
                 sizeof(Packet.PagingFenceValue));
    return WddmBridgeRejectBadBuffer(Status);
}
#endif

NTSTATUS
APIENTRY
D3DKMTSetVidPnSourceOwner1(
    _In_ CONST D3DKMT_SETVIDPNSOURCEOWNER1 *pData)
{
    D3DKMT_SETVIDPNSOURCEOWNER1 Captured;
    D3DKMT_VIDPNSOURCEOWNER_TYPE *OwnerTypes = NULL;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID *SourceIds = NULL;
    SIZE_T OwnerTypesSize = 0;
    SIZE_T SourceIdsSize = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    /* A zero count is a release-all request; the arrays are then ignored. */
    if (Captured.Version0.VidPnSourceCount > D3DKMT_BRIDGE_MAX_ALLOCATIONS ||
        (Captured.Version0.VidPnSourceCount != 0 && (Captured.Version0.pType == NULL || Captured.Version0.pVidPnSourceId == NULL)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Captured.Version0.VidPnSourceCount != 0 && Captured.Version0.pType != NULL && Captured.Version0.pVidPnSourceId != NULL)
    {
        Status = WddmBridgeCaptureArray(Captured.Version0.pType, Captured.Version0.VidPnSourceCount, sizeof(*OwnerTypes), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&OwnerTypes, &OwnerTypesSize);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        Status = WddmBridgeCaptureArray(Captured.Version0.pVidPnSourceId, Captured.Version0.VidPnSourceCount, sizeof(*SourceIds), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&SourceIds, &SourceIdsSize);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        Captured.Version0.pType = OwnerTypes;
        Captured.Version0.pVidPnSourceId = SourceIds;
    }
    else
    {
        Captured.Version0.pType = NULL;
        Captured.Version0.pVidPnSourceId = NULL;
    }

    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_SETVIDPNSOURCEOWNER1, &Captured, sizeof(Captured), NULL, 0);

Cleanup:
    if (SourceIds != NULL)
        ExFreePoolWithTag(SourceIds, TAG_WDDM_BRIDGE);
    if (OwnerTypes != NULL)
        ExFreePoolWithTag(OwnerTypes, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTSetVidPnSourceOwner2(
    _In_ CONST D3DKMT_SETVIDPNSOURCEOWNER2 *pData)
{
    D3DKMT_SETVIDPNSOURCEOWNER2 Captured;
    D3DKMT_VIDPNSOURCEOWNER_TYPE *OwnerTypes = NULL;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID *SourceIds = NULL;
    D3DKMT_PTR_TYPE *NtHandles = NULL;
    SIZE_T OwnerTypesSize = 0;
    SIZE_T SourceIdsSize = 0;
    SIZE_T NtHandlesSize = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    /* A zero count is a release-all request; the arrays are then ignored. */
    if (Captured.Version1.Version0.VidPnSourceCount > D3DKMT_BRIDGE_MAX_ALLOCATIONS ||
        (Captured.Version1.Version0.VidPnSourceCount != 0 && (Captured.Version1.Version0.pType == NULL || Captured.Version1.Version0.pVidPnSourceId == NULL)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Captured.Version1.Version0.VidPnSourceCount != 0 && Captured.Version1.Version0.pType != NULL && Captured.Version1.Version0.pVidPnSourceId != NULL)
    {
        Status = WddmBridgeCaptureArray(Captured.Version1.Version0.pType, Captured.Version1.Version0.VidPnSourceCount, sizeof(*OwnerTypes), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&OwnerTypes, &OwnerTypesSize);
        if (Status == STATUS_ACCESS_VIOLATION)
            Status = STATUS_INVALID_PARAMETER;
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        Status = WddmBridgeCaptureArray(Captured.Version1.Version0.pVidPnSourceId, Captured.Version1.Version0.VidPnSourceCount, sizeof(*SourceIds), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&SourceIds, &SourceIdsSize);
        if (Status == STATUS_ACCESS_VIOLATION)
            Status = STATUS_INVALID_PARAMETER;
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        Captured.Version1.Version0.pType = OwnerTypes;
        Captured.Version1.Version0.pVidPnSourceId = SourceIds;
        if (Captured.pVidPnSourceNtHandles != NULL)
        {
            Status = WddmBridgeCaptureArray(Captured.pVidPnSourceNtHandles, Captured.Version1.Version0.VidPnSourceCount, sizeof(*NtHandles), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&NtHandles, &NtHandlesSize);
            if (!NT_SUCCESS(Status))
                goto Cleanup;
            Captured.pVidPnSourceNtHandles = NtHandles;
        }
    }
    else
    {
        Captured.Version1.Version0.pType = NULL;
        Captured.Version1.Version0.pVidPnSourceId = NULL;
        Captured.pVidPnSourceNtHandles = NULL;
    }

    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_SETVIDPNSOURCEOWNER2, &Captured, sizeof(Captured), NULL, 0);

Cleanup:
    if (NtHandles != NULL)
        ExFreePoolWithTag(NtHandles, TAG_WDDM_BRIDGE);
    if (SourceIds != NULL)
        ExFreePoolWithTag(SourceIds, TAG_WDDM_BRIDGE);
    if (OwnerTypes != NULL)
        ExFreePoolWithTag(OwnerTypes, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTWaitForVerticalBlankEvent2(
    _In_ CONST D3DKMT_WAITFORVERTICALBLANKEVENT2 *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_WAITFORVERTICALBLANKEVENT2, (PVOID)pData, sizeof(*pData), FALSE);
}

#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
NTSTATUS
APIENTRY
D3DKMTGetDWMVerticalBlankEvent(
    _In_ CONST D3DKMT_GETVERTICALBLANKEVENT *pData)
{
    D3DKMT_GETVERTICALBLANKEVENT Captured;
    RXGK_GETDWMVERTICALBLANKEVENT_PACKET Packet;
    D3DKMT_PTR_TYPE EventHandleValue;
    D3DKMT_PTR_TYPE *UserEventHandle;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    UserEventHandle = Captured.phEvent;
    if (UserEventHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeProbeForWrite(UserEventHandle,
                                         sizeof(*UserEventHandle));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = RXGK_GETDWMVERTICALBLANKEVENT_PACKET_V1_SIZE;
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.AdapterHandle = Captured.hAdapter;
    Packet.DeviceHandle = Captured.hDevice;
    Packet.VidPnSourceId = Captured.VidPnSourceId;

    Status = WddmBridgeSendIoctlWithInformation(
                 IOCTL_D3DKMT_GETDWMVERTICALBLANKEVENT,
                 &Packet,
                 sizeof(Packet),
                 &Packet,
                 sizeof(Packet),
                 &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(Packet))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status) &&
        (Packet.EventHandle == 0 ||
         Packet.EventHandle > (ULONGLONG)MAXULONG_PTR))
    {
        Status = STATUS_INVALID_HANDLE;
    }
    if (NT_SUCCESS(Status))
    {
        EventHandleValue = (HANDLE)(ULONG_PTR)Packet.EventHandle;
        Status = WddmBridgeSafeCopyTo(UserEventHandle,
                                      &EventHandleValue,
                                      sizeof(EventHandleValue));
    }

    if (!NT_SUCCESS(Status) &&
        Packet.EventHandle != 0 &&
        Packet.EventHandle <= (ULONGLONG)MAXULONG_PTR)
    {
        (VOID)ZwClose((HANDLE)(ULONG_PTR)Packet.EventHandle);
    }
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTSetSyncRefreshCountWaitTarget(
    _In_ CONST D3DKMT_SETSYNCREFRESHCOUNTWAITTARGET *pData)
{
    D3DKMT_SETSYNCREFRESHCOUNTWAITTARGET Captured;
    RXGK_SETSYNCREFRESHCOUNTWAITTARGET_PACKET Packet;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = RXGK_SETSYNCREFRESHCOUNTWAITTARGET_PACKET_V1_SIZE;
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.AdapterHandle = Captured.hAdapter;
    Packet.DeviceHandle = Captured.hDevice;
    Packet.VidPnSourceId = Captured.VidPnSourceId;
    Packet.TargetSyncRefreshCount = Captured.TargetSyncRefreshCount;

    return WddmBridgeSendIoctl(
               IOCTL_D3DKMT_SETSYNCREFRESHCOUNTWAITTARGET,
               &Packet,
               sizeof(Packet),
               NULL,
               0);
}
#endif

NTSTATUS
APIENTRY
D3DKMTCreateSynchronizationObject2(
    _Inout_ D3DKMT_CREATESYNCHRONIZATIONOBJECT2 *pData)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Captured;
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT DestroySync;
    ULONG_PTR Information = 0;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hDevice == 0)
        return STATUS_INVALID_PARAMETER;
    if (Captured.Info.Type <= 0 || Captured.Info.Type >= D3DDDI_SYNCHRONIZATION_TYPE_LIMIT)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeProbeForWrite(pData, sizeof(*pData));
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.hSyncObject = 0;
    Captured.Info.SharedHandle = 0;
    if (Captured.Info.Type == D3DDDI_MONITORED_FENCE)
    {
        Captured.Info.MonitoredFence.FenceValueCPUVirtualAddress = NULL;
        Captured.Info.MonitoredFence.FenceValueGPUVirtualAddress = 0;
    }
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_CREATESYNCHRONIZATIONOBJECT2, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Captured) || Captured.hSyncObject == 0)
        Status = Information != sizeof(Captured) ? STATUS_INFO_LENGTH_MISMATCH : STATUS_INVALID_HANDLE;
    else if (Captured.Info.Type == D3DDDI_MONITORED_FENCE && (Captured.Info.MonitoredFence.FenceValueCPUVirtualAddress == NULL || WddmBridgeIsKernelPointerForUser(Captured.Info.MonitoredFence.FenceValueCPUVirtualAddress)))
        Status = STATUS_INVALID_ADDRESS;
    else
        Status = WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured));

    if (!NT_SUCCESS(Status) && Captured.hSyncObject != 0)
    {
        DestroySync.hSyncObject = Captured.hSyncObject;
        CleanupStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYSYNCHRONIZATIONOBJECT, &DestroySync, sizeof(DestroySync), NULL, 0);
        if (!NT_SUCCESS(CleanupStatus))
            DPRINT1("D3DKMTCreateSynchronizationObject2: rollback of sync object 0x%X failed with 0x%08lX\n", Captured.hSyncObject, CleanupStatus);
    }
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTOpenSynchronizationObject(
    _Inout_ D3DKMT_OPENSYNCHRONIZATIONOBJECT *pData)
{
    D3DKMT_OPENSYNCHRONIZATIONOBJECT Captured;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hSharedHandle == 0)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeProbeForWrite(pData, sizeof(*pData));
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.hSyncObject = 0;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_OPENSYNCHRONIZATIONOBJECT, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Captured))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Captured.hSyncObject == 0)
        return STATUS_INVALID_HANDLE;
    return WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured));
}

NTSTATUS
APIENTRY
D3DKMTWaitForSynchronizationObject2(
    _In_ CONST D3DKMT_WAITFORSYNCHRONIZATIONOBJECT2 *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_WAITFORSYNCHRONIZATIONOBJECT2, (PVOID)pData, sizeof(*pData), FALSE);
}

NTSTATUS
APIENTRY
D3DKMTSignalSynchronizationObject2(
    _In_ CONST D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2 *pData)
{
    return WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECT2, (PVOID)pData, sizeof(*pData), FALSE);
}

/* ---- WDDM 2.0 additions ------------------------------------------------ */

NTSTATUS
APIENTRY
D3DKMTMakeResident(
    _Inout_ D3DDDI_MAKERESIDENT *pData)
{
    D3DDDI_MAKERESIDENT Captured;
    D3DKMT_HANDLE *AllocationList = NULL;
    UINT *PriorityList = NULL;
    SIZE_T AllocationListSize = 0;
    SIZE_T PriorityListSize = 0;
    ULONG_PTR Information = 0;
    NTSTATUS IoctlStatus;
    NTSTATUS Status;
    BOOLEAN OutputValid;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    if (Captured.NumAllocations > D3DKMT_BRIDGE_MAX_ALLOCATIONS || (Captured.NumAllocations != 0 && Captured.AllocationList == NULL) || Captured.Flags.Reserved != 0)
        return STATUS_INVALID_PARAMETER;

    if (Captured.NumAllocations != 0)
    {
        Status = WddmBridgeSizeForCount(Captured.NumAllocations, sizeof(*AllocationList), &AllocationListSize);
        if (!NT_SUCCESS(Status))
            return Status;

        AllocationList = ExAllocatePoolWithTag(NonPagedPool, AllocationListSize, TAG_WDDM_BRIDGE);
        if (AllocationList == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        Status = WddmBridgeSafeCopyFrom(AllocationList, Captured.AllocationList, AllocationListSize);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        if (Captured.PriorityList != NULL)
        {
            Status = WddmBridgeSizeForCount(Captured.NumAllocations, sizeof(*PriorityList), &PriorityListSize);
            if (!NT_SUCCESS(Status))
                goto Cleanup;

            PriorityList = ExAllocatePoolWithTag(NonPagedPool, PriorityListSize, TAG_WDDM_BRIDGE);
            if (PriorityList == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Cleanup;
            }

            Status = WddmBridgeSafeCopyFrom(PriorityList, Captured.PriorityList, PriorityListSize);
            if (!NT_SUCCESS(Status))
                goto Cleanup;
        }
    }

    Captured.AllocationList = AllocationList;
    Captured.PriorityList = PriorityList;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAKERESIDENT, NumAllocations), sizeof(Captured.NumAllocations));
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAKERESIDENT, PagingFenceValue), sizeof(Captured.PagingFenceValue));
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAKERESIDENT, NumBytesToTrim), sizeof(Captured.NumBytesToTrim));
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    IoctlStatus = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_MAKERESIDENT, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    OutputValid =
        Information == sizeof(Captured) &&
        (NT_SUCCESS(IoctlStatus) ||
         IoctlStatus == STATUS_GRAPHICS_NO_VIDEO_MEMORY ||
         IoctlStatus == STATUS_NO_MEMORY);
    if (NT_SUCCESS(IoctlStatus) && Information != sizeof(Captured))
    {
        Status = STATUS_INFO_LENGTH_MISMATCH;
        goto Cleanup;
    }
    Status = IoctlStatus;
    if (OutputValid)
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAKERESIDENT, NumAllocations), &Captured.NumAllocations, sizeof(Captured.NumAllocations));
    if (OutputValid && NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAKERESIDENT, PagingFenceValue), &Captured.PagingFenceValue, sizeof(Captured.PagingFenceValue));
    if (OutputValid && NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAKERESIDENT, NumBytesToTrim), &Captured.NumBytesToTrim, sizeof(Captured.NumBytesToTrim));
    if (OutputValid && NT_SUCCESS(Status))
        Status = IoctlStatus;

    /* The IRP completes with STATUS_SUCCESS (an IRP cannot complete as
     * PENDING); a nonzero paging fence in the output is the wire encoding
     * for queued paging work, surfaced as the native STATUS_PENDING. */
    if (Status == STATUS_SUCCESS && Captured.PagingFenceValue != 0)
        Status = STATUS_PENDING;

Cleanup:
    if (PriorityList != NULL)
        ExFreePoolWithTag(PriorityList, TAG_WDDM_BRIDGE);
    if (AllocationList != NULL)
        ExFreePoolWithTag(AllocationList, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTEvict(
    _Inout_ D3DKMT_EVICT *pData)
{
    D3DKMT_EVICT Captured;
    D3DKMT_HANDLE *AllocationList = NULL;
    SIZE_T AllocationListSize = 0;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    if (Captured.NumAllocations > D3DKMT_BRIDGE_MAX_ALLOCATIONS || (Captured.NumAllocations != 0 && Captured.AllocationList == NULL) || Captured.Flags.Reserved != 0)
        return STATUS_INVALID_PARAMETER;

    if (Captured.NumAllocations != 0)
    {
        Status = WddmBridgeSizeForCount(Captured.NumAllocations, sizeof(*AllocationList), &AllocationListSize);
        if (!NT_SUCCESS(Status))
            return Status;

        AllocationList = ExAllocatePoolWithTag(NonPagedPool, AllocationListSize, TAG_WDDM_BRIDGE);
        if (AllocationList == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        Status = WddmBridgeSafeCopyFrom(AllocationList, Captured.AllocationList, AllocationListSize);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }

    Captured.AllocationList = AllocationList;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_EVICT, NumBytesToTrim), sizeof(Captured.NumBytesToTrim));
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_EVICT, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(Captured))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_EVICT, NumBytesToTrim), &Captured.NumBytesToTrim, sizeof(Captured.NumBytesToTrim));

Cleanup:
    if (AllocationList != NULL)
        ExFreePoolWithTag(AllocationList, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTQueryVideoMemoryInfo(
    _Inout_ D3DKMT_QUERYVIDEOMEMORYINFO *pData)
{
    D3DKMT_QUERYVIDEOMEMORYINFO Captured;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYVIDEOMEMORYINFO, Budget), sizeof(Captured.Budget));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYVIDEOMEMORYINFO, CurrentUsage), sizeof(Captured.CurrentUsage));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYVIDEOMEMORYINFO, CurrentReservation), sizeof(Captured.CurrentReservation));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYVIDEOMEMORYINFO, AvailableForReservation), sizeof(Captured.AvailableForReservation));
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_QUERYVIDEOMEMORYINFO, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(Captured))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYVIDEOMEMORYINFO, Budget), &Captured.Budget, sizeof(Captured.Budget));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYVIDEOMEMORYINFO, CurrentUsage), &Captured.CurrentUsage, sizeof(Captured.CurrentUsage));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYVIDEOMEMORYINFO, CurrentReservation), &Captured.CurrentReservation, sizeof(Captured.CurrentReservation));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_QUERYVIDEOMEMORYINFO, AvailableForReservation), &Captured.AvailableForReservation, sizeof(Captured.AvailableForReservation));
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTCreatePagingQueue(
    _Inout_ D3DKMT_CREATEPAGINGQUEUE *pData)
{
    D3DKMT_CREATEPAGINGQUEUE Captured;
    D3DDDI_DESTROYPAGINGQUEUE DestroyPagingQueue;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hDevice == 0 || Captured.PhysicalAdapterIndex != 0 || Captured.Priority < D3DDDI_PAGINGQUEUE_PRIORITY_BELOW_NORMAL || Captured.Priority > D3DDDI_PAGINGQUEUE_PRIORITY_ABOVE_NORMAL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATEPAGINGQUEUE, hPagingQueue), sizeof(Captured.hPagingQueue));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATEPAGINGQUEUE, hSyncObject), sizeof(Captured.hSyncObject));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATEPAGINGQUEUE, FenceValueCPUVirtualAddress), sizeof(Captured.FenceValueCPUVirtualAddress));
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.hPagingQueue = 0;
    Captured.hSyncObject = 0;
    Captured.FenceValueCPUVirtualAddress = NULL;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_CREATEPAGINGQUEUE, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (NT_SUCCESS(Status) && (Information != sizeof(Captured) || Captured.hPagingQueue == 0 || Captured.hSyncObject == 0 || Captured.FenceValueCPUVirtualAddress == NULL || (ULONG_PTR)Captured.FenceValueCPUVirtualAddress > (ULONG_PTR)MmHighestUserAddress))
        Status = STATUS_INVALID_DEVICE_STATE;
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATEPAGINGQUEUE, hPagingQueue), &Captured.hPagingQueue, sizeof(Captured.hPagingQueue));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATEPAGINGQUEUE, hSyncObject), &Captured.hSyncObject, sizeof(Captured.hSyncObject));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATEPAGINGQUEUE, FenceValueCPUVirtualAddress), &Captured.FenceValueCPUVirtualAddress, sizeof(Captured.FenceValueCPUVirtualAddress));

    if (!NT_SUCCESS(Status) && Captured.hPagingQueue != 0)
    {
        NTSTATUS DestroyStatus;

        DestroyPagingQueue.hPagingQueue = Captured.hPagingQueue;
        DestroyStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYPAGINGQUEUE, &DestroyPagingQueue, sizeof(DestroyPagingQueue), NULL, 0);
        if (!NT_SUCCESS(DestroyStatus))
            DPRINT1("D3DKMTCreatePagingQueue: output validation failed 0x%08lX and queue cleanup failed 0x%08lX\n", Status, DestroyStatus);
    }

    return Status;
}

NTSTATUS
APIENTRY
D3DKMTDestroyPagingQueue(
    _Inout_ D3DDDI_DESTROYPAGINGQUEUE *pData)
{
    D3DDDI_DESTROYPAGINGQUEUE Captured;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYPAGINGQUEUE, &Captured, sizeof(Captured), NULL, 0);
}

NTSTATUS
APIENTRY
D3DKMTReserveGpuVirtualAddress(
    _Inout_ D3DDDI_RESERVEGPUVIRTUALADDRESS *pData)
{
    D3DDDI_RESERVEGPUVIRTUALADDRESS Captured;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DDDI_RESERVEGPUVIRTUALADDRESS, VirtualAddress), sizeof(Captured.VirtualAddress));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DDDI_RESERVEGPUVIRTUALADDRESS, PagingFenceValue), sizeof(Captured.PagingFenceValue));
    if (!NT_SUCCESS(Status))
        return Status;

    /* Nothing takes a reservation back once it exists, so the outputs have to be writable before. */
    Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_RESERVEGPUVIRTUALADDRESS, VirtualAddress), &Captured.VirtualAddress, sizeof(Captured.VirtualAddress));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_RESERVEGPUVIRTUALADDRESS, PagingFenceValue), &Captured.PagingFenceValue, sizeof(Captured.PagingFenceValue));
    if (!NT_SUCCESS(Status))
        return Status;

    /* dxgkrnl chooses the address and reserves it under one lock. */
    Captured.VirtualAddress = 0;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_RESERVEGPUVIRTUALADDRESS, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Captured) || Captured.VirtualAddress == 0)
        return STATUS_INVALID_DEVICE_STATE;
    Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_RESERVEGPUVIRTUALADDRESS, VirtualAddress), &Captured.VirtualAddress, sizeof(Captured.VirtualAddress));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_RESERVEGPUVIRTUALADDRESS, PagingFenceValue), &Captured.PagingFenceValue, sizeof(Captured.PagingFenceValue));
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTMapGpuVirtualAddress(
    _Inout_ D3DDDI_MAPGPUVIRTUALADDRESS *pData)
{
    D3DDDI_MAPGPUVIRTUALADDRESS Captured;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAPGPUVIRTUALADDRESS, VirtualAddress), sizeof(Captured.VirtualAddress));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAPGPUVIRTUALADDRESS, PagingFenceValue), sizeof(Captured.PagingFenceValue));
    if (!NT_SUCCESS(Status))
        return Status;

    /* Nothing takes a mapping back once it exists, so the outputs have to be writable before. */
    Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAPGPUVIRTUALADDRESS, VirtualAddress), &Captured.VirtualAddress, sizeof(Captured.VirtualAddress));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAPGPUVIRTUALADDRESS, PagingFenceValue), &Captured.PagingFenceValue, sizeof(Captured.PagingFenceValue));
    if (!NT_SUCCESS(Status))
        return Status;

    /* dxgkrnl chooses the address and maps it under one lock. */
    Captured.VirtualAddress = 0;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_MAPGPUVIRTUALADDRESS, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Captured) || Captured.VirtualAddress == 0)
        return STATUS_INVALID_DEVICE_STATE;
    Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAPGPUVIRTUALADDRESS, VirtualAddress), &Captured.VirtualAddress, sizeof(Captured.VirtualAddress));
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DDDI_MAPGPUVIRTUALADDRESS, PagingFenceValue), &Captured.PagingFenceValue, sizeof(Captured.PagingFenceValue));
    if (NT_SUCCESS(Status) && Captured.PagingFenceValue != 0)
        Status = STATUS_PENDING;
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTFreeGpuVirtualAddress(
    _In_ CONST D3DKMT_FREEGPUVIRTUALADDRESS *pData)
{
    D3DKMT_FREEGPUVIRTUALADDRESS Captured;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_FREEGPUVIRTUALADDRESS, &Captured, sizeof(Captured), NULL, 0);
}

NTSTATUS
APIENTRY
D3DKMTUpdateGpuVirtualAddress(
    _In_ CONST D3DKMT_UPDATEGPUVIRTUALADDRESS *pData)
{
    D3DKMT_UPDATEGPUVIRTUALADDRESS Captured;
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operations = NULL;
    SIZE_T OperationsSize;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.NumOperations == 0 || Captured.NumOperations > D3DKMT_BRIDGE_MAX_ALLOCATIONS || Captured.Operations == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSizeForCount(Captured.NumOperations, sizeof(*Operations), &OperationsSize);
    if (!NT_SUCCESS(Status))
        return Status;
    Operations = ExAllocatePoolWithTag(NonPagedPool, OperationsSize, TAG_WDDM_BRIDGE);
    if (Operations == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = WddmBridgeSafeCopyFrom(Operations, Captured.Operations, OperationsSize);
    if (NT_SUCCESS(Status))
    {
        Captured.Operations = Operations;
        Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_UPDATEGPUVIRTUALADDRESS, &Captured, sizeof(Captured), NULL, 0);
    }
    ExFreePoolWithTag(Operations, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTSignalSynchronizationObjectFromCpu(
    _In_ CONST D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU *pData)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU Captured;
    D3DKMT_HANDLE ObjectHandles[D3DDDI_MAX_OBJECT_SIGNALED];
    UINT64 FenceValues[D3DDDI_MAX_OBJECT_SIGNALED];
    SIZE_T HandleArraySize;
    SIZE_T FenceArraySize;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.ObjectCount == 0 || Captured.ObjectCount > D3DDDI_MAX_OBJECT_SIGNALED || Captured.ObjectHandleArray == NULL || Captured.FenceValueArray == NULL)
        return STATUS_INVALID_PARAMETER;
    if ((Captured.Flags.Value & ~0x00000004UL) != 0)
        return STATUS_NOT_SUPPORTED;

    Status = WddmBridgeSizeForCount(Captured.ObjectCount, sizeof(ObjectHandles[0]), &HandleArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSizeForCount(Captured.ObjectCount, sizeof(FenceValues[0]), &FenceArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeCopyFrom(ObjectHandles, Captured.ObjectHandleArray, HandleArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeCopyFrom(FenceValues, Captured.FenceValueArray, FenceArraySize);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.ObjectHandleArray = ObjectHandles;
    Captured.FenceValueArray = FenceValues;
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU, &Captured, sizeof(Captured), NULL, 0);
}

/*
 * The GPU-side half of the monitored-fence contract.  Its CPU-side counterparts
 * above have existed all along; these are what a context uses to make the *GPU*
 * wait for or signal a fence, which is how one engine's work is ordered against
 * another's without a round trip through the CPU.
 *
 * The value array is what distinguishes these from the ...Object2 forms: each
 * object carries its own fence value, so one call can wait for fence A to reach
 * 7 while fence B reaches 12.  The Object2 forms apply a single value to every
 * object in the batch, which cannot express that at all.
 *
 * Both arrays are captured by value before anything is queued.  They live in
 * user memory, and a caller that rewrote them after the call would otherwise
 * change what the scheduler goes on to do.
 */
NTSTATUS
APIENTRY
D3DKMTWaitForSynchronizationObjectFromGpu(
    _In_ CONST D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU *pData)
{
    struct
    {
        D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU Request;
        RXGK_GPU_SYNC_VALUES Values;
    } Captured;
    D3DKMT_HANDLE ObjectHandles[D3DDDI_MAX_OBJECT_WAITED_ON];
    SIZE_T HandleArraySize;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured.Request, pData, sizeof(Captured.Request));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.Request.ObjectCount == 0 || Captured.Request.ObjectCount > D3DDDI_MAX_OBJECT_WAITED_ON ||
        Captured.Request.ObjectHandleArray == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = WddmBridgeSizeForCount(Captured.Request.ObjectCount, sizeof(ObjectHandles[0]), &HandleArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeCopyFrom(ObjectHandles, Captured.Request.ObjectHandleArray, HandleArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Captured.Request.ObjectHandleArray = ObjectHandles;
    WddmBridgeCaptureGpuSyncValues(Captured.Request.MonitoredFenceValueArray, Captured.Request.ObjectCount, &Captured.Values);
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU, &Captured, sizeof(Captured), NULL, 0);
}

NTSTATUS
APIENTRY
D3DKMTSignalSynchronizationObjectFromGpu(
    _In_ CONST D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU *pData)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU Captured;
    D3DKMT_HANDLE ObjectHandles[D3DDDI_MAX_OBJECT_SIGNALED];
    UINT64 FenceValues[D3DDDI_MAX_OBJECT_SIGNALED];
    SIZE_T HandleArraySize;
    SIZE_T FenceArraySize;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.ObjectCount == 0 || Captured.ObjectCount > D3DDDI_MAX_OBJECT_SIGNALED ||
        Captured.ObjectHandleArray == NULL || Captured.MonitoredFenceValueArray == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = WddmBridgeSizeForCount(Captured.ObjectCount, sizeof(ObjectHandles[0]), &HandleArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSizeForCount(Captured.ObjectCount, sizeof(FenceValues[0]), &FenceArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeCopyFrom(ObjectHandles, Captured.ObjectHandleArray, HandleArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeCopyFrom(FenceValues, Captured.MonitoredFenceValueArray, FenceArraySize);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.ObjectHandleArray = ObjectHandles;
    Captured.MonitoredFenceValueArray = FenceValues;
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU, &Captured, sizeof(Captured), NULL, 0);
}

NTSTATUS
APIENTRY
D3DKMTSignalSynchronizationObjectFromGpu2(
    _In_ CONST D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 *pData)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 Captured;
    struct
    {
        D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 Request;
        RXGK_GPU_SYNC_VALUES Values;
    } Packet;
    D3DKMT_HANDLE ObjectHandles[D3DDDI_MAX_OBJECT_SIGNALED];
    D3DKMT_HANDLE BroadcastContexts[D3DDDI_MAX_BROADCAST_CONTEXT];
    SIZE_T HandleArraySize;
    SIZE_T ContextArraySize;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    /*
     * This form has no hContext of its own: the contexts it signals on are
     * exactly the broadcast array, so an empty array names nothing to signal on
     * and is a malformed request rather than a no-op.
     */
    if (Captured.BroadcastContextCount == 0 ||
        Captured.BroadcastContextCount > D3DDDI_MAX_BROADCAST_CONTEXT ||
        Captured.BroadcastContextArray == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = WddmBridgeSizeForCount(Captured.BroadcastContextCount, sizeof(BroadcastContexts[0]), &ContextArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeCopyFrom(BroadcastContexts, Captured.BroadcastContextArray, ContextArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Captured.BroadcastContextArray = BroadcastContexts;

    /*
     * Signalling a CPU event instead of fences is the one case with no objects:
     * the two are alternatives, so carrying objects as well is contradictory
     * and is refused rather than half-honoured.
     */
    if (Captured.Flags.EnqueueCpuEvent)
    {
        if (Captured.ObjectCount != 0)
            return STATUS_INVALID_PARAMETER;
        return WddmBridgeSendIoctl(IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2, &Captured, sizeof(Captured), NULL, 0);
    }

    if (Captured.ObjectCount == 0 || Captured.ObjectCount > D3DDDI_MAX_OBJECT_SIGNALED ||
        Captured.ObjectHandleArray == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = WddmBridgeSizeForCount(Captured.ObjectCount, sizeof(ObjectHandles[0]), &HandleArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeCopyFrom(ObjectHandles, Captured.ObjectHandleArray, HandleArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Captured.ObjectHandleArray = ObjectHandles;
    Packet.Request = Captured;
    WddmBridgeCaptureGpuSyncValues(Captured.MonitoredFenceValueArray, Captured.ObjectCount, &Packet.Values);
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2, &Packet, sizeof(Packet), NULL, 0);
}

NTSTATUS
APIENTRY
D3DKMTWaitForSynchronizationObjectFromCpu(
    _In_ CONST D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU *pData)
{
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU Captured;
    D3DKMT_HANDLE ObjectHandles[D3DDDI_MAX_OBJECT_WAITED_ON];
    UINT64 FenceValues[D3DDDI_MAX_OBJECT_WAITED_ON];
    SIZE_T HandleArraySize;
    SIZE_T FenceArraySize;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.ObjectCount == 0 || Captured.ObjectCount > D3DDDI_MAX_OBJECT_WAITED_ON || Captured.ObjectHandleArray == NULL || Captured.FenceValueArray == NULL)
        return STATUS_INVALID_PARAMETER;
    if ((Captured.Flags.Value & ~1UL) != 0)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSizeForCount(Captured.ObjectCount, sizeof(ObjectHandles[0]), &HandleArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSizeForCount(Captured.ObjectCount, sizeof(FenceValues[0]), &FenceArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeCopyFrom(ObjectHandles, Captured.ObjectHandleArray, HandleArraySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeCopyFrom(FenceValues, Captured.FenceValueArray, FenceArraySize);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.ObjectHandleArray = ObjectHandles;
    Captured.FenceValueArray = FenceValues;
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU, &Captured, sizeof(Captured), NULL, 0);
}

/* ---- WDDM 2.0 virtual-context command path ------------------------------ */

NTSTATUS
APIENTRY
D3DKMTCreateContextVirtual(
    _Inout_ D3DKMT_CREATECONTEXTVIRTUAL *pData)
{
    D3DKMT_CREATECONTEXTVIRTUAL Captured;
    PRXGK_CREATECONTEXTVIRTUAL_PACKET Packet;
    SIZE_T PacketSize;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    /*
     * Only the flag set is policed here.  Requiring NullRendering as well made
     * every virtual context that actually renders unreachable: the request was
     * refused at the bridge, so dxgkrnl -- which already gates a rendering
     * virtual context on the process's GPU page tables being ready -- never got
     * to make that decision. The narrower check belongs to the kernel.
     */
    if ((Captured.Flags.Value & ~RXGK_CREATECONTEXTVIRTUAL_SUPPORTED_FLAGS) != 0)
        return STATUS_INVALID_PARAMETER;

    if (Captured.hDevice == 0 ||
        Captured.PrivateDriverDataSize > RXGK_WDDM_MAX_PRIVATE_DRIVER_DATA ||
        (Captured.PrivateDriverDataSize != 0) != (Captured.pPrivateDriverData != NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = WddmBridgeSizeAdd(sizeof(*Packet), Captured.PrivateDriverDataSize, &PacketSize);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = WddmBridgeSafeProbeForWrite((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATECONTEXTVIRTUAL, hContext), sizeof(Captured.hContext));
    if (!NT_SUCCESS(Status))
        return Status;

    Packet = ExAllocatePoolWithTag(NonPagedPool, PacketSize, TAG_WDDM_BRIDGE);
    if (Packet == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Packet, PacketSize);
    Packet->Size = (ULONG)PacketSize;
    Packet->Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet->DeviceHandle = Captured.hDevice;
    Packet->NodeOrdinal = Captured.NodeOrdinal;
    Packet->EngineAffinity = Captured.EngineAffinity;
    Packet->Flags = Captured.Flags.Value;
    Packet->ClientHint = (ULONG)Captured.ClientHint;
    Packet->PrivateDriverDataSize = Captured.PrivateDriverDataSize;
    if (Captured.PrivateDriverDataSize != 0)
    {
        Packet->PrivateDriverDataOffset = sizeof(*Packet);
        Status = WddmBridgeSafeCopyFrom((PUCHAR)Packet + Packet->PrivateDriverDataOffset, Captured.pPrivateDriverData, Captured.PrivateDriverDataSize);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_CREATECONTEXTVIRTUAL, Packet, (ULONG)PacketSize, Packet, (ULONG)PacketSize, &Information);
    if (NT_SUCCESS(Status) && ((Information != sizeof(*Packet) && Information != PacketSize) || Packet->ContextHandle == 0))
        Status = STATUS_INVALID_DEVICE_STATE;
    if (NT_SUCCESS(Status) && Information == PacketSize && Captured.PrivateDriverDataSize != 0)
        Status = WddmBridgeSafeCopyTo(Captured.pPrivateDriverData, (PUCHAR)Packet + Packet->PrivateDriverDataOffset, Captured.PrivateDriverDataSize);
    if (NT_SUCCESS(Status))
        Status = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_CREATECONTEXTVIRTUAL, hContext), &Packet->ContextHandle, sizeof(Packet->ContextHandle));
    if (!NT_SUCCESS(Status) && Packet->ContextHandle != 0)
    {
        D3DKMT_DESTROYCONTEXT DestroyContext;
        NTSTATUS DestroyStatus;

        RtlZeroMemory(&DestroyContext, sizeof(DestroyContext));
        DestroyContext.hContext = Packet->ContextHandle;
        DestroyStatus = WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYCONTEXT, &DestroyContext, sizeof(DestroyContext), NULL, 0);
        if (!NT_SUCCESS(DestroyStatus))
            DPRINT1("D3DKMTCreateContextVirtual: output validation failed 0x%08lX and context cleanup failed 0x%08lX\n", Status, DestroyStatus);
    }

Cleanup:
    ExFreePoolWithTag(Packet, TAG_WDDM_BRIDGE);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTSubmitCommand(
    _In_ CONST D3DKMT_SUBMITCOMMAND *pData)
{
    D3DKMT_SUBMITCOMMAND Captured;
    PRXGK_SUBMITCOMMAND_PACKET Packet;
    ULONG FlagsValue;
    ULONG HeaderSize;
    SIZE_T PacketSize;
    NTSTATUS Status;

    C_ASSERT(sizeof(D3DKMT_SUBMITCOMMANDFLAGS) == sizeof(FlagsValue));

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlCopyMemory(&FlagsValue, &Captured.Flags, sizeof(FlagsValue));

    /* TODO: NoKmdAccess submissions once a test-signing mode exists; without it Windows refuses them */
    if (Captured.Flags.NoKmdAccess)
        return STATUS_INVALID_PARAMETER;
    FlagsValue &= RXGK_SUBMITCOMMAND_SUPPORTED_FLAGS;

    if (Captured.BroadcastContextCount == 0 ||
        Captured.BroadcastContextCount > D3DDDI_MAX_BROADCAST_CONTEXT ||
        Captured.NumPrimaries > D3DDDI_MAX_WRITTEN_PRIMARIES)
    {
        return STATUS_INVALID_PARAMETER;
    }

    /*
     * As with CreateContextVirtual, NullRendering is not required here.  The
     * bridge polices what it can see -- one context, captured primaries, no present
     * history -- and leaves "may this context actually
     * execute?" to dxgkrnl, which answers it from the context's own creation
     * flags and the process's page tables.
     */
    if (Captured.BroadcastContextCount != 1 ||
        Captured.NumHistoryBuffers != 0)
    {
        return STATUS_NOT_SUPPORTED;
    }

    if (Captured.BroadcastContext[0] == 0 ||
        Captured.CommandLength == 0 ||
        Captured.Commands > MAXULONGLONG - Captured.CommandLength ||
        Captured.PrivateDriverDataSize > RXGK_WDDM_MAX_PRIVATE_DRIVER_DATA ||
        (Captured.PrivateDriverDataSize != 0 &&
         Captured.pPrivateDriverData == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    HeaderSize = Captured.NumPrimaries != 0
                     ? sizeof(RXGK_SUBMITCOMMAND_PACKET_V2) : sizeof(*Packet);
    Status = WddmBridgeSizeAdd(HeaderSize, Captured.PrivateDriverDataSize, &PacketSize);
    if (!NT_SUCCESS(Status))
        return Status;

    Packet = ExAllocatePoolWithTag(NonPagedPool, PacketSize, TAG_WDDM_BRIDGE);
    if (Packet == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Packet, PacketSize);
    Packet->Size = (ULONG)PacketSize;
    Packet->Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet->Commands = Captured.Commands;
    Packet->CommandLength = Captured.CommandLength;
    Packet->Flags = FlagsValue;
    Packet->PresentHistoryToken = Captured.PresentHistoryToken;
    Packet->ContextHandle = Captured.BroadcastContext[0];
    Packet->PrivateDriverDataSize = Captured.PrivateDriverDataSize;
    if (Captured.NumPrimaries != 0)
    {
        PRXGK_SUBMITCOMMAND_PACKET_V2 PacketV2 = (PVOID)Packet;

        Packet->Version = RXGK_SUBMITCOMMAND_PACKET_VERSION_2;
        PacketV2->NumPrimaries = Captured.NumPrimaries;
        RtlCopyMemory(PacketV2->WrittenPrimaries, Captured.WrittenPrimaries,
                      Captured.NumPrimaries * sizeof(Captured.WrittenPrimaries[0]));
    }
    if (Captured.PrivateDriverDataSize != 0)
    {
        Packet->PrivateDriverDataOffset = HeaderSize;
        Status = WddmBridgeSafeCopyFrom((PUCHAR)Packet + Packet->PrivateDriverDataOffset, Captured.pPrivateDriverData, Captured.PrivateDriverDataSize);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }

    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_SUBMITCOMMAND, Packet, (ULONG)PacketSize, NULL, 0);

Cleanup:
    ExFreePoolWithTag(Packet, TAG_WDDM_BRIDGE);
    return Status;
}

/* ---- Keyed mutexes ------------------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTCreateKeyedMutex(
    _Inout_ D3DKMT_CREATEKEYEDMUTEX *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_CREATEKEYEDMUTEX, pData, sizeof(*pData), TRUE));
}

static NTSTATUS
WddmBridgeCaptureRuntimeData(
    _In_opt_ CONST VOID *UserBuffer,
    _In_ UINT Size,
    _Outptr_result_maybenull_ PVOID *Captured)
{
    SIZE_T CapturedSize;
    NTSTATUS Status;

    Status = WddmBridgeCaptureArray(UserBuffer, Size, sizeof(UCHAR), D3DKMT_BRIDGE_MAX_PRIVATE_BYTES, TRUE, FALSE, Captured, &CapturedSize);
    ASSERT(!NT_SUCCESS(Status) || (*Captured == NULL) == (Size == 0));
    return WddmBridgeRejectBadBuffer(Status);
}

NTSTATUS
APIENTRY
D3DKMTCreateKeyedMutex2(
    _Inout_ D3DKMT_CREATEKEYEDMUTEX2 *pData)
{
    D3DKMT_CREATEKEYEDMUTEX2 Captured;
    PVOID UserPrivateData;
    PVOID PrivateData = NULL;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured)));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeProbeForWrite(pData, sizeof(*pData)));
    if (!NT_SUCCESS(Status))
        return Status;
    UserPrivateData = Captured.pPrivateRuntimeData;
    Status = WddmBridgeCaptureRuntimeData(UserPrivateData, Captured.PrivateRuntimeDataSize, &PrivateData);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.pPrivateRuntimeData = PrivateData;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_CREATEKEYEDMUTEX2, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (PrivateData != NULL)
        ExFreePoolWithTag(PrivateData, TAG_WDDM_BRIDGE);
    if (NT_SUCCESS(Status) && Information != sizeof(Captured))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status))
    {
        Captured.pPrivateRuntimeData = UserPrivateData;
        Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured)));
    }
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTOpenKeyedMutex(
    _Inout_ D3DKMT_OPENKEYEDMUTEX *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_OPENKEYEDMUTEX, pData, sizeof(*pData), TRUE));
}

NTSTATUS
APIENTRY
D3DKMTOpenKeyedMutex2(
    _Inout_ D3DKMT_OPENKEYEDMUTEX2 *pData)
{
    D3DKMT_OPENKEYEDMUTEX2 Captured;
    PVOID UserPrivateData;
    PVOID PrivateData = NULL;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured)));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeProbeForWrite(pData, sizeof(*pData)));
    if (!NT_SUCCESS(Status))
        return Status;
    UserPrivateData = Captured.pPrivateRuntimeData;
    Status = WddmBridgeCaptureRuntimeData(UserPrivateData, Captured.PrivateRuntimeDataSize, &PrivateData);
    if (Status == STATUS_INSUFFICIENT_RESOURCES)
        return Status;
    /* Windows reads the opener's data only for a mutex created without any, so an unreadable buffer is dxgkrnl's call. */
    if (!NT_SUCCESS(Status))
        PrivateData = NULL;

    Captured.pPrivateRuntimeData = PrivateData;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_OPENKEYEDMUTEX2, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (PrivateData != NULL)
        ExFreePoolWithTag(PrivateData, TAG_WDDM_BRIDGE);
    if (NT_SUCCESS(Status) && Information != sizeof(Captured))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status))
    {
        Captured.pPrivateRuntimeData = UserPrivateData;
        Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured)));
    }
    return Status;
}

/* Opens the keyed mutex and synchronization object Open->hNtHandle carries next to its resource.
 * Open is a kernel copy whose private data pointer still belongs to the caller. */
NTSTATUS
WddmBridgeOpenSharedBundle(
    _Inout_ D3DKMT_OPENRESOURCEFROMNTHANDLE *Open)
{
    RXGK_OPENSHAREDBUNDLE_PACKET Packet;
    PVOID PrivateData = NULL;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    ASSERT((PVOID)Open > MmHighestUserAddress);
    Open->hKeyedMutex = 0;
    Open->hSyncObject = 0;
    Status = WddmBridgeCaptureRuntimeData(Open->pKeyedMutexPrivateRuntimeData, Open->KeyedMutexPrivateRuntimeDataSize, &PrivateData);
    if (Status == STATUS_INSUFFICIENT_RESOURCES)
        return Status;
    if (!NT_SUCCESS(Status))
        PrivateData = NULL;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = RXGK_OPENSHAREDBUNDLE_PACKET_V1_SIZE;
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.NtHandle = (ULONGLONG)(ULONG_PTR)Open->hNtHandle;
    Packet.hDevice = Open->hDevice;
    Packet.PrivateRuntimeData = (ULONGLONG)(ULONG_PTR)PrivateData;
    Packet.PrivateRuntimeDataSize = Open->KeyedMutexPrivateRuntimeDataSize;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_RXGK_OPENSHAREDBUNDLE, &Packet, sizeof(Packet), &Packet, sizeof(Packet), &Information);
    if (PrivateData != NULL)
        ExFreePoolWithTag(PrivateData, TAG_WDDM_BRIDGE);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Information == sizeof(Packet));
    ASSERT((Packet.hKeyedMutex == 0) == (Packet.hSyncObject == 0));
    Open->hKeyedMutex = Packet.hKeyedMutex;
    Open->hSyncObject = Packet.hSyncObject;
    return STATUS_SUCCESS;
}

static VOID
WddmBridgeCloseSharedBundle(
    _In_ CONST D3DKMT_OPENRESOURCEFROMNTHANDLE *Open)
{
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT SyncObject;
    D3DKMT_DESTROYKEYEDMUTEX KeyedMutex;
    WDDM_BRIDGE_TRUSTED_BUFFER Trusted;
    NTSTATUS Status;

    ASSERT((PVOID)Open > MmHighestUserAddress);
    ASSERT((Open->hKeyedMutex == 0) == (Open->hSyncObject == 0));
    if (Open->hSyncObject != 0)
    {
        SyncObject.hSyncObject = Open->hSyncObject;
        WddmBridgeTrustKernelBuffer(&Trusted, &SyncObject, sizeof(SyncObject));
        Status = D3DKMTDestroySynchronizationObject(&SyncObject);
        WddmBridgeDistrustKernelBuffer(&Trusted);
        if (!NT_SUCCESS(Status))
            DPRINT1("D3DKMT: destroying shared synchronization object 0x%X failed with 0x%08lX\n", SyncObject.hSyncObject, Status);
    }
    if (Open->hKeyedMutex != 0)
    {
        KeyedMutex.hKeyedMutex = Open->hKeyedMutex;
        WddmBridgeTrustKernelBuffer(&Trusted, &KeyedMutex, sizeof(KeyedMutex));
        Status = D3DKMTDestroyKeyedMutex(&KeyedMutex);
        WddmBridgeDistrustKernelBuffer(&Trusted);
        if (!NT_SUCCESS(Status))
            DPRINT1("D3DKMT: destroying shared keyed mutex 0x%X failed with 0x%08lX\n", KeyedMutex.hKeyedMutex, Status);
    }
}

/* The global share handle a secured NT handle stands for never reaches the caller; it only feeds the share-handle open and query */
static NTSTATUS
WddmBridgeResolveSharedResource(
    _In_ HANDLE NtHandle,
    _Out_ D3DKMT_HANDLE *GlobalShare)
{
    RXGK_RESOLVESHAREDRESOURCENTHANDLE_PACKET Packet;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    ASSERT(NtHandle != NULL);
    ASSERT(GlobalShare != NULL);

    *GlobalShare = 0;
    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = RXGK_RESOLVESHAREDRESOURCENTHANDLE_PACKET_V1_SIZE;
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.NtHandle = (ULONGLONG)(ULONG_PTR)NtHandle;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_RXGK_RESOLVESHAREDRESOURCENTHANDLE, &Packet, sizeof(Packet), &Packet, sizeof(Packet), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Packet) || Packet.GlobalShareHandle == 0)
        return STATUS_INFO_LENGTH_MISMATCH;
    *GlobalShare = Packet.GlobalShareHandle;
    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
D3DKMTOpenResourceFromNtHandle(
    _Inout_ D3DKMT_OPENRESOURCEFROMNTHANDLE *pData)
{
    D3DKMT_OPENRESOURCEFROMNTHANDLE Captured;
    D3DKMT_OPENRESOURCE OpenResource;
    D3DKMT_HANDLE GlobalShare;
    WDDM_BRIDGE_TRUSTED_BUFFER Trusted;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured)));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hDevice == 0 || Captured.hNtHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeProbeForWrite(pData, sizeof(*pData)));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeResolveSharedResource(Captured.hNtHandle, &GlobalShare);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&OpenResource, sizeof(OpenResource));
    OpenResource.hDevice = Captured.hDevice;
    OpenResource.hGlobalShare = GlobalShare;
    OpenResource.NumAllocations = Captured.NumAllocations;
    OpenResource.pOpenAllocationInfo2 = Captured.pOpenAllocationInfo2;
    OpenResource.pPrivateRuntimeData = Captured.pPrivateRuntimeData;
    OpenResource.PrivateRuntimeDataSize = Captured.PrivateRuntimeDataSize;
    OpenResource.pResourcePrivateDriverData = Captured.pResourcePrivateDriverData;
    OpenResource.ResourcePrivateDriverDataSize = Captured.ResourcePrivateDriverDataSize;
    OpenResource.pTotalPrivateDriverDataBuffer = Captured.pTotalPrivateDriverDataBuffer;
    OpenResource.TotalPrivateDriverDataBufferSize = Captured.TotalPrivateDriverDataBufferSize;

    Status = WddmBridgeOpenSharedBundle(&Captured);
    if (!NT_SUCCESS(Status))
        return Status;
    WddmBridgeTrustKernelBuffer(&Trusted, &OpenResource, sizeof(OpenResource));
    Status = D3dkmtBridgeOpenResourceEntries2(&OpenResource);
    WddmBridgeDistrustKernelBuffer(&Trusted);
    if (!NT_SUCCESS(Status))
    {
        WddmBridgeCloseSharedBundle(&Captured);
        return Status;
    }
    ASSERT(OpenResource.hResource != 0);

    Captured.NumAllocations = OpenResource.NumAllocations;
    Captured.PrivateRuntimeDataSize = OpenResource.PrivateRuntimeDataSize;
    Captured.ResourcePrivateDriverDataSize = OpenResource.ResourcePrivateDriverDataSize;
    Captured.TotalPrivateDriverDataBufferSize = OpenResource.TotalPrivateDriverDataBufferSize;
    Captured.hResource = OpenResource.hResource;
    return WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured)));
}

NTSTATUS
APIENTRY
D3DKMTQueryResourceInfoFromNtHandle(
    _Inout_ D3DKMT_QUERYRESOURCEINFOFROMNTHANDLE *pData)
{
    D3DKMT_QUERYRESOURCEINFOFROMNTHANDLE Captured;
    D3DKMT_QUERYRESOURCEINFO Query;
    D3DKMT_HANDLE GlobalShare;
    WDDM_BRIDGE_TRUSTED_BUFFER Trusted;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured)));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.hDevice == 0 || Captured.hNtHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeProbeForWrite(pData, sizeof(*pData)));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeResolveSharedResource(Captured.hNtHandle, &GlobalShare);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Query, sizeof(Query));
    Query.hDevice = Captured.hDevice;
    Query.hGlobalShare = GlobalShare;
    Query.pPrivateRuntimeData = Captured.pPrivateRuntimeData;
    Query.PrivateRuntimeDataSize = Captured.PrivateRuntimeDataSize;
    WddmBridgeTrustKernelBuffer(&Trusted, &Query, sizeof(Query));
    Status = D3DKMTQueryResourceInfo(&Query);
    WddmBridgeDistrustKernelBuffer(&Trusted);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.PrivateRuntimeDataSize = Query.PrivateRuntimeDataSize;
    Captured.TotalPrivateDriverDataSize = Query.TotalPrivateDriverDataSize;
    Captured.ResourcePrivateDriverDataSize = Query.ResourcePrivateDriverDataSize;
    Captured.NumAllocations = Query.NumAllocations;
    return WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured)));
}

static NTSTATUS
WddmBridgeCaptureShareName(
    _In_ PCUNICODE_STRING UserName,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PUNICODE_STRING Name)
{
    UNICODE_STRING Captured;
    NTSTATUS Status = STATUS_SUCCESS;

    RtlZeroMemory(Name, sizeof(*Name));
    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(UserName, sizeof(*UserName), sizeof(ULONG));
        Captured = *UserName;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.Length % sizeof(WCHAR) != 0 || Captured.Length > Captured.MaximumLength)
        return STATUS_INVALID_PARAMETER;
    if (Captured.Length == 0)
        return STATUS_SUCCESS;

    Name->Buffer = ExAllocatePoolWithTag(PagedPool, Captured.Length, TAG_WDDM_BRIDGE);
    if (Name->Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForRead(Captured.Buffer, Captured.Length, sizeof(WCHAR));
        RtlCopyMemory(Name->Buffer, Captured.Buffer, Captured.Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Name->Buffer, TAG_WDDM_BRIDGE);
        Name->Buffer = NULL;
        return Status;
    }
    Name->Length = Captured.Length;
    Name->MaximumLength = Captured.Length;
    return STATUS_SUCCESS;
}

/* dxgkrnl validates the attributes and the objects and inserts the handle into the caller's table; the name and descriptor it reads are captured copies */
NTSTATUS
APIENTRY
D3DKMTShareObjects(
    _In_range_(1, D3DKMT_MAX_OBJECTS_PER_HANDLE) UINT cObjects,
    _In_reads_(cObjects) CONST D3DKMT_HANDLE *hObjects,
    _In_ POBJECT_ATTRIBUTES pObjectAttributes,
    _In_ DWORD dwDesiredAccess,
    _Out_ HANDLE *phSharedNtHandle)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    RXGK_SHAREOBJECTS_PACKET Packet;
    OBJECT_ATTRIBUTES Attributes;
    PSECURITY_DESCRIPTOR SecurityDescriptor = NULL;
    UNICODE_STRING Name;
    BOOLEAN Named = FALSE;
    HANDLE Shared;
    ULONG_PTR Information = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    UINT Index;

    if (cObjects == 0 || cObjects > D3DKMT_MAX_OBJECTS_PER_HANDLE || hObjects == NULL ||
        pObjectAttributes == NULL || phSharedNtHandle == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(&Packet, sizeof(Packet));
    RtlZeroMemory(&Name, sizeof(Name));
    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(hObjects, cObjects * sizeof(*hObjects), sizeof(ULONG));
            ProbeForRead(pObjectAttributes, sizeof(*pObjectAttributes), sizeof(ULONG));
            ProbeForWrite(phSharedNtHandle, sizeof(*phSharedNtHandle), sizeof(ULONG));
        }
        for (Index = 0; Index < cObjects; Index++)
            Packet.ObjectHandles[Index] = hObjects[Index];
        Attributes = *pObjectAttributes;
        *phSharedNtHandle = NULL;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Attributes.Length != sizeof(Attributes))
        return STATUS_INVALID_PARAMETER;

    if (Attributes.ObjectName != NULL)
    {
        Status = WddmBridgeCaptureShareName(Attributes.ObjectName, PreviousMode, &Name);
        if (!NT_SUCCESS(Status))
            return Status;
        Named = TRUE;
    }
    if (Attributes.SecurityDescriptor != NULL)
    {
        Status = SeCaptureSecurityDescriptor(Attributes.SecurityDescriptor, PreviousMode, PagedPool, TRUE, &SecurityDescriptor);
        if (!NT_SUCCESS(Status))
        {
            if (Name.Buffer != NULL)
                ExFreePoolWithTag(Name.Buffer, TAG_WDDM_BRIDGE);
            return Status;
        }
    }

    Packet.Size = RXGK_SHAREOBJECTS_PACKET_V3_SIZE;
    Packet.Version = RXGK_SHAREOBJECTS_PACKET_VERSION_3;
    Packet.ObjectCount = cObjects;
    Packet.DesiredAccess = dwDesiredAccess;
    Packet.ObjectAttributesPresent = 1;
    Packet.Attributes = Attributes.Attributes;
    Packet.SecurityDescriptor = (ULONGLONG)(ULONG_PTR)SecurityDescriptor;
    Packet.RootDirectory = (ULONGLONG)(ULONG_PTR)Attributes.RootDirectory;
    Packet.ObjectName = Named ? (ULONGLONG)(ULONG_PTR)&Name : 0;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_SHAREOBJECTS, &Packet, sizeof(Packet), &Packet, sizeof(Packet), &Information);
    if (SecurityDescriptor != NULL)
        SeReleaseSecurityDescriptor(SecurityDescriptor, PreviousMode, TRUE);
    if (Name.Buffer != NULL)
        ExFreePoolWithTag(Name.Buffer, TAG_WDDM_BRIDGE);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Packet.SharedNtHandle == 0 || Packet.SharedNtHandle > (ULONGLONG)(ULONG_PTR)-1)
        return STATUS_INFO_LENGTH_MISMATCH;
    Shared = (HANDLE)(ULONG_PTR)Packet.SharedNtHandle;
    if (Information != RXGK_SHAREOBJECTS_PACKET_V3_SIZE)
    {
        ZwClose(Shared);
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    _SEH2_TRY
    {
        *phSharedNtHandle = Shared;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        ZwClose(Shared);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTDestroyKeyedMutex(
    _In_ CONST D3DKMT_DESTROYKEYEDMUTEX *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_DESTROYKEYEDMUTEX, (PVOID)pData, sizeof(*pData), FALSE));
}

/*
 * Acquire can block for as long as the caller's timeout allows, so the timeout
 * pointer must not be dereferenced in the kernel through a user address: it is
 * captured here and the captured copy travels with the request.
 */
NTSTATUS
APIENTRY
D3DKMTAcquireKeyedMutex(
    _Inout_ D3DKMT_ACQUIREKEYEDMUTEX *pData)
{
    D3DKMT_ACQUIREKEYEDMUTEX Captured;
    LARGE_INTEGER Timeout;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured)));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.pTimeout != NULL)
    {
        Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyFrom(&Timeout, Captured.pTimeout, sizeof(Timeout)));
        if (!NT_SUCCESS(Status))
            return Status;
        Captured.pTimeout = &Timeout;
    }

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_ACQUIREKEYEDMUTEX, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (NT_SUCCESS(Status) && Status != STATUS_TIMEOUT && Information != sizeof(Captured))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status) && Status != STATUS_TIMEOUT)
    {
        NTSTATUS CopyStatus = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_ACQUIREKEYEDMUTEX, FenceValue),
                                                   &Captured.FenceValue, sizeof(Captured.FenceValue));
        if (!NT_SUCCESS(CopyStatus))
            Status = CopyStatus;
    }
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTAcquireKeyedMutex2(
    _Inout_ D3DKMT_ACQUIREKEYEDMUTEX2 *pData)
{
    D3DKMT_ACQUIREKEYEDMUTEX2 Captured;
    LARGE_INTEGER Timeout;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured)));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.PrivateRuntimeDataSize != 0 && Captured.pPrivateRuntimeData == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Captured.PrivateRuntimeDataSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES)
        return STATUS_INVALID_PARAMETER;
    if (Captured.pTimeout != NULL)
    {
        Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyFrom(&Timeout, Captured.pTimeout, sizeof(Timeout)));
        if (!NT_SUCCESS(Status))
            return Status;
        Captured.pTimeout = &Timeout;
    }
    if (Captured.PrivateRuntimeDataSize != 0)
    {
        Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeProbeForWrite(Captured.pPrivateRuntimeData, Captured.PrivateRuntimeDataSize));
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_ACQUIREKEYEDMUTEX2, &Captured, sizeof(Captured), &Captured, sizeof(Captured), &Information);
    if (NT_SUCCESS(Status) && Status != STATUS_TIMEOUT)
    {
        NTSTATUS CopyStatus = WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_ACQUIREKEYEDMUTEX2, FenceValue),
                                                   &Captured.FenceValue, sizeof(Captured.FenceValue));
        if (!NT_SUCCESS(CopyStatus))
            Status = CopyStatus;
    }
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTReleaseKeyedMutex(
    _Inout_ D3DKMT_RELEASEKEYEDMUTEX *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_RELEASEKEYEDMUTEX, pData, sizeof(*pData), FALSE));
}

NTSTATUS
APIENTRY
D3DKMTReleaseKeyedMutex2(
    _Inout_ D3DKMT_RELEASEKEYEDMUTEX2 *pData)
{
    D3DKMT_RELEASEKEYEDMUTEX2 Captured;
    PVOID PrivateData = NULL;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured)));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeCaptureRuntimeData(Captured.pPrivateRuntimeData, Captured.PrivateRuntimeDataSize, &PrivateData);
    if (!NT_SUCCESS(Status))
        return Status;

    Captured.pPrivateRuntimeData = PrivateData;
    Status = WddmBridgeSendIoctl(IOCTL_D3DKMT_RELEASEKEYEDMUTEX2, &Captured, sizeof(Captured), NULL, 0);
    if (PrivateData != NULL)
        ExFreePoolWithTag(PrivateData, TAG_WDDM_BRIDGE);
    return Status;
}


/* ---- Trim notification --------------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTRegisterTrimNotification(
    _Inout_ D3DKMT_REGISTERTRIMNOTIFICATION *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_REGISTERTRIMNOTIFICATION, pData, sizeof(*pData), TRUE));
}

NTSTATUS
APIENTRY
D3DKMTUnregisterTrimNotification(
    _Inout_ D3DKMT_UNREGISTERTRIMNOTIFICATION *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_UNREGISTERTRIMNOTIFICATION, pData, sizeof(*pData), FALSE));
}


/* ---- Hardware queues ----------------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTCreateHwQueue(
    _Inout_ D3DKMT_CREATEHWQUEUE *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_CREATEHWQUEUE, pData, sizeof(*pData), TRUE));
}

NTSTATUS
APIENTRY
D3DKMTDestroyHwQueue(
    _In_ CONST D3DKMT_DESTROYHWQUEUE *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_DESTROYHWQUEUE, (PVOID)pData, sizeof(*pData), FALSE));
}

NTSTATUS
APIENTRY
D3DKMTSubmitCommandToHwQueue(
    _In_ CONST D3DKMT_SUBMITCOMMANDTOHWQUEUE *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SUBMITCOMMANDTOHWQUEUE, (PVOID)pData, sizeof(*pData), FALSE));
}

NTSTATUS
APIENTRY
D3DKMTSubmitWaitForSyncObjectsToHwQueue(
    _In_ CONST D3DKMT_SUBMITWAITFORSYNCOBJECTSTOHWQUEUE *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SUBMITWAITFORSYNCOBJECTSTOHWQUEUE, (PVOID)pData, sizeof(*pData), FALSE));
}

NTSTATUS
APIENTRY
D3DKMTSubmitSignalSyncObjectsToHwQueue(
    _In_ CONST D3DKMT_SUBMITSIGNALSYNCOBJECTSTOHWQUEUE *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SUBMITSIGNALSYNCOBJECTSTOHWQUEUE, (PVOID)pData, sizeof(*pData), FALSE));
}

NTSTATUS
APIENTRY
D3DKMTSubmitPresentBltToHwQueue(
    _In_ CONST D3DKMT_SUBMITPRESENTBLTTOHWQUEUE *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SUBMITPRESENTBLTTOHWQUEUE, (PVOID)pData, sizeof(*pData), FALSE));
}

NTSTATUS
APIENTRY
D3DKMTSubmitPresentToHwQueue(
    _Inout_ D3DKMT_SUBMITPRESENTTOHWQUEUE *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SUBMITPRESENTTOHWQUEUE, pData, sizeof(*pData), FALSE));
}


/* ---- Clock calibration, reservation, process priority -------------------- */

NTSTATUS
APIENTRY
D3DKMTQueryClockCalibration(
    _Inout_ D3DKMT_QUERYCLOCKCALIBRATION *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_QUERYCLOCKCALIBRATION, pData, sizeof(*pData), TRUE));
}

NTSTATUS
APIENTRY
D3DKMTChangeVideoMemoryReservation(
    _In_ CONST D3DKMT_CHANGEVIDEOMEMORYRESERVATION *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_CHANGEVIDEOMEMORYRESERVATION, (PVOID)pData, sizeof(*pData), FALSE));
}

NTSTATUS
APIENTRY
D3DKMTSetStablePowerState(
    _In_ CONST D3DKMT_SETSTABLEPOWERSTATE *pData)
{
    return WddmBridgeRejectBadBuffer(WddmBridgeCaptureFixedIoctl(IOCTL_D3DKMT_SETSTABLEPOWERSTATE, (PVOID)pData, sizeof(*pData), FALSE));
}

/* These two take loose arguments, so the request is packed here rather than
 * pointing the kernel at anything of the caller's. */
NTSTATUS
APIENTRY
D3DKMTSetProcessSchedulingPriorityClass(
    _In_ HANDLE hProcess,
    _In_ D3DKMT_SCHEDULINGPRIORITYCLASS Class)
{
    DXGKP_PROCESS_PRIORITY_REQUEST Request;

    Request.hProcess = hProcess;
    Request.Class = Class;
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_SETPROCESSSCHEDULINGPRIORITYCLASS, &Request, sizeof(Request), NULL, 0);
}

NTSTATUS
APIENTRY
D3DKMTGetProcessSchedulingPriorityClass(
    _In_ HANDLE hProcess,
    _Out_ D3DKMT_SCHEDULINGPRIORITYCLASS *pClass)
{
    DXGKP_PROCESS_PRIORITY_REQUEST Request;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pClass == NULL)
        return STATUS_INVALID_PARAMETER;
    Request.hProcess = hProcess;
    Request.Class = D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_GETPROCESSSCHEDULINGPRIORITYCLASS,
                                                &Request, sizeof(Request), &Request, sizeof(Request), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Request))
        return STATUS_INFO_LENGTH_MISMATCH;
    return WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyTo(pClass, &Request.Class, sizeof(*pClass)));
}

/* ---- WDDM 3.2 feature support ------------------------------------------- */

NTSTATUS
APIENTRY
D3DKMTIsFeatureEnabled(
    _Inout_ struct _D3DKMT_ISFEATUREENABLED *pData)
{
#if (LIBERNT_WDDM_TARGET_LEVEL < 3200)
    UNREFERENCED_PARAMETER(pData);
    return STATUS_NOT_SUPPORTED;
#else
    D3DKMT_ISFEATUREENABLED Captured;
    DXGK_ISFEATUREENABLED_RESULT Result;
    RXGK_ISFEATUREENABLED_PACKET Packet;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    if (pData == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = WddmBridgeSafeProbeForWrite(
                 (PUCHAR)pData +
                     FIELD_OFFSET(D3DKMT_ISFEATUREENABLED, Result),
                 sizeof(Captured.Result));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.AdapterHandle = Captured.hAdapter;
    Packet.FeatureId = (ULONG)Captured.FeatureId;
    Status = WddmBridgeSendIoctlWithInformation(
                 IOCTL_D3DKMT_ISFEATUREENABLED,
                 &Packet,
                 sizeof(Packet),
                 &Packet,
                 sizeof(Packet),
                 &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Packet))
        return STATUS_INFO_LENGTH_MISMATCH;
    if ((Packet.ResultValue &
         ~RXGK_ISFEATUREENABLED_RESULT_VALID_MASK) != 0)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }

    RtlZeroMemory(&Result, sizeof(Result));
    Result.Version = Packet.ResultVersion;
    Result.Value = Packet.ResultValue;
    return WddmBridgeSafeCopyTo(
               (PUCHAR)pData +
                   FIELD_OFFSET(D3DKMT_ISFEATUREENABLED, Result),
               &Result,
               sizeof(Result));
#endif
}

NTSTATUS
APIENTRY
D3DKMTSetFSEBlock(_In_ CONST struct _D3DKMT_SETFSEBLOCK *pData)
{
#if (LIBERNT_WDDM_TARGET_LEVEL < 2100)
    UNREFERENCED_PARAMETER(pData);
    return STATUS_NOT_SUPPORTED;
#else
    UNREFERENCED_PARAMETER(pData);
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_SETFSEBLOCK, NULL, 0, NULL, 0);
#endif
}

NTSTATUS
APIENTRY
D3DKMTQueryFSEBlock(_Inout_ struct _D3DKMT_QUERYFSEBLOCK *pData)
{
#if (LIBERNT_WDDM_TARGET_LEVEL < 2100)
    UNREFERENCED_PARAMETER(pData);
    return STATUS_NOT_SUPPORTED;
#else
    UNREFERENCED_PARAMETER(pData);
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_QUERYFSEBLOCK, NULL, 0, NULL, 0);
#endif
}

NTSTATUS
APIENTRY
D3DKMTCreateHwContext(_Inout_ struct _D3DKMT_CREATEHWCONTEXT *pData)
{
#if (LIBERNT_WDDM_TARGET_LEVEL < 2200)
    UNREFERENCED_PARAMETER(pData);
    return STATUS_NOT_IMPLEMENTED;
#else
    UNREFERENCED_PARAMETER(pData);
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_CREATEHWCONTEXT, NULL, 0, NULL, 0);
#endif
}

NTSTATUS
APIENTRY
D3DKMTDestroyHwContext(_In_ CONST struct _D3DKMT_DESTROYHWCONTEXT *pData)
{
#if (LIBERNT_WDDM_TARGET_LEVEL < 2200)
    UNREFERENCED_PARAMETER(pData);
    return STATUS_NOT_IMPLEMENTED;
#else
    UNREFERENCED_PARAMETER(pData);
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_DESTROYHWCONTEXT, NULL, 0, NULL, 0);
#endif
}

NTSTATUS
APIENTRY
D3DKMTSetMonitorColorSpaceTransform(_In_ struct _D3DKMT_SET_COLORSPACE_TRANSFORM *pData)
{
#if (LIBERNT_WDDM_TARGET_LEVEL < 2300)
    UNREFERENCED_PARAMETER(pData);
    return STATUS_NOT_SUPPORTED;
#else
    UNREFERENCED_PARAMETER(pData);
    return WddmBridgeSendIoctl(IOCTL_D3DKMT_SETMONITORCOLORSPACETRANSFORM, NULL, 0, NULL, 0);
#endif
}

static NTSTATUS
D3dkmtSendPublicOperation(_In_ RXGK_PUBLIC_OPERATION Operation, _In_ ULONG Handle0, _In_ ULONG Handle1, _In_ ULONG Flags, _In_ ULONG DataSize, _In_ ULONGLONG Pointer0, _In_ ULONGLONG Value0, _Out_opt_ PRXGK_PUBLIC_OPERATION_PACKET Result)
{
    RXGK_PUBLIC_OPERATION_PACKET Packet;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = sizeof(Packet);
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.Operation = Operation;
    Packet.Handle0 = Handle0;
    Packet.Handle1 = Handle1;
    Packet.Flags = Flags;
    Packet.DataSize = DataSize;
    Packet.Pointer0 = Pointer0;
    Packet.Value0 = Value0;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_D3DKMT_PUBLIC_OPERATION, &Packet, sizeof(Packet), &Packet, sizeof(Packet), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Packet))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Result != NULL)
        *Result = Packet;
    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
D3DKMTConfigureSharedResource(_In_ const D3DKMT_CONFIGURESHAREDRESOURCE *pData)
{
    D3DKMT_CONFIGURESHAREDRESOURCE Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hDevice == 0 || Captured.hResource == 0 || Captured.IsDwm > TRUE || Captured.AllowAccess > TRUE || (!Captured.IsDwm && Captured.hProcess == NULL))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicConfigureSharedResource, Captured.hDevice, Captured.hResource, (Captured.IsDwm ? 1U : 0U) | (Captured.AllowAccess ? 2U : 0U), 0, (ULONGLONG)(ULONG_PTR)Captured.hProcess, 0, NULL);
}

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)

NTSTATUS
APIENTRY
D3DKMTAdjustFullscreenGamma(_In_ D3DKMT_ADJUSTFULLSCREENGAMMA *pData)
{
    D3DKMT_ADJUSTFULLSCREENGAMMA Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hAdapter == 0)
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicAdjustFullscreenGamma, Captured.hAdapter, Captured.VidPnSourceId, 0, 0, 0, 0, NULL);
}

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2300)

NTSTATUS
APIENTRY
D3DKMTCreateProtectedSession(_Inout_ D3DKMT_CREATEPROTECTEDSESSION *pData)
{
    D3DKMT_CREATEPROTECTEDSESSION Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hDevice == 0 || Captured.hSyncObject == 0 || Captured.PrivateDriverDataSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES || Captured.PrivateRuntimeDataSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES || (Captured.PrivateDriverDataSize != 0 && Captured.pPrivateDriverData == NULL) || (Captured.PrivateRuntimeDataSize != 0 && Captured.pPrivateRuntimeData == NULL))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicCreateProtectedSession, Captured.hDevice, Captured.hSyncObject, 0, Captured.PrivateDriverDataSize, (ULONGLONG)(ULONG_PTR)Captured.pPrivateDriverData, Captured.PrivateRuntimeDataSize, NULL);
}

NTSTATUS
APIENTRY
D3DKMTDestroyProtectedSession(_Inout_ D3DKMT_DESTROYPROTECTEDSESSION *pData)
{
    D3DKMT_DESTROYPROTECTEDSESSION Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hHandle == 0)
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicDestroyProtectedSession, Captured.hHandle, 0, 0, 0, 0, 0, NULL);
}

#endif

NTSTATUS
APIENTRY
D3DKMTFlushHeapTransitions(_In_ D3DKMT_FLUSHHEAPTRANSITIONS *pData)
{
    D3DKMT_FLUSHHEAPTRANSITIONS Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hAdapter == 0)
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicFlushHeapTransitions, Captured.hAdapter, 0, 0, 0, 0, 0, NULL);
}

NTSTATUS
APIENTRY
D3DKMTMarkDeviceAsError(_In_ D3DKMT_MARKDEVICEASERROR *pData)
{
    D3DKMT_MARKDEVICEASERROR Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hDevice == 0 || (Captured.Reason != D3DKMT_DEVICE_ERROR_REASON_GENERIC && Captured.Reason != D3DKMT_DEVICE_ERROR_REASON_DRIVER_ERROR))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicMarkDeviceAsError, Captured.hDevice, 0, (ULONG)Captured.Reason, 0, 0, 0, NULL);
}

NTSTATUS
APIENTRY
D3DKMTSetHwProtectionTeardownRecovery(_In_ D3DKMT_SETHWPROTECTIONTEARDOWNRECOVERY *pData)
{
    D3DKMT_SETHWPROTECTIONTEARDOWNRECOVERY Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendPublicOperation(RxgkPublicSetHwProtectionTeardownRecovery, Captured.hAdapter, 0, Captured.Recovered ? 1U : 0U, 0, 0, 0, NULL);
}

NTSTATUS
APIENTRY
D3DKMTSetVidPnSourceHwProtection(_In_ D3DKMT_SETVIDPNSOURCEHWPROTECTION *pData)
{
    D3DKMT_SETVIDPNSOURCEHWPROTECTION Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hAdapter == 0 || (Captured.HwProtected != FALSE && Captured.HwProtected != TRUE))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicSetVidPnSourceHwProtection, Captured.hAdapter, Captured.VidPnSourceId, Captured.HwProtected ? 1U : 0U, 0, 0, 0, NULL);
}

#endif

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2100)

NTSTATUS
APIENTRY
D3DKMTQueryProcessOfferInfo(_Inout_ D3DKMT_QUERYPROCESSOFFERINFO *pData)
{
    D3DKMT_QUERYPROCESSOFFERINFO Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.cbSize == 0)
        return STATUS_INVALID_PARAMETER;
    if (Captured.hProcess == NULL)
        return STATUS_INVALID_HANDLE;
    return D3dkmtSendPublicOperation(RxgkPublicQueryProcessOfferInfo, 0, 0, 0, Captured.cbSize, (ULONGLONG)(ULONG_PTR)Captured.hProcess, 0, NULL);
}

NTSTATUS
APIENTRY
D3DKMTTrimProcessCommitment(_Inout_ D3DKMT_TRIMPROCESSCOMMITMENT *pData)
{
    D3DKMT_TRIMPROCESSCOMMITMENT Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.cbSize == 0 || Captured.Flags.Reserved != 0)
        return STATUS_INVALID_PARAMETER;
    if (Captured.hProcess == NULL)
        return STATUS_INVALID_HANDLE;
    return D3dkmtSendPublicOperation(RxgkPublicTrimProcessCommitment, 0, 0, Captured.Flags.Value, Captured.cbSize, (ULONGLONG)(ULONG_PTR)Captured.hProcess, Captured.DecommitRequested, NULL);
}

#endif

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)

NTSTATUS
APIENTRY
D3DKMTGetPostCompositionCaps(_Inout_ D3DKMT_GET_POST_COMPOSITION_CAPS *pData)
{
    D3DKMT_GET_POST_COMPOSITION_CAPS Captured;
    RXGK_PUBLIC_OPERATION_PACKET Result;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hAdapter == 0)
        return STATUS_INVALID_PARAMETER;
    Status = D3dkmtSendPublicOperation(RxgkPublicGetPostCompositionCaps, Captured.hAdapter, Captured.VidPnSourceId, 0, 0, 0, 0, &Result);
    if (!NT_SUCCESS(Status))
        return Status;
    return WddmBridgeSafeCopyTo((PUCHAR)pData + FIELD_OFFSET(D3DKMT_GET_POST_COMPOSITION_CAPS, MaxStretchFactor), &Result.Value0, 2 * sizeof(float));
}

#endif

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2300)

NTSTATUS
APIENTRY
D3DKMTGetProcessDeviceRemovalSupport(_Inout_ D3DKMT_GETPROCESSDEVICEREMOVALSUPPORT *pData)
{
    D3DKMT_GETPROCESSDEVICEREMOVALSUPPORT Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hProcess == NULL)
        return STATUS_INVALID_HANDLE;
    return D3dkmtSendPublicOperation(RxgkPublicGetProcessDeviceRemovalSupport, 0, 0, 0, 0, (ULONGLONG)(ULONG_PTR)Captured.hProcess, (ULONGLONG)Captured.AdapterLuid.LowPart | ((ULONGLONG)(ULONG)Captured.AdapterLuid.HighPart << 32), NULL);
}

NTSTATUS
APIENTRY
D3DKMTOpenKeyedMutexFromNtHandle(_Inout_ D3DKMT_OPENKEYEDMUTEXFROMNTHANDLE *pData)
{
    D3DKMT_OPENKEYEDMUTEXFROMNTHANDLE Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hNtHandle == NULL)
        return STATUS_INVALID_HANDLE;
    Status = D3dkmtSendPublicOperation(RxgkPublicOpenKeyedMutexFromNtHandle, 0, 0, 0, Captured.PrivateRuntimeDataSize, (ULONGLONG)(ULONG_PTR)Captured.hNtHandle, 0, NULL);
    if (Status == STATUS_INVALID_HANDLE)
        return Status;
    if (Captured.PrivateRuntimeDataSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES || (Captured.PrivateRuntimeDataSize != 0 && Captured.pPrivateRuntimeData == NULL))
        return STATUS_INVALID_PARAMETER;
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTOpenProtectedSessionFromNtHandle(_Inout_ D3DKMT_OPENPROTECTEDSESSIONFROMNTHANDLE *pData)
{
    D3DKMT_OPENPROTECTEDSESSIONFROMNTHANDLE Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hNtHandle == NULL)
        return STATUS_INVALID_HANDLE;
    return D3dkmtSendPublicOperation(RxgkPublicOpenProtectedSessionFromNtHandle, 0, 0, 0, 0, (ULONGLONG)(ULONG_PTR)Captured.hNtHandle, 0, NULL);
}

NTSTATUS
APIENTRY
D3DKMTPresentRedirected(_In_ D3DKMT_PRESENT_REDIRECTED *pData)
{
    D3DKMT_PRESENT_REDIRECTED Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hSyncObj == 0 || Captured.hDevice == 0 || Captured.hSource == 0 || Captured.PrivateDriverDataSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES || (Captured.PrivateDriverDataSize != 0 && Captured.pPrivateDriverData == NULL))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicPresentRedirected, Captured.hDevice, Captured.hSyncObj, Captured.Flags.Value, Captured.PrivateDriverDataSize, (ULONGLONG)(ULONG_PTR)Captured.pPrivateDriverData, Captured.WaitedFenceValue, NULL);
}

NTSTATUS
APIENTRY
D3DKMTQueryProtectedSessionInfoFromNtHandle(_Inout_ D3DKMT_QUERYPROTECTEDSESSIONINFOFROMNTHANDLE *pData)
{
    D3DKMT_QUERYPROTECTEDSESSIONINFOFROMNTHANDLE Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hNtHandle == NULL)
        return STATUS_INVALID_HANDLE;
    Status = D3dkmtSendPublicOperation(RxgkPublicQueryProtectedSessionInfoFromNtHandle, 0, 0, 0, Captured.PrivateDriverDataSize, (ULONGLONG)(ULONG_PTR)Captured.hNtHandle, Captured.PrivateRuntimeDataSize, NULL);
    if (Status == STATUS_INVALID_HANDLE)
        return Status;
    if (Captured.PrivateDriverDataSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES || Captured.PrivateRuntimeDataSize > D3DKMT_BRIDGE_MAX_PRIVATE_BYTES || (Captured.PrivateDriverDataSize != 0 && Captured.pPrivateDriverData == NULL) || (Captured.PrivateRuntimeDataSize != 0 && Captured.pPrivateRuntimeData == NULL))
        return STATUS_INVALID_PARAMETER;
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTQueryProtectedSessionStatus(_Inout_ D3DKMT_QUERYPROTECTEDSESSIONSTATUS *pData)
{
    D3DKMT_QUERYPROTECTEDSESSIONSTATUS Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hHandle == 0)
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicQueryProtectedSessionStatus, Captured.hHandle, 0, 0, 0, 0, 0, NULL);
}

#endif

NTSTATUS
APIENTRY
D3DKMTQueryRemoteVidPnSourceFromGdiDisplayName(_Inout_ D3DKMT_QUERYREMOTEVIDPNSOURCEFROMGDIDISPLAYNAME *pData)
{
    D3DKMT_QUERYREMOTEVIDPNSOURCEFROMGDIDISPLAYNAME Captured;
    ULONG Index;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    for (Index = 0; Index < RTL_NUMBER_OF(Captured.DeviceName) && Captured.DeviceName[Index] != UNICODE_NULL; ++Index)
    {
    }
    if (Index == 0 || Index == RTL_NUMBER_OF(Captured.DeviceName))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicQueryRemoteVidPnSourceFromGdiDisplayName, 0, 0, 0, 0, 0, 0, NULL);
}

static BOOLEAN
D3dkmtFixedBufferIsZero(_In_reads_bytes_(Size) const BYTE *Buffer, _In_ SIZE_T Size)
{
    SIZE_T Index;

    for (Index = 0; Index < Size; ++Index)
    {
        if (Buffer[Index] != 0)
            return FALSE;
    }
    return TRUE;
}

#if (LIBERNT_WDDM_TARGET_LEVEL >= 3100)

NTSTATUS
APIENTRY
D3DKMTCreateNativeFence(_Inout_ D3DKMT_CREATENATIVEFENCE *pData)
{
    D3DKMT_CREATENATIVEFENCE Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hDevice == 0 || Captured.Flags.Value != 0 || !D3dkmtFixedBufferIsZero(Captured.Reserved, sizeof(Captured.Reserved)))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicCreateNativeFence, Captured.hDevice, 0, Captured.Flags.Value, 0, 0, 0, NULL);
}

static NTSTATUS
D3dkmtSendOutputDupl(_In_ RXGK_OUTPUTDUPL_OPERATION Operation, _In_ D3DKMT_HANDLE hAdapter,
                     _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId, _In_ ULONG SurfaceCount,
                     _In_reads_opt_(SurfaceCount) CONST D3DKMT_OUTPUTDUPL_KEYEDMUTEX *Surfaces,
                     _Out_opt_ PULONG RequiredSurfaceCount)
{
    RXGK_OUTPUTDUPL_PACKET Packet;
    ULONG_PTR Information = 0;
    NTSTATUS Status;
    ULONG Index;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = sizeof(Packet);
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.Operation = Operation;
    Packet.hAdapter = hAdapter;
    Packet.VidPnSourceId = VidPnSourceId;
    if (SurfaceCount > RTL_NUMBER_OF(Packet.Surfaces))
        return STATUS_INVALID_PARAMETER;
    Packet.SurfaceCount = SurfaceCount;
    for (Index = 0; Index < SurfaceCount; ++Index)
        Packet.Surfaces[Index] = (ULONGLONG)(ULONG_PTR)Surfaces[Index].hSharedSurfaceNt;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_RXGK_OUTPUTDUPL, &Packet, sizeof(Packet), &Packet, sizeof(Packet), &Information);
    if (Information != sizeof(Packet))
        return NT_SUCCESS(Status) ? STATUS_INFO_LENGTH_MISMATCH : Status;
    if (RequiredSurfaceCount != NULL)
        *RequiredSurfaceCount = Packet.RequiredSurfaceCount;
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTCreateOutputDupl(_In_ const D3DKMT_CREATE_OUTPUTDUPL *pData)
{
    D3DKMT_CREATE_OUTPUTDUPL Captured;
    ULONG Required = 0;
    NTSTATUS Status;
    NTSTATUS CopyStatus;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    Status = D3dkmtSendOutputDupl(RxgkOutputDuplCreate, Captured.hAdapter, Captured.VidPnSourceId,
                                  Captured.KeyedMutexCount, Captured.KeyedMutexs, &Required);
    if (Required == 0)
        return Status;
    Captured.RequiredKeyedMutexCount = Required;
    CopyStatus = WddmBridgeSafeCopyTo((PVOID)pData, &Captured, sizeof(Captured));
    return NT_SUCCESS(CopyStatus) ? Status : WddmBridgeRejectBadBuffer(CopyStatus);
}

NTSTATUS
APIENTRY
D3DKMTDestroyOutputDupl(_In_ const D3DKMT_DESTROY_OUTPUTDUPL *pData)
{
    D3DKMT_DESTROY_OUTPUTDUPL Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendOutputDupl(RxgkOutputDuplDestroy, Captured.hAdapter, Captured.VidPnSourceId, 0, NULL, NULL);
}

/* The frame entry points all begin with hAdapter and VidPnSourceId. */
static NTSTATUS
D3dkmtOutputDuplFrameAccess(_In_ CONST VOID *pData)
{
    struct { D3DKMT_HANDLE hAdapter; D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId; } Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendOutputDupl(RxgkOutputDuplFrameAccess, Captured.hAdapter, Captured.VidPnSourceId, 0, NULL, NULL);
}

NTSTATUS APIENTRY D3DKMTOutputDuplGetFrameInfo(_Inout_ D3DKMT_OUTPUTDUPL_GET_FRAMEINFO *pData) { return D3dkmtOutputDuplFrameAccess(pData); }
NTSTATUS APIENTRY D3DKMTOutputDuplGetMetaData(_Inout_ D3DKMT_OUTPUTDUPL_METADATA *pData) { return D3dkmtOutputDuplFrameAccess(pData); }
NTSTATUS APIENTRY D3DKMTOutputDuplGetPointerShapeData(_Inout_ D3DKMT_OUTPUTDUPL_GET_POINTER_SHAPE_DATA *pData) { return D3dkmtOutputDuplFrameAccess(pData); }
NTSTATUS APIENTRY D3DKMTOutputDuplReleaseFrame(_Inout_ D3DKMT_OUTPUTDUPL_RELEASE_FRAME *pData) { return D3dkmtOutputDuplFrameAccess(pData); }

NTSTATUS
APIENTRY
D3DKMTSharedPrimaryUnLockNotification(_In_ const D3DKMT_SHAREDPRIMARYUNLOCKNOTIFICATION *pData)
{
    D3DKMT_SHAREDPRIMARYUNLOCKNOTIFICATION Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendPublicOperation(RxgkPublicSharedPrimaryUnLockNotification, 0, Captured.VidPnSourceId, 0, 0, 0,
                                     ((ULONGLONG)(ULONG)Captured.AdapterLuid.HighPart << 32) | Captured.AdapterLuid.LowPart, NULL);
}

NTSTATUS
APIENTRY
D3DKMTCancelPresents(_In_ D3DKMT_CANCEL_PRESENTS *pData)
{
    D3DKMT_CANCEL_PRESENTS Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.cbSize != sizeof(Captured))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicCancelPresents, Captured.hDevice, 0, Captured.Operation, 0,
                                     Captured.BindId,
                                     ((ULONGLONG)(ULONG)Captured.CompSurfaceLuid.HighPart << 32) | Captured.CompSurfaceLuid.LowPart, NULL);
}

static NTSTATUS
D3dkmtOpenNtHandleByName(_In_ RXGK_PUBLIC_OPERATION Operation, _Inout_ D3DKMT_OPENNTHANDLEFROMNAME *pData)
{
    D3DKMT_OPENNTHANDLEFROMNAME Captured;
    RXGK_PUBLIC_OPERATION_PACKET Result;
    NTSTATUS Status;

    C_ASSERT(sizeof(D3DKMT_OPENNTHANDLEFROMNAME) == sizeof(D3DKMT_OPENSYNCOBJECTNTHANDLEFROMNAME));
    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    Status = D3dkmtSendPublicOperation(Operation, 0, 0, Captured.dwDesiredAccess, 0,
                                       (ULONGLONG)(ULONG_PTR)Captured.pObjAttrib, 0, &Result);
    if (!NT_SUCCESS(Status))
        return Status;
    Captured.hNtHandle = (HANDLE)(ULONG_PTR)Result.Pointer0;
    Status = WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        ZwClose(Captured.hNtHandle);
    return WddmBridgeRejectBadBuffer(Status);
}

NTSTATUS
APIENTRY
D3DKMTOpenNtHandleFromName(_Inout_ D3DKMT_OPENNTHANDLEFROMNAME *pData)
{
    return D3dkmtOpenNtHandleByName(RxgkPublicOpenNtHandleFromName, pData);
}

NTSTATUS
APIENTRY
D3DKMTOpenSyncObjectNtHandleFromName(_Inout_ D3DKMT_OPENSYNCOBJECTNTHANDLEFROMNAME *pData)
{
    return D3dkmtOpenNtHandleByName(RxgkPublicOpenSyncObjectNtHandleFromName, (D3DKMT_OPENNTHANDLEFROMNAME *)pData);
}

NTSTATUS
APIENTRY
D3DKMTOpenSyncObjectFromNtHandle(_Inout_ D3DKMT_OPENSYNCOBJECTFROMNTHANDLE *pData)
{
    D3DKMT_OPENSYNCOBJECTFROMNTHANDLE Captured;
    RXGK_PUBLIC_OPERATION_PACKET Result;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    Status = D3dkmtSendPublicOperation(RxgkPublicOpenSyncObjectFromNtHandle, 0, 0, 0, 0, (ULONGLONG)(ULONG_PTR)Captured.hNtHandle, 0, &Result);
    if (!NT_SUCCESS(Status))
        return Status;
    Captured.hSyncObject = Result.Handle1;
    return WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured)));
}

NTSTATUS
APIENTRY
D3DKMTOpenSyncObjectFromNtHandle2(_Inout_ D3DKMT_OPENSYNCOBJECTFROMNTHANDLE2 *pData)
{
    D3DKMT_OPENSYNCOBJECTFROMNTHANDLE2 Captured;
    RXGK_PUBLIC_OPERATION_PACKET Result;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    Status = D3dkmtSendPublicOperation(RxgkPublicOpenSyncObjectFromNtHandle2, Captured.hDevice, 0, Captured.Flags.Value, 0, (ULONGLONG)(ULONG_PTR)Captured.hNtHandle, 0, &Result);
    if (!NT_SUCCESS(Status))
        return Status;
    Captured.hSyncObject = Result.Handle1;
    Captured.MonitoredFence.FenceValueCPUVirtualAddress = (PVOID)(ULONG_PTR)Result.Pointer0;
    Captured.MonitoredFence.FenceValueGPUVirtualAddress = Result.Value0;
    return WddmBridgeRejectBadBuffer(WddmBridgeSafeCopyTo(pData, &Captured, sizeof(Captured)));
}

NTSTATUS
APIENTRY
D3DKMTOpenNativeFenceFromNtHandle(_Inout_ D3DKMT_OPENNATIVEFENCEFROMNTHANDLE *pData)
{
    D3DKMT_OPENNATIVEFENCEFROMNTHANDLE Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hNtHandle == NULL || Captured.hDevice == 0 || Captured.Flags.Value != 0 || !D3dkmtFixedBufferIsZero(Captured.Reserved, sizeof(Captured.Reserved)))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicOpenNativeFenceFromNtHandle, Captured.hDevice, 0, Captured.Flags.Value, 0, (ULONGLONG)(ULONG_PTR)Captured.hNtHandle, Captured.EngineAffinity, NULL);
}

NTSTATUS
APIENTRY
D3DKMTGetNativeFenceLogDetail(_Inout_ D3DKMT_GETNATIVEFENCELOGDETAIL *pData)
{
    D3DKMT_GETNATIVEFENCELOGDETAIL Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hHwQueue == 0 || Captured.Flags.Value != 0 || !D3dkmtFixedBufferIsZero(Captured.Reserved, sizeof(Captured.Reserved)))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicGetNativeFenceLogDetail, Captured.hHwQueue, 0, Captured.Flags.Value, 0, 0, 0, NULL);
}

NTSTATUS
APIENTRY
D3DKMTCreateDoorbell(_In_ D3DKMT_CREATE_DOORBELL *pData)
{
    D3DKMT_CREATE_DOORBELL Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hHwQueue == 0 || Captured.hRingBuffer == 0 || (Captured.Flags.Value & ~3U) != 0 || Captured.PrivateDriverDataSize > D3DDDI_DOORBELL_PRIVATEDATA_MAX_BYTES_WDDM3_1 || (Captured.PrivateDriverDataSize != 0 && Captured.PrivateDriverData == NULL))
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicCreateDoorbell, Captured.hHwQueue, Captured.hRingBuffer, Captured.Flags.Value, Captured.PrivateDriverDataSize, (ULONGLONG)(ULONG_PTR)Captured.PrivateDriverData, Captured.hRingBufferControl, NULL);
}

NTSTATUS
APIENTRY
D3DKMTConnectDoorbell(_In_ D3DKMT_CONNECT_DOORBELL *pData)
{
    D3DKMT_CONNECT_DOORBELL Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hDoorbell == 0 || Captured.Flags.Value != 0)
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicConnectDoorbell, Captured.hDoorbell, 0, Captured.Flags.Value, 0, 0, 0, NULL);
}

NTSTATUS
APIENTRY
D3DKMTDestroyDoorbell(_In_ D3DKMT_DESTROY_DOORBELL *pData)
{
    D3DKMT_DESTROY_DOORBELL Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hDoorbell == 0)
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicDestroyDoorbell, Captured.hDoorbell, 0, 0, 0, 0, 0, NULL);
}

NTSTATUS
APIENTRY
D3DKMTNotifyWorkSubmission(_In_ D3DKMT_NOTIFY_WORK_SUBMISSION *pData)
{
    D3DKMT_NOTIFY_WORK_SUBMISSION Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hDoorbell == 0 || Captured.Flags.Value != 0)
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicNotifyWorkSubmission, Captured.hDoorbell, 0, Captured.Flags.Value, 0, 0, 0, NULL);
}

#endif

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2600)

NTSTATUS
APIENTRY
D3DKMTOutputDuplPresentToHwQueue(_In_ const D3DKMT_OUTPUTDUPLPRESENTTOHWQUEUE *pData)
{
    D3DKMT_OUTPUTDUPLPRESENTTOHWQUEUE Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.hSource == 0 || Captured.BroadcastHwQueueCount == 0 || Captured.BroadcastHwQueueCount > D3DDDI_MAX_BROADCAST_CONTEXT || Captured.hHwQueues == NULL)
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendPublicOperation(RxgkPublicOutputDuplPresentToHwQueue, Captured.hSource, Captured.hIndirectHwQueue, Captured.Flags.Value, Captured.BroadcastHwQueueCount, (ULONGLONG)(ULONG_PTR)Captured.hHwQueues, 0, NULL);
}

#endif

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2400)

NTSTATUS
APIENTRY
D3DKMTRegisterVailProcess(_In_ GUID *Guid)
{
    GUID Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, Guid, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendPublicOperation(RxgkPublicRegisterVailProcess, 0, 0, 0, 0, 0, 0, NULL);
}

#endif

static NTSTATUS
D3dkmtSendSwapChain(
    _Inout_ PRXGK_SWAPCHAIN_PACKET Packet,
    _In_ RXGK_SWAPCHAIN_OPERATION Operation)
{
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    Packet->Size = sizeof(*Packet);
    Packet->Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet->Operation = Operation;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_RXGK_SWAPCHAIN, Packet, sizeof(*Packet), Packet, sizeof(*Packet), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(*Packet))
        return STATUS_INFO_LENGTH_MISMATCH;
    return Packet->Result;
}

static NTSTATUS
D3dkmtSendSwapChainHandle(
    _In_ RXGK_SWAPCHAIN_OPERATION Operation,
    _In_opt_ HANDLE SwapChain)
{
    RXGK_SWAPCHAIN_PACKET Packet;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.SwapChain = (ULONGLONG)(ULONG_PTR)SwapChain;
    return D3dkmtSendSwapChain(&Packet, Operation);
}

static VOID
D3dkmtCloseSwapChainSurfaces(
    _In_reads_(Count) CONST ULONGLONG *Surfaces,
    _In_ ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
        ZwClose((HANDLE)(ULONG_PTR)Surfaces[Index]);
}

NTSTATUS
APIENTRY
D3DKMTCreateSwapChain(_Inout_ D3DKMT_CREATESWAPCHAIN *pData)
{
    HANDLE Surfaces[RXGK_SWAPCHAIN_MAX_SURFACES];
    D3DKMT_CREATESWAPCHAIN Captured;
    RXGK_SWAPCHAIN_PACKET Packet;
    NTSTATUS Result;
    NTSTATUS Status;
    ULONG Index;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if ((UINT)Captured.bFailAcquireIfSurfaceBusy > 1 ||
        Captured.SurfaceCount == 0 ||
        Captured.SurfaceCount > RXGK_SWAPCHAIN_MAX_SURFACES ||
        Captured.pNtSurfaceHandles == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = WddmBridgeSafeCopyFrom(Surfaces, Captured.pNtSurfaceHandles, Captured.SurfaceCount * sizeof(HANDLE));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);

    RtlZeroMemory(&Packet, sizeof(Packet));
    if (Captured.bProducer)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_PRODUCER;
    if (Captured.bFailAcquireIfSurfaceBusy)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_FAIL_IF_BUSY;
    if (Captured.BufferAvailableEvent != NULL)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_EVENT;
    Packet.Data = (ULONGLONG)(ULONG_PTR)Captured.BufferAvailableEvent;
    Packet.hDevice = Captured.hDevice;
    Packet.DesiredAccess = Captured.DesiredAccess;
    Packet.SurfaceCount = Captured.SurfaceCount;
    Packet.ObjectAttributes = (ULONGLONG)(ULONG_PTR)Captured.pObjectAttributes;
    for (Index = 0; Index < Captured.SurfaceCount; ++Index)
        Packet.Surfaces[Index] = (ULONGLONG)(ULONG_PTR)Surfaces[Index];
    Result = WddmBridgeRejectBadBuffer(D3dkmtSendSwapChain(&Packet, RxgkSwapChainCreate));
    if (!NT_SUCCESS(Result))
        return Result;
    ASSERT(Packet.SwapChain != 0);

    Captured.hNtSwapChain = (HANDLE)(ULONG_PTR)Packet.SwapChain;
    Status = WddmBridgeSafeCopyTo(&pData->hNtSwapChain, &Captured.hNtSwapChain, sizeof(Captured.hNtSwapChain));
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Captured.hNtSwapChain);
        return WddmBridgeRejectBadBuffer(Status);
    }
    return Result;
}

NTSTATUS
APIENTRY
D3DKMTOpenSwapChain(_Inout_ D3DKMT_OPENSWAPCHAIN *pData)
{
    HANDLE Surfaces[RXGK_SWAPCHAIN_MAX_SURFACES];
    D3DKMT_OPENSWAPCHAIN Captured;
    RXGK_SWAPCHAIN_PACKET Packet;
    BOOLEAN ByName;
    NTSTATUS Result;
    NTSTATUS Status;
    ULONG Index;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);

    ByName = Captured.hNtSwapChain == NULL && Captured.pObjectAttributes != NULL;
    RtlZeroMemory(&Packet, sizeof(Packet));
    if (Captured.bProducer)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_PRODUCER;
    if (Captured.bFailAcquireIfSurfaceBusy)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_FAIL_IF_BUSY;
    if (Captured.BufferAvailableEvent != NULL)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_EVENT;
    Packet.Data = (ULONGLONG)(ULONG_PTR)Captured.BufferAvailableEvent;
    if (Captured.pNtSurfaceHandles == NULL)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_NO_BUFFER;
    if (ByName)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_BY_NAME;
    Packet.hDevice = Captured.hDevice;
    Packet.DesiredAccess = Captured.DesiredAccess;
    Packet.DesiredAccessTextures = Captured.DesiredAccessTextures;
    Packet.SurfaceCount = Captured.SurfaceCount;
    Packet.SwapChain = (ULONGLONG)(ULONG_PTR)Captured.hNtSwapChain;
    Packet.ObjectAttributes = (ULONGLONG)(ULONG_PTR)Captured.pObjectAttributes;
    Result = D3dkmtSendSwapChain(&Packet, RxgkSwapChainOpen);
    if (Result == STATUS_BUFFER_TOO_SMALL)
    {
        Captured.SurfaceCount = Packet.SurfaceCount;
        Status = WddmBridgeSafeCopyTo(&pData->SurfaceCount, &Captured.SurfaceCount, sizeof(Captured.SurfaceCount));
        return NT_SUCCESS(Status) ? Result : WddmBridgeRejectBadBuffer(Status);
    }
    Result = WddmBridgeRejectBadBuffer(Result);
    if (!NT_SUCCESS(Result))
        return Result;
    ASSERT(Packet.SurfaceCount == Captured.SurfaceCount && Packet.SurfaceCount <= RXGK_SWAPCHAIN_MAX_SURFACES);

    for (Index = 0; Index < Packet.SurfaceCount; ++Index)
        Surfaces[Index] = (HANDLE)(ULONG_PTR)Packet.Surfaces[Index];
    Status = WddmBridgeSafeCopyTo(Captured.pNtSurfaceHandles, Surfaces, Packet.SurfaceCount * sizeof(HANDLE));
    if (NT_SUCCESS(Status))
    {
        Captured.hNtSwapChain = (HANDLE)(ULONG_PTR)Packet.SwapChain;
        Status = WddmBridgeSafeCopyTo(&pData->hNtSwapChain, &Captured.hNtSwapChain, sizeof(Captured.hNtSwapChain));
    }
    if (!NT_SUCCESS(Status))
    {
        /* FIXME: the role the open registered stays taken when the caller's buffer cannot take the handles */
        D3dkmtCloseSwapChainSurfaces(Packet.Surfaces, Packet.SurfaceCount);
        if (ByName)
            ZwClose((HANDLE)(ULONG_PTR)Packet.SwapChain);
        return WddmBridgeRejectBadBuffer(Status);
    }
    return Result;
}

NTSTATUS
APIENTRY
D3DKMTAbandonSwapChain(_In_ D3DKMT_ABANDONSWAPCHAIN *pData)
{
    D3DKMT_ABANDONSWAPCHAIN Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendSwapChainHandle(RxgkSwapChainAbandon, Captured.hNtSwapChain);
}

NTSTATUS
APIENTRY
D3DKMTAcquireSwapChain(_Inout_ D3DKMT_ACQUIRESWAPCHAIN *pData)
{
    D3DKMT_ACQUIRESWAPCHAIN Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendSwapChainHandle(RxgkSwapChainAcquire, Captured.hNtSwapChain);
}

NTSTATUS
APIENTRY
D3DKMTReleaseSwapChain(_Inout_ D3DKMT_RELEASESWAPCHAIN *pData)
{
    D3DKMT_RELEASESWAPCHAIN Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendSwapChainHandle(RxgkSwapChainRelease, Captured.hNtSwapChain);
}

static NTSTATUS
D3dkmtSendNonSequential(
    _In_ HANDLE SwapChain,
    _In_ BOOL Producer)
{
    if (!Producer)
        return STATUS_INVALID_PARAMETER;
    return D3dkmtSendSwapChainHandle(RxgkSwapChainNonSequential, SwapChain);
}

NTSTATUS
APIENTRY
D3DKMTAddSurfaceToSwapChain(_Inout_ D3DKMT_ADDSURFACETOSWAPCHAIN *pData)
{
    D3DKMT_ADDSURFACETOSWAPCHAIN Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendNonSequential(Captured.hNtSwapChain, Captured.bProducer);
}

NTSTATUS
APIENTRY
D3DKMTRemoveSurfaceFromSwapChain(_In_ D3DKMT_REMOVESURFACEFROMSWAPCHAIN *pData)
{
    D3DKMT_REMOVESURFACEFROMSWAPCHAIN Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendNonSequential(Captured.hNtSwapChain, Captured.bProducer);
}

NTSTATUS
APIENTRY
D3DKMTUnOrderedPresentSwapChain(_In_ D3DKMT_UNORDEREDPRESENTSWAPCHAIN *pData)
{
    D3DKMT_UNORDEREDPRESENTSWAPCHAIN Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendNonSequential(Captured.hNtSwapChain, Captured.bProducer);
}

static NTSTATUS
D3dkmtCopyMetadataOut(
    _Inout_ D3DKMT_GETSETSWAPCHAINMETADATA *pData,
    _In_ CONST D3DKMT_GETSETSWAPCHAINMETADATA *Captured,
    _In_opt_ CONST VOID *Data,
    _In_ ULONG Copied,
    _In_ NTSTATUS Result,
    _In_ ULONG Stored)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Copied != 0)
        Status = WddmBridgeSafeCopyTo(Captured->pBuffer, Data, Copied);
    if (NT_SUCCESS(Status) && Result == STATUS_SUCCESS)
        Status = WddmBridgeSafeCopyTo(&pData->DataCopied, &Stored, sizeof(Stored));
    return NT_SUCCESS(Status) ? Result : WddmBridgeRejectBadBuffer(Status);
}

NTSTATUS
APIENTRY
D3DKMTGetSetSwapChainMetadata(_In_ D3DKMT_GETSETSWAPCHAINMETADATA *pData)
{
    D3DKMT_GETSETSWAPCHAINMETADATA Captured;
    RXGK_SWAPCHAIN_PACKET Packet;
    PVOID Data = NULL;
    ULONG DataSize;
    NTSTATUS Result;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.SwapChain = (ULONGLONG)(ULONG_PTR)Captured.hNtSwapChain;
    if (Captured.bSetMetaData)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_SET;
    if (Captured.bProducer)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_PRODUCER;
    if (Captured.bGlobalMetaData)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_GLOBAL;
    if (Captured.pBuffer == NULL)
        Packet.Flags |= RXGK_SWAPCHAIN_FLAG_NO_BUFFER;
    DataSize = min(Captured.BufferSize, RXGK_SWAPCHAIN_MAX_METADATA);
    Packet.DataSize = Captured.bSetMetaData ? Captured.BufferSize : DataSize;
    if (Captured.pBuffer != NULL && DataSize != 0 && (!Captured.bSetMetaData || Captured.BufferSize == DataSize))
    {
        Data = ExAllocatePoolWithTag(PagedPool, DataSize, TAG_WDDM_BRIDGE);
        if (Data == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        if (Captured.bSetMetaData)
        {
            Status = WddmBridgeSafeCopyFrom(Data, Captured.pBuffer, DataSize);
            if (!NT_SUCCESS(Status))
            {
                ExFreePoolWithTag(Data, TAG_WDDM_BRIDGE);
                return WddmBridgeRejectBadBuffer(Status);
            }
        }
        Packet.Data = (ULONGLONG)(ULONG_PTR)Data;
    }
    Result = D3dkmtSendSwapChain(&Packet, RxgkSwapChainMetadata);
    if (!Captured.bSetMetaData && (Result == STATUS_SUCCESS || Result == STATUS_BUFFER_OVERFLOW))
    {
        ASSERT(Result == STATUS_SUCCESS || Data != NULL);
        Result = D3dkmtCopyMetadataOut(pData, &Captured, Data,
                                       Data == NULL ? 0 : (Result == STATUS_SUCCESS ? Packet.DataSize : DataSize),
                                       Result, Packet.DataSize);
    }
    if (Data != NULL)
        ExFreePoolWithTag(Data, TAG_WDDM_BRIDGE);
    return Result;
}

NTSTATUS
APIENTRY
D3DKMTSetDodIndirectSwapchain(_In_ D3DKMT_SETDODINDIRECTSWAPCHAIN *pData)
{
    D3DKMT_SETDODINDIRECTSWAPCHAIN Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    /* TODO: indirect swap chain output of display-only adapters; no public DDI describes it, and Windows 11 refuses every measured input */
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
APIENTRY
D3DKMTCreateBundleObject(_Inout_ D3DKMT_CREATEBUNDLEOBJECT *pData)
{
    D3DKMT_CREATEBUNDLEOBJECT Captured;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    /* TODO: bundle objects; the Windows 11 descriptor no longer matches the public one, and Windows 11 refuses every measured input */
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
APIENTRY
D3DKMTExtractBundleObject(_Inout_ D3DKMT_EXTRACTBUNDLEOBJECT *pData)
{
    D3DKMT_EXTRACTBUNDLEOBJECT Captured;
    PVOID Object;
    NTSTATUS Status;

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    Status = ObReferenceObjectByHandle(Captured.hNtBundleHandle, 0, NULL, ExGetPreviousMode(), &Object, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    ObDereferenceObject(Object);
    /* TODO: DxgkSharedBundleObject; no bundle can be created, so every valid handle names another object type */
    return STATUS_OBJECT_TYPE_MISMATCH;
}

NTSTATUS
NTAPI
NtDxgkCreateTrackedWorkload(
    _Inout_ D3DKMT_CREATETRACKEDWORKLOAD *pData)
{
    D3DKMT_CREATETRACKEDWORKLOAD Captured;
    D3DKMT_HANDLE *Contexts;
    SIZE_T ContextsSize;
    NTSTATUS Status;

    PAGED_CODE();

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (Captured.cbSize != sizeof(Captured) || Captured.ContextCount == 0 ||
        Captured.DeadlineType > D3DKMT_TRACKEDWORKLOADDEADLINETYPE_VBLANK ||
        Captured.Policy > D3DKMT_TRACKEDWORKLOADPOLICY_HIGH_SPEED)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = WddmBridgeCaptureArray(Captured.ContextArray, Captured.ContextCount, sizeof(*Contexts),
                                    D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE, FALSE, (PVOID *)&Contexts, &ContextsSize);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Contexts != NULL);
    ASSERT(ContextsSize == Captured.ContextCount * sizeof(*Contexts));
    Status = D3dkmtSendPublicOperation(RxgkPublicCheckTrackedWorkloadContexts, 0, 0, 0, Captured.ContextCount,
                                       (ULONGLONG)(ULONG_PTR)Contexts, 0, NULL);
    ExFreePoolWithTag(Contexts, TAG_WDDM_BRIDGE);
    if (!NT_SUCCESS(Status))
        return Status;
    /* TODO: tracked workload objects and their power-level monitor; a driver that tracks workloads gets none yet */
    return STATUS_NOT_SUPPORTED;
}

/* No tracked workload can be created yet, so no handle names one */
static NTSTATUS
D3dkmtTrackedWorkloadRequest(
    _In_ CONST VOID *pData,
    _Out_writes_bytes_(Size) PVOID Captured,
    _In_ ULONG Size)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Size >= sizeof(ULONG) + sizeof(D3DKMT_HANDLE));

    Status = WddmBridgeSafeCopyFrom(Captured, pData, Size);
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    if (*(PULONG)Captured != Size)
        return STATUS_INVALID_PARAMETER;
    /* TODO: look the tracked workload up once workloads can be created */
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS
NTAPI
NtDxgkDestroyTrackedWorkload(
    _In_ D3DKMT_DESTROYTRACKEDWORKLOAD *pData)
{
    D3DKMT_DESTROYTRACKEDWORKLOAD Captured;

    PAGED_CODE();
    return D3dkmtTrackedWorkloadRequest(pData, &Captured, sizeof(Captured));
}

NTSTATUS
NTAPI
NtDxgkUpdateTrackedWorkload(
    _Inout_ D3DKMT_UPDATETRACKEDWORKLOAD *pData)
{
    D3DKMT_UPDATETRACKEDWORKLOAD Captured;

    PAGED_CODE();
    return D3dkmtTrackedWorkloadRequest(pData, &Captured, sizeof(Captured));
}

NTSTATUS
NTAPI
NtDxgkGetAvailableTrackedWorkloadIndex(
    _Inout_ D3DKMT_GETAVAILABLETRACKEDWORKLOADINDEX *pData)
{
    D3DKMT_GETAVAILABLETRACKEDWORKLOADINDEX Captured;

    PAGED_CODE();
    return D3dkmtTrackedWorkloadRequest(pData, &Captured, sizeof(Captured));
}

NTSTATUS
NTAPI
NtDxgkGetTrackedWorkloadStatistics(
    _Inout_ D3DKMT_GETTRACKEDWORKLOADSTATISTICS *pData)
{
    D3DKMT_GETTRACKEDWORKLOADSTATISTICS Captured;

    PAGED_CODE();
    return D3dkmtTrackedWorkloadRequest(pData, &Captured, sizeof(Captured));
}

NTSTATUS
NTAPI
NtDxgkResetTrackedWorkloadStatistics(
    _In_ D3DKMT_RESETTRACKEDWORKLOADSTATISTICS *pData)
{
    D3DKMT_RESETTRACKEDWORKLOADSTATISTICS Captured;

    PAGED_CODE();
    return D3dkmtTrackedWorkloadRequest(pData, &Captured, sizeof(Captured));
}

static NTSTATUS
D3dkmtSendResourcePin(
    _In_ RXGK_PUBLIC_OPERATION Operation,
    _In_ D3DKMT_HANDLE hDevice,
    _In_ D3DKMT_HANDLE hPagingQueue,
    _In_ UINT ResourceCount,
    _In_opt_ CONST D3DKMT_HANDLE *UserResources,
    _In_ UINT Flags,
    _Out_ PULONGLONG PagingFence)
{
    RXGK_PUBLIC_OPERATION_PACKET Result;
    D3DKMT_HANDLE *Resources;
    SIZE_T ResourcesSize;
    NTSTATUS Status;

    PAGED_CODE();

    *PagingFence = 0;
    if (ResourceCount == 0)
        return STATUS_INVALID_PARAMETER;
    Status = WddmBridgeCaptureArray(UserResources, ResourceCount, sizeof(*Resources), D3DKMT_BRIDGE_MAX_ALLOCATIONS, TRUE,
                                    FALSE, (PVOID *)&Resources, &ResourcesSize);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Resources != NULL);
    ASSERT(ResourcesSize == ResourceCount * sizeof(*Resources));
    Status = D3dkmtSendPublicOperation(Operation, hDevice, hPagingQueue, Flags, ResourceCount,
                                       (ULONGLONG)(ULONG_PTR)Resources, 0, &Result);
    ExFreePoolWithTag(Resources, TAG_WDDM_BRIDGE);
    if (NT_SUCCESS(Status))
        *PagingFence = Result.Value0;
    return Status;
}

/* FIXME: the flags are passed through unchecked; which bits Windows refuses is not measured */
NTSTATUS
NTAPI
NtDxgkPinResources(
    _Inout_ D3DKMT_PINRESOURCES *pData)
{
    D3DKMT_PINRESOURCES Captured;
    ULONGLONG PagingFence;
    NTSTATUS Status;

    PAGED_CODE();

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    Status = D3dkmtSendResourcePin(RxgkPublicPinResources, Captured.hDevice, Captured.hPagingQueue, Captured.ResourceCount,
                                   Captured.pResourceList, Captured.Flags.Value, &PagingFence);
    if (!NT_SUCCESS(Status))
        return Status;
    return WddmBridgeSafeCopyTo(&pData->PagingFence, &PagingFence, sizeof(PagingFence));
}

NTSTATUS
NTAPI
NtDxgkUnpinResources(
    _In_ CONST D3DKMT_UNPINRESOURCES *pData)
{
    D3DKMT_UNPINRESOURCES Captured;
    ULONGLONG PagingFence;
    NTSTATUS Status;

    PAGED_CODE();

    Status = WddmBridgeSafeCopyFrom(&Captured, pData, sizeof(Captured));
    if (!NT_SUCCESS(Status))
        return WddmBridgeRejectBadBuffer(Status);
    return D3dkmtSendResourcePin(RxgkPublicUnpinResources, Captured.hDevice, 0, Captured.ResourceCount,
                                 Captured.pResourceList, 0, &PagingFence);
}

NTSTATUS
NTAPI
NtCreateCompositionSurfaceHandle(
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE Handle)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    RXGK_COMPOSITIONSURFACE_PACKET Packet;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (Handle == NULL)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForWrite(Handle, sizeof(*Handle), sizeof(*Handle));
        *Handle = (HANDLE)(LONG_PTR)-1;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = sizeof(Packet);
    Packet.Version = RXGK_WDDM_PACKET_VERSION_1;
    Packet.DesiredAccess = DesiredAccess;
    Packet.ObjectAttributes = (ULONGLONG)(ULONG_PTR)ObjectAttributes;
    Packet.Result = STATUS_UNSUCCESSFUL;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_RXGK_COMPOSITIONSURFACE, &Packet, sizeof(Packet),
                                                &Packet, sizeof(Packet), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != sizeof(Packet))
        return STATUS_INFO_LENGTH_MISMATCH;
    ASSERT(NT_SUCCESS(Packet.Result) ? Packet.Handle != 0 && Packet.Handle != (ULONGLONG)(LONGLONG)-1 :
                                       Packet.Handle == 0 || Packet.Handle == (ULONGLONG)(LONGLONG)-1);

    _SEH2_TRY
    {
        *Handle = (HANDLE)(LONG_PTR)Packet.Handle;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        if (NT_SUCCESS(Packet.Result))
            ZwClose((HANDLE)(ULONG_PTR)Packet.Handle);
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    return Packet.Result;
}

/* EOF */
