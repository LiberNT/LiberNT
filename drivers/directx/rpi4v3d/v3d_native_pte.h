/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Encode dxgkrnl page table entries in the V3D MMU format
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#ifndef V3D_PTE_VALID
#define V3D_PTE_WRITEABLE (1u << 29)
#define V3D_PTE_VALID (1u << 28)
#define V3D_PTE_PAGE_NUMBER_MASK (V3D_PTE_VALID - 1u)
#endif

static inline NTSTATUS
V3dEncodeNativePte(CONST DXGK_PTE *Pte, ULONG LocalSegment, ULONGLONG LocalBase,
                   ULONGLONG LocalBytes, CONST PHYSICAL_ADDRESS *Scratch, PULONG NativePte)
{
    ULONGLONG Physical;

    *NativePte = 0;
    if (Pte->Valid && Pte->Zero)
        return STATUS_INVALID_PARAMETER;
    if (Pte->LargePage || Pte->PageTablePageSize != DXGK_PTE_PAGE_TABLE_PAGE_4KB ||
        Pte->PhysicalAdapterIndex != 0)
        return STATUS_NOT_SUPPORTED;

    if (Pte->Valid)
    {
        if (Pte->PageAddress > (MAXULONGLONG >> PAGE_SHIFT))
            return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
        Physical = Pte->PageAddress << PAGE_SHIFT;
        if (Pte->Segment == LocalSegment)
        {
            if (Physical >= LocalBytes || Physical > MAXULONGLONG - LocalBase)
                return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
            Physical += LocalBase;
        }
        else if (Pte->Segment != 0)
            return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
    }
    else if (Pte->Zero)
    {
        if (!Scratch) return STATUS_DEVICE_NOT_READY;
        Physical = Scratch->QuadPart;
    }
    else return STATUS_SUCCESS;

    if ((Physical & (PAGE_SIZE - 1)) || (Physical >> PAGE_SHIFT) > V3D_PTE_PAGE_NUMBER_MASK)
        return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
    *NativePte = (ULONG)(Physical >> PAGE_SHIFT) | V3D_PTE_VALID;
    if (Pte->Valid && !Pte->ReadOnly) *NativePte |= V3D_PTE_WRITEABLE;
    return STATUS_SUCCESS;
}