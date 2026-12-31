/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Raspberry Pi 5 driver sizes the standard surfaces it is asked for without a size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* On another host than the ARM64 machine of this driver */
#ifndef _M_ARM64
#define _ARM64_BARRIER_SY 0xF
#define __dsb(Type) __sync_synchronize()
#endif

#include "drivers/directx/rpi5vc4/rpi5vc4_wddm.c"
#include <hostrt.h>

#define WIDTH 1366
#define HEIGHT 768
#define PITCH (1408 * 4)

static RPI5VC4_DEVICE_EXTENSION Extension;

static SIZE_T
Create(D3DKMDT_STANDARDALLOCATION_TYPE Type, D3DKMDT_GDISURFACETYPE GdiType, ULONG Pitch)
{
    D3DKMDT_SHAREDPRIMARYSURFACEDATA Primary = { WIDTH, HEIGHT, D3DDDIFMT_X8R8G8B8, { 60, 1 }, 0 };
    D3DKMDT_SHADOWSURFACEDATA Shadow = { WIDTH, HEIGHT, D3DDDIFMT_X8R8G8B8, Pitch };
    D3DKMDT_GDISURFACEDATA Gdi = { WIDTH, HEIGHT, D3DDDIFMT_A8R8G8B8, GdiType, { 0 }, Pitch };
    DXGKARG_GETSTANDARDALLOCATIONDRIVERDATA Query;
    RPI5VC4_STANDARD_ALLOCATION_DATA AllocationData;
    RPI5VC4_RESOURCE_DATA ResourceData;
    DXGKARG_CREATEALLOCATION Args;
    DXGK_ALLOCATIONINFO Info;
    SIZE_T Size;

    RtlZeroMemory(&Query, sizeof(Query));
    Query.StandardAllocationType = Type;
    if (Type == DXGK_STDALLOCATION_SHAREDPRIMARYSURFACE)
        Query.pCreateSharedPrimarySurfaceData = &Primary;
    else if (Type == DXGK_STDALLOCATION_SHADOWSURFACE)
        Query.pCreateShadowSurfaceData = &Shadow;
    else
        Query.pCreateGdiSurfaceData = &Gdi;
    Query.pAllocationPrivateDriverData = &AllocationData;
    Query.AllocationPrivateDriverDataSize = sizeof(AllocationData);
    Query.pResourcePrivateDriverData = &ResourceData;
    Query.ResourcePrivateDriverDataSize = sizeof(ResourceData);
    HOST_CHECK(Rpi5Vc4DdiGetStandardAllocationDriverData(&Extension, &Query) == STATUS_SUCCESS);

    RtlZeroMemory(&Info, sizeof(Info));
    Info.pPrivateDriverData = &AllocationData;
    Info.PrivateDriverDataSize = sizeof(AllocationData);
    RtlZeroMemory(&Args, sizeof(Args));
    Args.pAllocationInfo = &Info;
    Args.NumAllocations = 1;
    Args.Flags.Resource = 1;
    Args.pPrivateDriverData = &ResourceData;
    Args.PrivateDriverDataSize = sizeof(ResourceData);
    if (Rpi5Vc4DdiCreateAllocation(&Extension, &Args) != STATUS_SUCCESS)
        return 0;
    Size = Info.Size;
    ExFreePoolWithTag(Info.hAllocation, RPI5VC4_POOL_TAG);
    return Size;
}

int main(void)
{
    Extension.VramSize = 64 * 1024 * 1024;

    HOST_CHECK_MSG(Create(DXGK_STDALLOCATION_SHAREDPRIMARYSURFACE, D3DKMDT_GDISURFACE_INVALID, 0) ==
                   ROUND_TO_PAGES(WIDTH * 4 * HEIGHT), "the shared primary holds every row");
    HOST_CHECK_MSG(Create(DXGK_STDALLOCATION_SHADOWSURFACE, D3DKMDT_GDISURFACE_INVALID, PITCH) ==
                   ROUND_TO_PAGES(PITCH * HEIGHT), "the shadow holds every row of its pitch");
    HOST_CHECK_MSG(Create(DXGK_STDALLOCATION_GDISURFACE, D3DKMDT_GDISURFACE_STAGING_CPUVISIBLE, PITCH) ==
                   ROUND_TO_PAGES(PITCH * HEIGHT), "a staging surface holds every row of its pitch");
    HOST_CHECK_MSG(Create(DXGK_STDALLOCATION_GDISURFACE, D3DKMDT_GDISURFACE_TEXTURE, PITCH) ==
                   ROUND_TO_PAGES(PITCH * HEIGHT), "a texture surface holds every row of its pitch");
    return HOST_CHECK_DONE();
}
