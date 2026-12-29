/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntos/mm/nt/ntphys.h
 * PURPOSE:     Account for physical memory described by the loader
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

static inline
BOOLEAN
MiMemoryTypeIsInvisible(
    _In_ TYPE_OF_MEMORY MemoryType)
{
    return (BOOLEAN)(MemoryType == LoaderFirmwarePermanent || MemoryType == LoaderSpecialMemory ||
                     MemoryType == LoaderHALCachedMemory || MemoryType == LoaderBBTMemory ||
                     MemoryType == LoaderBad);
}

static inline
VOID
MiCountPhysicalRun(
    _In_ PMEMORY_ALLOCATION_DESCRIPTOR Descriptor)
{
    ASSERT(Descriptor->PageCount != 0);
    ASSERT(!MiMemoryTypeIsInvisible(Descriptor->MemoryType));
    MmNumberOfPhysicalPages += (PFN_COUNT)Descriptor->PageCount;

    if (Descriptor->BasePage < MmLowestPhysicalPage)
        MmLowestPhysicalPage = Descriptor->BasePage;

    if (Descriptor->BasePage + Descriptor->PageCount - 1 > MmHighestPhysicalPage)
        MmHighestPhysicalPage = Descriptor->BasePage + Descriptor->PageCount - 1;
}
