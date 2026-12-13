/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Adapter memory-management answers taken from the kernel-mode adapter
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "runtime_private.h"
#include <winternl.h>
#include <d3dkmthk.h>

UINT d3d12_runtime_process_va_bits(UINT km_adapter, UINT resource_bits)
{
    D3DKMT_WDDM_2_0_CAPS caps = {0};
    D3DKMT_QUERY_GPUMMU_CAPS mmu = {0};
    D3DKMT_QUERYADAPTERINFO query = {0};
    ULONG_PTR highest;
    SYSTEM_INFO info;
    UINT bits = 0;

    query.hAdapter = km_adapter;
    query.Type = KMTQAITYPE_WDDM_2_0_CAPS;
    query.pPrivateDriverData = &caps;
    query.PrivateDriverDataSize = sizeof(caps);
    if (km_adapter && NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)) && caps.IoMmuSupported && !caps.GpuMmuSupported)
    {
        GetSystemInfo(&info);
        for (highest = (ULONG_PTR)info.lpMaximumApplicationAddress; highest; highest >>= 1)
            ++bits;
        return bits;
    }
    query.Type = KMTQAITYPE_QUERY_GPUMMU_CAPS;
    query.pPrivateDriverData = &mmu;
    query.PrivateDriverDataSize = sizeof(mmu);
    if (km_adapter && NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)) && mmu.Caps.VirtualAddressBitCount)
        return mmu.Caps.VirtualAddressBitCount;
    return resource_bits;
}

BOOL d3d12_runtime_isolated_mmu(UINT km_adapter)
{
    D3DKMT_WDDM_2_0_CAPS caps = {0};
    D3DKMT_QUERYADAPTERINFO query = {0};

    query.hAdapter = km_adapter;
    query.Type = KMTQAITYPE_WDDM_2_0_CAPS;
    query.pPrivateDriverData = &caps;
    query.PrivateDriverDataSize = sizeof(caps);
    if (!km_adapter || !NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)))
        return TRUE;
    return !caps.IoMmuSupported || caps.GpuMmuSupported;
}
