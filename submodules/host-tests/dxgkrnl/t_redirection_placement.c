/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A redirection surface reports whether a window Blt into it lands in video memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidpn.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER TheAdapter;
static DXGKRNL_MINIPORT_CONTEXT TheMiniport;
static DXGKVMM_ALLOCATION TheAllocation;
static DXGKVMM_RESOURCE TheResource;
static ULONG TheBits[8 * 8];
static D3DKMDT_GDISURFACETYPE LastType;

static NTSTATUS APIENTRY
FakeGetStandardAllocationDriverData(const HANDLE hAdapter, DXGKARG_GETSTANDARDALLOCATIONDRIVERDATA *Args)
{
    (void)hAdapter;
    HOST_CHECK(Args->StandardAllocationType == DXGK_STDALLOCATION_GDISURFACE);
    LastType = Args->pCreateGdiSurfaceData->Type;
    Args->AllocationPrivateDriverDataSize = 0;
    Args->ResourcePrivateDriverDataSize = 0;
    return STATUS_SUCCESS;
}

BOOLEAN DxgkAdapterHasUserModeDriver(PDXGKRNL_ADAPTER Adapter) { return Adapter == &TheAdapter; }
BOOLEAN DxgkIsDisplayAdapter(PDXGKRNL_ADAPTER Adapter) { return Adapter == &TheAdapter; }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER Adapter) { return Adapter == &TheAdapter; }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER Adapter) { HOST_CHECK(Adapter == &TheAdapter); }
VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation) { HOST_CHECK(Allocation == &TheAllocation); }
NTSTATUS DxgkVidMmAttachAllocationToResource(PDXGKVMM_RESOURCE Resource, PDXGKVMM_ALLOCATION Allocation)
{
    HOST_CHECK(Resource == &TheResource && Allocation == &TheAllocation);
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkVidMmCreateAllocation(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_DEVICE Device, DXGK_ALLOCATIONINFO *AllocInfo,
                          CONST VOID *CreatePrivateDriverData, UINT CreatePrivateDriverDataSize,
                          HANDLE ResourceHandle, DXGK_CREATEALLOCATIONFLAGS CreateFlags,
                          D3DDDI_VIDEO_PRESENT_SOURCE_ID PrimaryVidPnSourceId,
                          PHANDLE OutHandle, PHANDLE OutResourceHandle)
{
    (void)Device; (void)CreatePrivateDriverData; (void)CreatePrivateDriverDataSize;
    (void)ResourceHandle; (void)CreateFlags; (void)PrimaryVidPnSourceId;
    HOST_CHECK(Adapter == &TheAdapter && AllocInfo->Size <= sizeof(TheBits));
    *OutHandle = (HANDLE)(ULONG_PTR)0x40000040;
    if (OutResourceHandle != NULL)
        *OutResourceHandle = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkVidMmReferenceAllocation(HANDLE Handle, PDXGKRNL_ADAPTER ExpectedAdapter, PDXGKRNL_DEVICE ExpectedDevice,
                             PDXGKVMM_ALLOCATION *OutAllocation)
{
    (void)ExpectedDevice;
    HOST_CHECK(Handle == (HANDLE)(ULONG_PTR)0x40000040 && ExpectedAdapter == &TheAdapter);
    *OutAllocation = &TheAllocation;
    return STATUS_SUCCESS;
}

PDXGKVMM_RESOURCE
DxgkVidMmCreateResourceWrapper(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_DEVICE Device, HANDLE MiniportHandle,
                               D3DKMT_HANDLE GlobalShareHandle, BOOLEAN Shareable,
                               CONST VOID *PrivateRuntimeData, UINT PrivateRuntimeDataSize,
                               CONST VOID *ResourcePrivateDriverData, UINT ResourcePrivateDriverDataSize)
{
    (void)Device; (void)MiniportHandle; (void)GlobalShareHandle; (void)PrivateRuntimeData;
    (void)PrivateRuntimeDataSize; (void)ResourcePrivateDriverData; (void)ResourcePrivateDriverDataSize;
    HOST_CHECK(Adapter == &TheAdapter && Shareable);
    return &TheResource;
}

NTSTATUS
DxgkVidMmMapAllocationCpu(PDXGKVMM_ALLOCATION Allocation, PVOID *OutVa)
{
    HOST_CHECK(Allocation == &TheAllocation);
    *OutVa = TheBits;
    return STATUS_SUCCESS;
}

static ULONG
CreateFor(BOOLEAN SoftwareDeviceBitmaps, BOOLEAN GdiHardwareAcceleration, D3DKMDT_GDISURFACETYPE ExpectedType)
{
    DXGK_REDIRECTION_SURFACE_CREATE Create;

    TheAdapter.SupportSoftwareDeviceBitmaps = SoftwareDeviceBitmaps;
    TheAdapter.GdiHardwareAcceleration = GdiHardwareAcceleration;
    LastType = D3DKMDT_GDISURFACE_INVALID;
    RtlZeroMemory(&Create, sizeof(Create));
    Create.StructSize = sizeof(Create);
    Create.Width = 8;
    Create.Height = 8;
    Create.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    HOST_CHECK(NT_SUCCESS(DxgkCreateRedirectionSurface(&TheAdapter, NULL, &Create)));
    HOST_CHECK(LastType == ExpectedType);
    HOST_CHECK(Create.CpuAddress == (ULONGLONG)(ULONG_PTR)TheBits && Create.GlobalShare == TheResource.GlobalShareHandle);
    return Create.Flags;
}

int main(void)
{
    TheAdapter.MiniportContext = &TheMiniport;
    TheMiniport.InitData.s.DxgkDdiGetStandardAllocationDriverData = FakeGetStandardAllocationDriverData;
    TheAllocation.Resident = TRUE;
    TheResource.Handle = 0x40000002;
    TheResource.GlobalShareHandle = 0x40000003;

    HOST_CHECK_MSG(CreateFor(FALSE, FALSE, D3DKMDT_GDISURFACE_STAGING_CPUVISIBLE) == 0,
                   "a staging surface on an adapter without GDI hardware acceleration takes a window Blt in system memory");
    HOST_CHECK_MSG(CreateFor(TRUE, FALSE, D3DKMDT_GDISURFACE_TEXTURE_CPUVISIBLE) == DXGK_REDIRECTION_SURFACE_VIDEO_MEMORY,
                   "a software device bitmap is a texture in video memory");
    HOST_CHECK_MSG(CreateFor(FALSE, TRUE, D3DKMDT_GDISURFACE_STAGING_CPUVISIBLE) == DXGK_REDIRECTION_SURFACE_VIDEO_MEMORY,
                   "with GDI hardware acceleration a window Blt lands in the video-memory GDI Blt texture");
    return HOST_CHECK_DONE();
}
