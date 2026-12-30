/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The driver alone sizes the primaries, the shadow and the redirection surfaces of the desktop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidpn.c"
#include "drivers/directx/dxgkrnl/display_core.c"
#include <hostrt.h>

#define WIDTH 3440
#define HEIGHT 1440
#define LINEAR_PITCH (3456 * 4)
/* 64 KB tiles of 128 by 128 pixels: 27 by 12 of them hold 3440 by 1440 pixels */
#define TILED_SIZE (27 * 12 * 0x10000)

static DXGKRNL_ADAPTER TheAdapter;
static DXGKRNL_MINIPORT_CONTEXT TheMiniport;
static DXGKVMM_ALLOCATION TheAllocation;
static DXGKVMM_RESOURCE TheResource;
static ULONG TheBits[4];
static ULONG Creations;
static SIZE_T SizeIn;
static SIZE_T SizeOut;
static ULONG ScanOuts;

static NTSTATUS APIENTRY
DriverStandardAllocation(const HANDLE hAdapter, DXGKARG_GETSTANDARDALLOCATIONDRIVERDATA *Args)
{
    HOST_CHECK(hAdapter == NULL);
    if (Args->StandardAllocationType == DXGK_STDALLOCATION_SHADOWSURFACE)
        Args->pCreateShadowSurfaceData->Pitch = LINEAR_PITCH;
    else if (Args->StandardAllocationType == DXGK_STDALLOCATION_GDISURFACE)
        Args->pCreateGdiSurfaceData->Pitch = LINEAR_PITCH;
    else
        HOST_CHECK(Args->StandardAllocationType == DXGK_STDALLOCATION_SHAREDPRIMARYSURFACE);
    Args->AllocationPrivateDriverDataSize = 0;
    Args->ResourcePrivateDriverDataSize = 0;
    return STATUS_SUCCESS;
}

BOOLEAN DxgkAdapterHasUserModeDriver(PDXGKRNL_ADAPTER Adapter) { return Adapter == &TheAdapter; }
BOOLEAN DxgkIsDisplayAdapter(PDXGKRNL_ADAPTER Adapter) { return Adapter == &TheAdapter; }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER Adapter) { return Adapter == &TheAdapter; }
BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { return TRUE; }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER Adapter) { HOST_CHECK(Adapter == &TheAdapter); }
VOID DxgkpBeginSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER Adapter) { Adapter->SharedSurfaceMutationDepth++; }
VOID DxgkpEndSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER Adapter) { Adapter->SharedSurfaceMutationDepth--; }
VOID DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation) { HOST_CHECK(Allocation == &TheAllocation); }
VOID DxgkVidMmDereferenceResource(PDXGKVMM_RESOURCE Resource) { HOST_CHECK(Resource == &TheResource); }
NTSTATUS DxgkVidMmAcquireDeviceResidencyReference(PDXGKVMM_ALLOCATION Allocation, PDXGKRNL_DEVICE Device) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmEnsureAllocationApertureMapped(PDXGKVMM_ALLOCATION Allocation) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmAttachAllocationToResource(PDXGKVMM_RESOURCE Resource, PDXGKVMM_ALLOCATION Allocation) { return STATUS_SUCCESS; }

NTSTATUS
DxgkVidMmCreateAllocation(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_DEVICE Device, DXGK_ALLOCATIONINFO *AllocInfo,
                          CONST VOID *CreatePrivateDriverData, UINT CreatePrivateDriverDataSize,
                          HANDLE ResourceHandle, DXGK_CREATEALLOCATIONFLAGS CreateFlags,
                          D3DDDI_VIDEO_PRESENT_SOURCE_ID PrimaryVidPnSourceId,
                          PHANDLE OutHandle, PHANDLE OutResourceHandle)
{
    HOST_CHECK(Adapter == &TheAdapter && ResourceHandle == NULL && CreateFlags.Resource);
    Creations++;
    SizeIn = AllocInfo->Size;
    AllocInfo->Size = SizeOut;
    *OutHandle = (HANDLE)(ULONG_PTR)0x40000040;
    *OutResourceHandle = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkVidMmReferenceAllocation(HANDLE Handle, PDXGKRNL_ADAPTER ExpectedAdapter, PDXGKRNL_DEVICE ExpectedDevice,
                             PDXGKVMM_ALLOCATION *OutAllocation)
{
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

NTSTATUS
DxgkPresentScanOutSourcePrimary(PDXGKRNL_ADAPTER Adapter, PDXGKVMM_ALLOCATION Allocation, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source,
                                ULONG Width, ULONG Height)
{
    HOST_CHECK(Source == 1 && Width == WIDTH && Height == HEIGHT);
    ScanOuts++;
    return STATUS_SUCCESS;
}

static VOID
Expect(SIZE_T DriverSize)
{
    Creations = 0;
    SizeIn = MAXULONG_PTR;
    SizeOut = DriverSize;
}

int main(void)
{
    DXGK_REDIRECTION_SURFACE_CREATE Create;

    TheAdapter.MiniportContext = &TheMiniport;
    TheAdapter.NumberOfVideoPresentSources = 2;
    TheAdapter.CommittedWidth = WIDTH;
    TheAdapter.CommittedHeight = HEIGHT;
    TheMiniport.InitData.s.DxgkDdiGetStandardAllocationDriverData = DriverStandardAllocation;
    KeInitializeMutex(&TheAdapter.VidPnMutex, 0);
    KeInitializeMutex(&TheAdapter.SharedPrimaryMutex, 0);
    KeInitializeMutex(&TheAllocation.ResidencyLock, 0);
    TheAdapter.SharedPrimaryMutex.OwnerThread = KeGetCurrentThread();
    TheAllocation.Resident = TRUE;
    TheAllocation.Adapter = &TheAdapter;
    TheResource.Handle = 0x40000002;
    TheResource.GlobalShareHandle = 0x40000003;

    Expect(TILED_SIZE);
    HOST_CHECK(NT_SUCCESS(DxgkpEnsureSharedPrimarySizeLocked(&TheAdapter, 0, WIDTH, HEIGHT, FALSE)));
    HOST_CHECK(Creations == 1);
    HOST_CHECK_MSG(SizeIn == 0, "the shared primary is requested without a size");
    HOST_CHECK(TheAdapter.SharedPrimaryWidth == WIDTH && TheAdapter.SharedPrimaryHeight == HEIGHT);

    Expect(LINEAR_PITCH * HEIGHT);
    HOST_CHECK(NT_SUCCESS(DxgkpEnsureSharedShadowSurfaceLocked(&TheAdapter, 0)));
    HOST_CHECK(Creations == 1);
    HOST_CHECK_MSG(SizeIn == 0, "the shadow is requested without a size");
    HOST_CHECK_MSG(TheAdapter.ShadowFbSize == LINEAR_PITCH * HEIGHT && TheAdapter.ShadowFbPitch == LINEAR_PITCH,
                   "the shadow has the driver's size and pitch");

    Expect(TILED_SIZE);
    HOST_CHECK(NT_SUCCESS(DxgkpEnsureSourcePrimaryLocked(&TheAdapter, 1, WIDTH, HEIGHT, D3DDDIFMT_A8R8G8B8)));
    HOST_CHECK(Creations == 1 && ScanOuts == 1);
    HOST_CHECK_MSG(SizeIn == 0, "the primary of a further source is requested without a size");

    RtlZeroMemory(&Create, sizeof(Create));
    Create.StructSize = sizeof(Create);
    Create.Width = WIDTH;
    Create.Height = HEIGHT;
    Create.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Expect(LINEAR_PITCH * (HEIGHT + 32));
    HOST_CHECK(NT_SUCCESS(DxgkCreateRedirectionSurface(&TheAdapter, NULL, &Create)));
    HOST_CHECK(Creations == 1);
    HOST_CHECK_MSG(SizeIn == 0, "a redirection surface is requested without a size");
    HOST_CHECK_MSG(Create.AllocationBytes == LINEAR_PITCH * (HEIGHT + 32), "a redirection surface reports the driver's size");
    return HOST_CHECK_DONE();
}
