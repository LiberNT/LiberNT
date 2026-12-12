/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Report the V3D MMU's GPU virtual address capabilities to dxgkrnl
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

static inline NTSTATUS
V3dQueryMmuCaps(CONST DXGKARG_QUERYADAPTERINFO *Query)
{
    DXGK_GPUMMUCAPS *Caps = Query->pOutputData;
    if (!Caps) return STATUS_INVALID_PARAMETER;
    if (Query->OutputDataSize < sizeof(*Caps)) return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Caps, sizeof(*Caps));
    Caps->ReadOnlyMemorySupported = 1;
    Caps->ExplicitPageTableInvalidation = 1;
    Caps->PageTableUpdateRequireAddressSpaceIdle = 1;
    Caps->PageTableUpdateMode = DXGK_PAGETABLEUPDATE_CPU_VIRTUAL;
    Caps->VirtualAddressBitCount = V3D42_GPUVA_BITS;
    Caps->PageTableLevelCount = V3D42_GPUVA_LEVELS;
    return STATUS_SUCCESS;
}

static inline SIZE_T APIENTRY
V3dRootPageTableSize(HANDLE Adapter, DXGKARG_GETROOTPAGETABLESIZE *Args)
{
    if (!Adapter || !Args || Args->PhysicalAdapterIndex || !Args->NumberOfPte ||
        Args->NumberOfPte > (1u << V3D42_GPUVA_INDEX_BITS)) return 0;
    return (SIZE_T)Args->NumberOfPte * sizeof(DXGK_PTE);
}