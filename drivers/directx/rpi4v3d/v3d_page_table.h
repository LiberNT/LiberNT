/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Describe the V3D page table levels to dxgkrnl
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#define V3D42_GPUVA_BITS          32
#define V3D42_GPUVA_LEVELS        2
#define V3D42_GPUVA_INDEX_BITS    10

static inline NTSTATUS
V3dQueryPageTableLevel(CONST DXGKARG_QUERYADAPTERINFO *Query)
{
    const DXGK_QUERYPAGETABLELEVELDESCIN *Input = Query->pInputData;
    DXGK_PAGE_TABLE_LEVEL_DESC *Desc = Query->pOutputData;

    if (!Input || Query->InputDataSize < sizeof(*Input) || !Desc)
        return STATUS_INVALID_PARAMETER;
    if (Query->OutputDataSize < sizeof(*Desc))
        return STATUS_BUFFER_TOO_SMALL;
    if (Input->PhysicalAdapterIndex || Input->LevelIndex >= V3D42_GPUVA_LEVELS)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Desc, sizeof(*Desc));
    Desc->PageTableIndexBitCount = V3D42_GPUVA_INDEX_BITS;
    Desc->PageTableSizeInBytes = (1u << V3D42_GPUVA_INDEX_BITS) * sizeof(DXGK_PTE);
    Desc->PageTableAlignmentInBytes = PAGE_SIZE;
    return STATUS_SUCCESS;
}