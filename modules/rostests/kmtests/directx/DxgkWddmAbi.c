/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WDDM tier selector and interrupt-control ABI tests
 */

#include <kmt_test.h>
#include <windef.h>

/*
 * This test consumes the audited WDDM 3.2 declaration ceiling independently
 * of the OS-wide legacy default used by unrelated kmtests.
 */
#undef DXGKDDI_INTERFACE_VERSION
#define DXGKDDI_INTERFACE_VERSION 0x11007
#include <dispmprt.h>
#include "adapter_map_core.h"
#include "adapter_start_core.h"
#include "present_list_core.h"
#include "init_data_core.h"

static VOID
TestLinkedDeviceAbi(VOID)
{
#ifdef _WIN64
    ok_eq_ulong(FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiLinkDevice), 0x1E0);
#else
    ok_eq_ulong(FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiLinkDevice), 0xF0);
#endif
    ok_eq_ulong(sizeof(LINKED_DEVICE), 12);
    ok_eq_ulong(FIELD_OFFSET(LINKED_DEVICE, ChainUid), 0);
    ok_eq_ulong(FIELD_OFFSET(LINKED_DEVICE, NumberOfLinksInChain), 4);
    ok_eq_ulong(FIELD_OFFSET(LINKED_DEVICE, LeadLink), 8);
}

typedef struct _DXGK_TEST_RESOURCE_LIST
{
    CM_RESOURCE_LIST Resources;
    CM_PARTIAL_RESOURCE_DESCRIPTOR ExtraDescriptors[2];
} DXGK_TEST_RESOURCE_LIST;

static VOID
TestMapMemoryContractCore(VOID)
{
    DXGK_TEST_RESOURCE_LIST TestList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptors;
    PHYSICAL_ADDRESS Address;
    PVOID AdapterA = (PVOID)(ULONG_PTR)0x1000;
    PVOID AdapterB = (PVOID)(ULONG_PTR)0x2000;
    PVOID ProcessA = (PVOID)(ULONG_PTR)0x3000;
    PVOID ProcessB = (PVOID)(ULONG_PTR)0x4000;

    RtlZeroMemory(&TestList, sizeof(TestList));
    TestList.Resources.Count = 1;
    TestList.Resources.List[0].PartialResourceList.Count = 3;
    Descriptors = &TestList.Resources.List[0].PartialResourceList.PartialDescriptors[0];

    Descriptors[0].Type = CmResourceTypeMemory;
    Descriptors[0].u.Memory.Start.QuadPart = 0x100000;
    Descriptors[0].u.Memory.Length = 0x2000;

    Descriptors[1].Type = CmResourceTypePort;
    Descriptors[1].Flags = CM_RESOURCE_PORT_IO;
    Descriptors[1].u.Port.Start.QuadPart = 0x3C0;
    Descriptors[1].u.Port.Length = 0x20;

    Descriptors[2].Type = CmResourceTypeMemoryLarge;
    Descriptors[2].Flags = CM_RESOURCE_MEMORY_LARGE_40;
    Descriptors[2].u.Memory40.Start.QuadPart = 0x100000000LL;
    Descriptors[2].u.Memory40.Length40 = 0x20;

    Address.QuadPart = 0x100000;
    ok(DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0x2000, FALSE, TRUE), "Exact memory resource was rejected\n");
    Address.QuadPart = 0x100800;
    ok(DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0x800, FALSE, TRUE), "Contained memory range was rejected\n");
    Address.QuadPart = 0x0FFFFF;
    ok(!DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 1, FALSE, TRUE), "Range before resource was accepted\n");
    Address.QuadPart = 0x101800;
    ok(!DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0x1000, FALSE, TRUE), "Range escaping resource was accepted\n");
    Address.QuadPart = 0x100000;
    ok(!DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0x100, TRUE, TRUE), "Memory resource was accepted as I/O space\n");

    Address.QuadPart = 0x3C0;
    ok(DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0x20, TRUE, TRUE), "Exact I/O-port resource was rejected\n");
    ok(!DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0x21, TRUE, TRUE), "I/O-port range escape was accepted\n");

    Address.QuadPart = 0x100000000LL;
    ok(DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0x2000, FALSE, TRUE), "Large-memory resource was decoded incorrectly\n");
    Address.QuadPart = -1;
    ok(!DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 1, FALSE, TRUE), "Negative physical address was accepted\n");
    Address.QuadPart = 0x100000;
    ok(!DxgkAdapterMapRangeAssigned(NULL, Address, 1, FALSE, TRUE), "NULL resource list was accepted\n");
    ok(!DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0, FALSE, TRUE), "Zero-length range was accepted\n");

    Address.QuadPart = 0xC0000;
    ok(!DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0x20000, FALSE, TRUE), "Unassigned VBIOS range was accepted for a user mapping\n");
    ok(DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0x20000, FALSE, FALSE), "Unassigned VBIOS range was rejected for a kernel mapping\n");
    ok(!DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0, FALSE, FALSE), "Zero-length kernel mapping was accepted\n");
    Address.QuadPart = -1;
    ok(!DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 1, FALSE, FALSE), "Negative kernel mapping was accepted\n");
    Address.QuadPart = (LONGLONG)(MAXLONGLONG - 0x10);
    ok(DxgkAdapterMapRangeAssigned(&TestList.Resources, Address, 0x10, FALSE, FALSE), "Kernel mapping ending at the top was rejected\n");

    ok(DxgkAdapterMapOwnerMatches(AdapterA, NULL, AdapterA, ProcessA), "Kernel mapping rejected its adapter owner\n");
    ok(!DxgkAdapterMapOwnerMatches(AdapterA, NULL, AdapterB, ProcessA), "Kernel mapping accepted a foreign adapter\n");
    ok(DxgkAdapterMapOwnerMatches(AdapterA, ProcessA, AdapterA, ProcessA), "User mapping rejected its adapter/process owner\n");
    ok(!DxgkAdapterMapOwnerMatches(AdapterA, ProcessA, AdapterA, ProcessB), "User mapping accepted a foreign process\n");
    ok(!DxgkAdapterMapOwnerMatches(AdapterA, ProcessA, AdapterB, ProcessA), "User mapping accepted a foreign adapter\n");
}

static VOID
TestAdapterStartRolePolicy(VOID)
{
    ok_eq_int(DxgkAdapterStartClassifyRole(TRUE, 1), DxgkAdapterStartDisplayOnly);
    ok_eq_int(DxgkAdapterStartClassifyRole(FALSE, 1), DxgkAdapterStartFullDisplay);
    ok_eq_int(DxgkAdapterStartClassifyRole(FALSE, 0), DxgkAdapterStartRenderOnly);
    ok(!DxgkAdapterStartRoleRequiresScheduler(DxgkAdapterStartDisplayOnly), "DOD unexpectedly requires VidSch\n");
    ok(DxgkAdapterStartRoleRequiresScheduler(DxgkAdapterStartFullDisplay), "full display adapter does not require VidSch\n");
    ok(DxgkAdapterStartRoleRequiresScheduler(DxgkAdapterStartRenderOnly), "render-only adapter does not require VidSch\n");
    ok(DxgkAdapterStartRoleRequiresDisplayPipeline(DxgkAdapterStartDisplayOnly), "DOD lacks a display pipeline\n");
    ok(DxgkAdapterStartRoleRequiresDisplayPipeline(DxgkAdapterStartFullDisplay), "full display adapter lacks a display pipeline\n");
    ok(!DxgkAdapterStartRoleRequiresDisplayPipeline(DxgkAdapterStartRenderOnly), "render-only adapter unexpectedly requires a display pipeline\n");
    ok(DxgkAdapterStartRoleHasValidCounts(DxgkAdapterStartDisplayOnly, 1, 0, 64), "valid DOD counts rejected\n");
    ok(!DxgkAdapterStartRoleHasValidCounts(DxgkAdapterStartDisplayOnly, 0, 0, 64), "source-less DOD accepted\n");
    ok(DxgkAdapterStartRoleHasValidCounts(DxgkAdapterStartFullDisplay, 1, 1, 64), "valid full-display counts rejected\n");
    ok(!DxgkAdapterStartRoleHasValidCounts(DxgkAdapterStartFullDisplay, 1, 0, 64), "scheduler-less full-display adapter accepted\n");
    ok(DxgkAdapterStartRoleHasValidCounts(DxgkAdapterStartRenderOnly, 0, 1, 64), "valid render-only counts rejected\n");
    ok(!DxgkAdapterStartRoleHasValidCounts(DxgkAdapterStartRenderOnly, 1, 1, 64), "render-only adapter with a display source accepted\n");
    ok(!DxgkAdapterStartRoleHasValidCounts(DxgkAdapterStartRenderOnly, 0, 65, 64), "out-of-range GPU node count accepted\n");
}

static VOID
TestVsyncControlDdiSelection(VOID)
{
    ok_eq_int(DxgkAdapterStartVsyncControlDdi(TRUE, TRUE, TRUE), DxgkVsyncControlInterrupt3);
    ok_eq_int(DxgkAdapterStartVsyncControlDdi(FALSE, TRUE, TRUE), DxgkVsyncControlInterrupt2);
    ok_eq_int(DxgkAdapterStartVsyncControlDdi(TRUE, FALSE, TRUE), DxgkVsyncControlInterrupt3);
    ok_eq_int(DxgkAdapterStartVsyncControlDdi(FALSE, FALSE, TRUE), DxgkVsyncControlInterrupt);
    ok_eq_int(DxgkAdapterStartVsyncControlDdi(FALSE, FALSE, FALSE), DxgkVsyncControlNone);
    ok_eq_int(DxgkAdapterStartVsyncControlDdi(TRUE, FALSE, FALSE), DxgkVsyncControlInterrupt3);
    ok_eq_ulong(DxgkAdapterStartVsyncControlSourceId(), (ULONG)D3DDDI_ID_ALL);
}

static VOID
TestVsyncControlStatus(VOID)
{
    ok_eq_hex(DxgkAdapterStartVsyncControlStatus(STATUS_NOT_IMPLEMENTED), STATUS_SUCCESS);
    ok_eq_hex(DxgkAdapterStartVsyncControlStatus(STATUS_SUCCESS), STATUS_SUCCESS);
    ok_eq_hex(DxgkAdapterStartVsyncControlStatus(STATUS_NOT_SUPPORTED), STATUS_NOT_SUPPORTED);
    ok_eq_hex(DxgkAdapterStartVsyncControlStatus(STATUS_INVALID_PARAMETER), STATUS_INVALID_PARAMETER);
    ok_eq_hex(DxgkAdapterStartVsyncControlStatus(STATUS_DEVICE_REMOVED), STATUS_DEVICE_REMOVED);
}

static VOID
TestNativeFenceStatus(VOID)
{
    ok_eq_hex(DxgkAdapterStartNativeFenceStatus(TRUE, FALSE), STATUS_INVALID_PARAMETER);
    ok_eq_hex(DxgkAdapterStartNativeFenceStatus(TRUE, TRUE), STATUS_SUCCESS);
    ok_eq_hex(DxgkAdapterStartNativeFenceStatus(FALSE, FALSE), STATUS_SUCCESS);
    ok_eq_hex(DxgkAdapterStartNativeFenceStatus(FALSE, TRUE), STATUS_SUCCESS);
}

static VOID
TestStartCapsValidation(VOID)
{
    DXGK_ADAPTER_START_CAPS Caps;

    /* Win11 NVIDIA RTX 4000 driver: WDDM 3.2, MiscCaps 0x71, loads. */
    RtlZeroMemory(&Caps, sizeof(Caps));
    Caps.InterfaceVersion = 0x11007;
    Caps.WddmVersion = 0x3200;
    Caps.MiscCaps = 0x71;
    Caps.HasControlInterrupt3 = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);

    Caps.MiscCaps = 0x271;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.WddmVersion = 0x2300;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.WddmVersion = 0x3200;
    Caps.MiscCaps = 0x10;
    Caps.HasControlInterrupt3 = FALSE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.MiscCaps = 0;

    Caps.WddmVersion = 0x1100;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_REVISION_MISMATCH);
    Caps.WddmVersion = 0x3300;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_REVISION_MISMATCH);
    Caps.InterfaceVersion = 0x3000;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.InterfaceVersion = 0x11007;
    Caps.WddmVersion = 0x1000;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.WddmVersion = 0x3200;

    Caps.MemoryManagementCaps = 1UL << 15;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.MemoryManagementCaps |= 1UL << 4;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.MemoryManagementCaps = (1UL << 16) | (1UL << 4);
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.MemoryManagementCaps = (1UL << 16) | (1UL << 15);
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.MemoryManagementCaps = (1UL << 16) | (1UL << 15) | (1UL << 4);
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.MemoryManagementCaps = 0;

    Caps.SupportPerEngineTdr = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.HasEngineResetDdis = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.SupportKernelModeCommandBuffer = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.HasRenderKm = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.SupportRuntimePowerManagement = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.HasRuntimePowerDdis = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);

    Caps.SupportMultiPlaneOverlay = TRUE;
    Caps.SupportDirectFlip = TRUE;
    Caps.MaxOverlayPlanes = 4;
    Caps.HasMpoSetAddress = TRUE;
    Caps.HasMpoCheck = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.MaxOverlayPlanes = 0;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.MaxOverlayPlanes = 10;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.MaxOverlayPlanes = 11;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.WddmVersion = 0x2100;
    Caps.MaxOverlayPlanes = 10;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.MaxOverlayPlanes = 9;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.WddmVersion = 0x1300;
    Caps.MaxOverlayPlanes = 10;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.WddmVersion = 0x3200;
    Caps.MaxOverlayPlanes = 4;
    Caps.HasMpoSetAddress = FALSE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.HasMpoSetAddress = TRUE;
    Caps.HasMpoCheck = FALSE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.HasMpoCheck = TRUE;
    Caps.SupportDirectFlip = FALSE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.SupportDirectFlip = TRUE;
    Caps.InterfaceVersion = 0x300A;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.InterfaceVersion = 0x11007;

    Caps.ColorTransformCaps = 0x4;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.HasUpdateActiveVidPnPresentPath = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.HasSetTargetGamma = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.ColorTransformCaps = 0x8;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.ColorTransformCaps = 0x14;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.ColorTransformCaps = 0x1C;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.WddmVersion = 0x2200;
    Caps.ColorTransformCaps = 0x8;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.WddmVersion = 0x3200;
    Caps.ColorTransformCaps = 0;

    Caps.HasQueryDiagnosticTypesSupport = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.HasControlDiagnosticReporting = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.HasQueryDiagnosticTypesSupport = FALSE;
    Caps.WddmVersion = 0x2300;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.WddmVersion = 0x3200;
    Caps.HasControlDiagnosticReporting = FALSE;

    /* Win11 NVIDIA laptop GPU: hybrid discrete with outputs and cross-adapter resources. */
    Caps.HybridDiscrete = TRUE;
    Caps.NumberOfVideoPresentSources = 4;
    Caps.NumberOfChildren = 4;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.MemoryManagementCaps = 1UL << 4;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.InterfaceVersion = 0x5004;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.NumberOfVideoPresentSources = 0;
    Caps.NumberOfChildren = 0;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.InterfaceVersion = 0x3FFF;
    Caps.MemoryManagementCaps = 0;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.InterfaceVersion = 0x11007;
    Caps.HybridDiscrete = FALSE;

    Caps.HybridIntegrated = TRUE;
    Caps.NumberOfChildren = 2;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.MemoryManagementCaps = 1UL << 4;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_SUCCESS);
    Caps.NumberOfChildren = 0;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
    Caps.NumberOfChildren = 2;
    Caps.HybridDiscrete = TRUE;
    ok_eq_hex(DxgkAdapterStartValidateCaps(&Caps), STATUS_INVALID_PARAMETER);
}

static VOID
TestGpuMmuDeclaration(VOID)
{
    DXGK_VIDMMCAPS Caps;

    Caps.Value = 0;
    ok_bool_false(DxgkAdapterStartDeclaresGpuMmu(Caps.Value), "no capability");
    Caps.SectionBackedPrimary = 1;
    ok_bool_false(DxgkAdapterStartDeclaresGpuMmu(Caps.Value), "section backed primary only");
    Caps.VirtualAddressingSupported = 1;
    ok_bool_false(DxgkAdapterStartDeclaresGpuMmu(Caps.Value), "virtual addressing without GpuMmu");
    Caps.IoMmuSupported = 1;
    ok_bool_false(DxgkAdapterStartDeclaresGpuMmu(Caps.Value), "IoMmu only");
    Caps.GpuMmuSupported = 1;
    ok_bool_true(DxgkAdapterStartDeclaresGpuMmu(Caps.Value), "GpuMmu and IoMmu");
    Caps.Value = 0;
    Caps.GpuMmuSupported = 1;
    ok_bool_true(DxgkAdapterStartDeclaresGpuMmu(Caps.Value), "GpuMmu only");
}

static VOID
TestPresentAllocationListBinding(VOID)
{
    DXGK_ALLOCATIONLIST List[DXGK_PRESENT_MAX_INDEX + 1];

    ok_eq_ulong(DXGK_PRESENT_SOURCE_INDEX, 1UL);
    ok_eq_ulong(DXGK_PRESENT_DESTINATION_INDEX, 2UL);
    ok_eq_size(sizeof(DXGK_ALLOCATIONLIST), (SIZE_T)(sizeof(PVOID) == 8 ? 24 : 16));
    ok_eq_size(FIELD_OFFSET(DXGK_ALLOCATIONLIST, VirtualAddress), (SIZE_T)(sizeof(PVOID) == 8 ? 16 : 8));

    RtlZeroMemory(List, sizeof(List));
    List[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation = (HANDLE)(ULONG_PTR)0x1110;
    List[DXGK_PRESENT_SOURCE_INDEX].SegmentId = 3;
    List[DXGK_PRESENT_DESTINATION_INDEX].hDeviceSpecificAllocation = (HANDLE)(ULONG_PTR)0x2220;
    List[DXGK_PRESENT_DESTINATION_INDEX].WriteOperation = 1;
    List[DXGK_PRESENT_DESTINATION_INDEX].SegmentId = 1;
    DxgkPresentListCoreBindVirtualAddresses(List, FALSE, TRUE, 0x100040000ULL, TRUE, 0x100830000ULL);
    ok_eq_pointer(List[0].hDeviceSpecificAllocation, NULL);
    ok_eq_ulonglong(List[0].VirtualAddress, 0ULL);
    ok_eq_pointer(List[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation, (HANDLE)(ULONG_PTR)0x1110);
    ok_eq_ulong(List[DXGK_PRESENT_SOURCE_INDEX].SegmentId, 3UL);
    ok_eq_ulong(List[DXGK_PRESENT_SOURCE_INDEX].WriteOperation, 0UL);
    ok_eq_ulonglong(List[DXGK_PRESENT_SOURCE_INDEX].VirtualAddress, 0x100040000ULL);
    ok_eq_pointer(List[DXGK_PRESENT_DESTINATION_INDEX].hDeviceSpecificAllocation, (HANDLE)(ULONG_PTR)0x2220);
    ok_eq_ulong(List[DXGK_PRESENT_DESTINATION_INDEX].SegmentId, 1UL);
    ok_eq_ulong(List[DXGK_PRESENT_DESTINATION_INDEX].WriteOperation, 1UL);
    ok_eq_ulonglong(List[DXGK_PRESENT_DESTINATION_INDEX].VirtualAddress, 0x100830000ULL);

    RtlZeroMemory(List, sizeof(List));
    List[DXGK_PRESENT_SOURCE_INDEX].PhysicalAddress.QuadPart = 0x5000;
    List[DXGK_PRESENT_DESTINATION_INDEX].PhysicalAddress.QuadPart = 0x6000;
    DxgkPresentListCoreBindVirtualAddresses(List, TRUE, TRUE, 0x100040000ULL, TRUE, 0x100830000ULL);
    ok_eq_longlong(List[DXGK_PRESENT_SOURCE_INDEX].PhysicalAddress.QuadPart, 0x5000LL);
    ok_eq_longlong(List[DXGK_PRESENT_DESTINATION_INDEX].PhysicalAddress.QuadPart, 0x6000LL);

    DxgkPresentListCoreBindVirtualAddresses(List, FALSE, TRUE, 0x100040000ULL, FALSE, 0x100830000ULL);
    ok_eq_ulonglong(List[DXGK_PRESENT_SOURCE_INDEX].VirtualAddress, 0x100040000ULL);
    ok_eq_longlong(List[DXGK_PRESENT_DESTINATION_INDEX].PhysicalAddress.QuadPart, 0x6000LL);
}

static
VOID
NTAPI
InitDataDummy(VOID)
{
}

static
VOID
FillInitData(
    _Out_ PDRIVER_INITIALIZATION_DATA Data)
{
    PULONG_PTR Slots = (PULONG_PTR)Data;
    ULONG Index;

    for (Index = 0; Index < sizeof(*Data) / sizeof(ULONG_PTR); Index++)
        Slots[Index] = (ULONG_PTR)InitDataDummy;
    Data->Version = DXGKDDI_INTERFACE_VERSION_WDDM3_1;
}

static
VOID
TestInitDataRequiredMembers(VOID)
{
    static const SIZE_T Required[] =
    {
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiAddDevice),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiStartDevice),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiStopDevice),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiRemoveDevice),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiDispatchIoRequest),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiInterruptRoutine),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiDpcRoutine),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiQueryChildRelations),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiQueryDeviceDescriptor),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiSetPowerState),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiResetDevice),
        FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiUnload),
    };
    static const SIZE_T Measured64[] = { 0x08, 0x10, 0x18, 0x20, 0x28, 0x30, 0x38, 0x40, 0x50, 0x58, 0x68, 0x70 };
    DRIVER_INITIALIZATION_DATA Data;
    ULONG Index;

    if (sizeof(PVOID) == sizeof(ULONGLONG))
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Required); Index++)
            ok_eq_size(Required[Index], Measured64[Index]);
        ok_eq_size(FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiQueryChildStatus), (SIZE_T)0x48);
        ok_eq_size(FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiQueryConnectionChange), (SIZE_T)0x3E8);
    }

    FillInitData(&Data);
    ok(DxgkInitDataCoreHasRequiredMembers(&Data, sizeof(Data)), "a complete table was refused\n");
    for (Index = 0; Index < RTL_NUMBER_OF(Required); Index++)
    {
        FillInitData(&Data);
        *(PULONG_PTR)((PUCHAR)&Data + Required[Index]) = 0;
        ok(!DxgkInitDataCoreHasRequiredMembers(&Data, sizeof(Data)),
           "a table without the member at offset 0x%Ix was accepted\n", Required[Index]);
    }

    FillInitData(&Data);
    Data.DxgkDdiNotifyAcpiEvent = NULL;
    ok(DxgkInitDataCoreHasRequiredMembers(&Data, sizeof(Data)), "DxgkDdiNotifyAcpiEvent was required\n");

    FillInitData(&Data);
    Data.DxgkDdiQueryChildStatus = NULL;
    ok(DxgkInitDataCoreHasRequiredMembers(&Data, sizeof(Data)), "DxgkDdiQueryConnectionChange did not stand in for DxgkDdiQueryChildStatus\n");
    ok(!DxgkInitDataCoreHasRequiredMembers(&Data, FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiQueryConnectionChange)),
       "a table too short for DxgkDdiQueryConnectionChange was accepted without DxgkDdiQueryChildStatus\n");
    Data.DxgkDdiQueryConnectionChange = NULL;
    ok(!DxgkInitDataCoreHasRequiredMembers(&Data, sizeof(Data)), "a table without both child status members was accepted\n");
}

typedef NTSTATUS (NTAPI *PDXGK_TEST_INITIALIZE)(PDRIVER_OBJECT, PUNICODE_STRING, PDRIVER_INITIALIZATION_DATA);

NTSTATUS NTAPI IoCreateDriver(_In_opt_ PUNICODE_STRING DriverName, _In_ PDRIVER_INITIALIZE InitializationFunction);

typedef struct _INIT_DATA_ORACLE_CASE
{
    PCSTR Name;
    ULONG Version;
    SIZE_T Extra[2];
} INIT_DATA_ORACLE_CASE;

/* Every table passes the Windows 11 init-data checks (measured: OBJECT_NAME_COLLISION through a guard extension). */
static const INIT_DATA_ORACLE_CASE InitDataOracleCases[] =
{
    { "WDDM 2.4 required", DXGKDDI_INTERFACE_VERSION_WDDM2_4, { 0, 0 } },
    { "WDDM 2.4 CommitVidPn", DXGKDDI_INTERFACE_VERSION_WDDM2_4, { FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiCommitVidPn), 0 } },
    { "WDDM 2.4 CommitVidPn SetTimingsFromVidPn", DXGKDDI_INTERFACE_VERSION_WDDM2_4,
      { FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiCommitVidPn), FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiSetTimingsFromVidPn) } },
    { "WDDM 2.4 CollectDiagnosticInfo", DXGKDDI_INTERFACE_VERSION_WDDM2_4, { FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiCollectDiagnosticInfo), 0 } },
    { "WDDM 3.2 required", 0x11007, { 0, 0 } },
    { "WDDM 3.2 CommitVidPn", 0x11007, { FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiCommitVidPn), 0 } },
    { "WDDM 3.2 CommitVidPn SetTimingsFromVidPn", 0x11007,
      { FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiCommitVidPn), FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiSetTimingsFromVidPn) } },
    { "WDDM 3.2 CollectDiagnosticInfo", 0x11007, { FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiCollectDiagnosticInfo), 0 } },
};

static NTSTATUS InitDataOracleBaseline = STATUS_UNSUCCESSFUL;
static NTSTATUS InitDataOracleRefused = STATUS_UNSUCCESSFUL;
static NTSTATUS InitDataOracleResults[RTL_NUMBER_OF(InitDataOracleCases)];

static
VOID
FillRequiredInitData(
    _Out_ PDRIVER_INITIALIZATION_DATA Data,
    _In_ ULONG Version)
{
    RtlZeroMemory(Data, sizeof(*Data));
    Data->Version = Version;
    Data->DxgkDdiAddDevice = (PDXGKDDI_ADD_DEVICE)InitDataDummy;
    Data->DxgkDdiStartDevice = (PDXGKDDI_START_DEVICE)InitDataDummy;
    Data->DxgkDdiStopDevice = (PDXGKDDI_STOP_DEVICE)InitDataDummy;
    Data->DxgkDdiRemoveDevice = (PDXGKDDI_REMOVE_DEVICE)InitDataDummy;
    Data->DxgkDdiDispatchIoRequest = (PDXGKDDI_DISPATCH_IO_REQUEST)InitDataDummy;
    Data->DxgkDdiInterruptRoutine = (PDXGKDDI_INTERRUPT_ROUTINE)InitDataDummy;
    Data->DxgkDdiDpcRoutine = (PDXGKDDI_DPC_ROUTINE)InitDataDummy;
    Data->DxgkDdiQueryChildRelations = (PDXGKDDI_QUERY_CHILD_RELATIONS)InitDataDummy;
    Data->DxgkDdiQueryChildStatus = (PDXGKDDI_QUERY_CHILD_STATUS)InitDataDummy;
    Data->DxgkDdiQueryDeviceDescriptor = (PDXGKDDI_QUERY_DEVICE_DESCRIPTOR)InitDataDummy;
    Data->DxgkDdiSetPowerState = (PDXGKDDI_SET_POWER_STATE)InitDataDummy;
    Data->DxgkDdiResetDevice = (PDXGKDDI_RESET_DEVICE)InitDataDummy;
    Data->DxgkDdiUnload = (PDXGKDDI_UNLOAD)InitDataDummy;
}

static
NTSTATUS
InitDataResolveEntry(
    _Out_ PDXGK_TEST_INITIALIZE *Initialize)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\DxgKrnl");
    IO_STATUS_BLOCK IoStatus;
    PDEVICE_OBJECT Device;
    PFILE_OBJECT File;
    PVOID Entry = NULL;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    *Initialize = NULL;
    Status = IoGetDeviceObjectPointer(&Name, GENERIC_READ | GENERIC_WRITE, &File, &Device);
    if (!NT_SUCCESS(Status))
        return Status;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(0x230047, Device, NULL, 0, &Entry, sizeof(Entry), TRUE, &Event, &IoStatus);
    if (Irp == NULL)
    {
        ObDereferenceObject(File);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    ObDereferenceObject(File);
    if (NT_SUCCESS(Status))
        *Initialize = (PDXGK_TEST_INITIALIZE)Entry;
    return Status;
}

static
NTSTATUS
NTAPI
InitDataOracleEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING Service = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Kmtest");
    PDXGK_TEST_INITIALIZE Initialize;
    DRIVER_INITIALIZATION_DATA Data;
    ULONG Index;
    ULONG Extra;

    UNREFERENCED_PARAMETER(RegistryPath);
    InitDataOracleBaseline = InitDataResolveEntry(&Initialize);
    if (!NT_SUCCESS(InitDataOracleBaseline))
        return STATUS_SUCCESS;
    FillRequiredInitData(&Data, 0x11007);
    InitDataOracleBaseline = Initialize(DriverObject, &Service, &Data);
    if (!NT_SUCCESS(InitDataOracleBaseline))
        return STATUS_SUCCESS;
    FillRequiredInitData(&Data, 0x11007);
    Data.DxgkDdiUnload = NULL;
    InitDataOracleRefused = Initialize(DriverObject, &Service, &Data);
    for (Index = 0; Index < RTL_NUMBER_OF(InitDataOracleCases); Index++)
    {
        FillRequiredInitData(&Data, InitDataOracleCases[Index].Version);
        for (Extra = 0; Extra < RTL_NUMBER_OF(InitDataOracleCases[Index].Extra); Extra++)
        {
            if (InitDataOracleCases[Index].Extra[Extra] != 0)
                *(PULONG_PTR)((PUCHAR)&Data + InitDataOracleCases[Index].Extra[Extra]) = (ULONG_PTR)InitDataDummy;
        }
        InitDataOracleResults[Index] = Initialize(DriverObject, &Service, &Data);
    }
    return STATUS_SUCCESS;
}

static
VOID
TestInitDataOracle(VOID)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"\\Driver\\KmtestDxgkInitData");
    NTSTATUS Status;
    ULONG Index;

    Status = IoCreateDriver(&DriverName, InitDataOracleEntry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok_eq_hex(InitDataOracleBaseline, STATUS_SUCCESS);
    if (!NT_SUCCESS(InitDataOracleBaseline))
        return;
    ok_eq_hex(InitDataOracleRefused, STATUS_REVISION_MISMATCH);
    for (Index = 0; Index < RTL_NUMBER_OF(InitDataOracleCases); Index++)
        ok(InitDataOracleResults[Index] == STATUS_OBJECT_NAME_COLLISION, "%s: 0x%08lx, expected the registered-driver collision\n",
           InitDataOracleCases[Index].Name, InitDataOracleResults[Index]);
}

START_TEST(DxgkWddmAbi)
{
    TestLinkedDeviceAbi();
    TestPresentAllocationListBinding();
    TestStartCapsValidation();
    TestMapMemoryContractCore();
    TestAdapterStartRolePolicy();
    TestVsyncControlDdiSelection();
    TestVsyncControlStatus();
    TestNativeFenceStatus();
    TestGpuMmuDeclaration();
    TestInitDataRequiredMembers();
    TestInitDataOracle();

    ok_eq_ulong(DXGKDDI_INTERFACE_VERSION_WDDM2_4, 0x9006);
    ok_eq_ulong(DXGKDDI_INTERFACE_VERSION_WDDM2_5, 0xA00B);
    ok_eq_ulong(DXGKDDI_INTERFACE_VERSION_WDDM2_6, 0xB004);
    ok_eq_ulong(DXGKDDI_INTERFACE_VERSION_WDDM2_7, 0xC004);
    ok_eq_ulong(DXGKDDI_INTERFACE_VERSION_WDDM2_8, 0xD001);
    ok_eq_ulong(DXGKDDI_INTERFACE_VERSION_WDDM2_9, 0xE003);
    ok_eq_ulong(DXGKDDI_INTERFACE_VERSION_WDDM3_0, 0xF003);
    ok_eq_ulong(DXGKDDI_INTERFACE_VERSION_WDDM3_1, 0x10004);
    ok_eq_ulong(DXGKDDI_INTERFACE_VERSION_WDDM3_2, 0x11007);

    ok_eq_ulong(DXGKDDI_WDDMv2_4_ENUM, 0x2400);
    ok_eq_ulong(DXGKDDI_WDDMv2_5_ENUM, 0x2500);
    ok_eq_ulong(DXGKDDI_WDDMv2_6_ENUM, 0x2600);
    ok_eq_ulong(DXGKDDI_WDDMv2_7_ENUM, 0x2700);
    ok_eq_ulong(DXGKDDI_WDDMv2_8_ENUM, 0x2800);
    ok_eq_ulong(DXGKDDI_WDDMv2_9_ENUM, 0x2900);
    ok_eq_ulong(DXGKDDI_WDDMv3_0_ENUM, 0x3000);
    ok_eq_ulong(DXGKDDI_WDDMv3_1_ENUM, 0x3100);
    ok_eq_ulong(DXGKDDI_WDDMv3_2_ENUM, 0x3200);

    ok_eq_ulong(DxgkServicesAgp, 0);
    ok_eq_ulong(DxgkServicesDebugReport, 1);
    ok_eq_ulong(DXGK_DEBUG_REPORT_INTERFACE_VERSION_1, 1);
    ok_eq_ulong(DXGK_DEBUG_REPORT_MAX_SIZE, 0xF800);
#ifdef _WIN64
    ok_eq_ulong(sizeof(DXGK_DEBUG_REPORT_INTERFACE), 0x38);
    ok_eq_ulong(FIELD_OFFSET(DXGK_DEBUG_REPORT_INTERFACE,
                             DbgReportCreate),
                0x20);
    ok_eq_ulong(FIELD_OFFSET(DXGK_DEBUG_REPORT_INTERFACE,
                             DbgReportSecondaryData),
                0x28);
    ok_eq_ulong(FIELD_OFFSET(DXGK_DEBUG_REPORT_INTERFACE,
                             DbgReportComplete),
                0x30);
#else
    ok_eq_ulong(sizeof(DXGK_DEBUG_REPORT_INTERFACE), 0x1C);
    ok_eq_ulong(FIELD_OFFSET(DXGK_DEBUG_REPORT_INTERFACE,
                             DbgReportCreate),
                0x10);
    ok_eq_ulong(FIELD_OFFSET(DXGK_DEBUG_REPORT_INTERFACE,
                             DbgReportSecondaryData),
                0x14);
    ok_eq_ulong(FIELD_OFFSET(DXGK_DEBUG_REPORT_INTERFACE,
                             DbgReportComplete),
                0x18);
#endif

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_0)
    {
        D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags;

        RtlZeroMemory(&Flags, sizeof(Flags));
        Flags.SignalByKmd = 1;
        ok_eq_ulong(Flags.Value, 0x00000100);
    }

    ok_eq_ulong(D3DDDI_DRIVERESCAPETYPE_CPUEVENTUSAGE, 2);
    ok_eq_ulong(DXGK_DRIVER_FEATURE_KMD_SIGNAL_CPU_EVENT, 3);
    ok_eq_ulong(DXGK_FEATURE_KMD_SIGNAL_CPU_EVENT, 3);

    ok_eq_ulong(sizeof(D3DDDI_DRIVERESCAPE_CPUEVENTUSAGE), 0x30);
    ok_eq_ulong(FIELD_OFFSET(D3DDDI_DRIVERESCAPE_CPUEVENTUSAGE,
                             hKmdCpuEvent),
                0x8);
    ok_eq_ulong(FIELD_OFFSET(D3DDDI_DRIVERESCAPE_CPUEVENTUSAGE,
                             Usage),
                0x10);

    ok_eq_ulong(sizeof(DXGK_CREATECPUEVENTFLAGS), 0x4);
    ok_eq_ulong(FIELD_OFFSET(DXGKARG_CREATECPUEVENT, Flags),
                2 * sizeof(HANDLE));
#ifdef _WIN64
    ok_eq_ulong(sizeof(DXGKARG_CREATECPUEVENT), 0x20);
    ok_eq_ulong(FIELD_OFFSET(DXGKARG_CREATECPUEVENT, hKmdCpuEvent),
                0x18);
    ok_eq_ulong(sizeof(DXGKARGCB_SIGNALEVENT), 0x18);
    ok_eq_ulong(FIELD_OFFSET(DXGKARGCB_SIGNALEVENT, Flags), 0x10);
#else
    ok_eq_ulong(sizeof(DXGKARG_CREATECPUEVENT), 0x10);
    ok_eq_ulong(FIELD_OFFSET(DXGKARG_CREATECPUEVENT, hKmdCpuEvent),
                0xC);
    ok_eq_ulong(sizeof(DXGKARGCB_SIGNALEVENT), 0xC);
    ok_eq_ulong(FIELD_OFFSET(DXGKARGCB_SIGNALEVENT, Flags), 0x8);
#endif
#endif

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM3_2)
    /* WDK 26100 defines the WDDM 3.2 selector as 0x11007. */
#ifdef _WIN64
    ok_eq_ulong(FIELD_OFFSET(DRIVER_INITIALIZATION_DATA,
                             DxgkDdiResetDisplayEngine),
                0x600);
    ok_eq_ulong(sizeof(DRIVER_INITIALIZATION_DATA), 0x608);
#else
    ok_eq_ulong(FIELD_OFFSET(DRIVER_INITIALIZATION_DATA,
                             DxgkDdiResetDisplayEngine),
                0x300);
    ok_eq_ulong(sizeof(DRIVER_INITIALIZATION_DATA), 0x304);
#endif

    ok_eq_ulong(DXGK_FEATURE_INTERFACE_VERSION_1, 1);
    ok_eq_ulong(sizeof(DXGKARG_QUERYFEATURESUPPORT), 0xC);
    ok_eq_ulong(sizeof(DXGKARGCB_ISFEATUREENABLED2_FLAGS), 0x4);
    ok_eq_ulong(sizeof(DXGKARGCB_ISFEATUREENABLED2), 0xC);
    ok_eq_ulong(FIELD_OFFSET(DXGKARGCB_ISFEATUREENABLED2, Flags), 0x4);
    ok_eq_ulong(FIELD_OFFSET(DXGKARGCB_ISFEATUREENABLED2, Result), 0x8);

#ifdef _WIN64
    ok_eq_ulong(sizeof(DXGK_FEATURE_INTERFACE), 0x30);
    ok_eq_ulong(sizeof(DXGKDDI_FEATURE_INTERFACE), 0x30);
    ok_eq_ulong(FIELD_OFFSET(DXGK_FEATURE_INTERFACE,
                             IsFeatureEnabled),
                0x20);
    ok_eq_ulong(FIELD_OFFSET(DXGK_FEATURE_INTERFACE,
                             QueryFeatureInterface),
                0x28);
    ok_eq_ulong(sizeof(DXGKARGCB_QUERYFEATUREINTERFACE), 0x10);
    ok_eq_ulong(FIELD_OFFSET(DXGKARGCB_QUERYFEATUREINTERFACE,
                             Interface),
                0x8);
#else
    ok_eq_ulong(sizeof(DXGK_FEATURE_INTERFACE), 0x18);
    ok_eq_ulong(sizeof(DXGKDDI_FEATURE_INTERFACE), 0x18);
    ok_eq_ulong(FIELD_OFFSET(DXGK_FEATURE_INTERFACE,
                             IsFeatureEnabled),
                0x10);
    ok_eq_ulong(FIELD_OFFSET(DXGK_FEATURE_INTERFACE,
                             QueryFeatureInterface),
                0x14);
    ok_eq_ulong(sizeof(DXGKARGCB_QUERYFEATUREINTERFACE), 0xC);
    ok_eq_ulong(FIELD_OFFSET(DXGKARGCB_QUERYFEATUREINTERFACE,
                             Interface),
                0x8);
#endif
#endif

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM1_3)
    ok_eq_ulong(sizeof(DXGKARG_CONTROLINTERRUPT2), 8);
    ok_eq_ulong(FIELD_OFFSET(DXGKARG_CONTROLINTERRUPT2, InterruptType), 0);
    ok_eq_ulong(FIELD_OFFSET(DXGKARG_CONTROLINTERRUPT2, InterruptState), 4);
    ok_eq_ulong(FIELD_OFFSET(DXGKARG_CONTROLINTERRUPT2, CrtcVsyncState), 4);
    ok_eq_ulong(DXGK_INTERRUPT_ENABLE, 0);
    ok_eq_ulong(DXGK_INTERRUPT_DISABLE, 1);
    ok_eq_ulong(DXGK_VSYNC_ENABLE, 0);
    ok_eq_ulong(DXGK_VSYNC_DISABLE_KEEP_PHASE, 1);
    ok_eq_ulong(DXGK_VSYNC_DISABLE_NO_PHASE, 2);
#endif
}

/* EOF */
