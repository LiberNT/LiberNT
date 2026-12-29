/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntmapping.c
 * PURPOSE:     NT reserved mapping interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifdef MM_HOST_TEST
#include <mmcc/nvs/core/ntmappingshim.h>
#else
#include <mm/nt/mint.h>
#endif

/* Neither header entry may look valid: bits 1:0 stay clear, and the tag's low two bits ride with the count. */
static
VOID
MiMappingWriteHeader(
    _Inout_ PMI_PTE Slot,
    _Inout_ PMI_PTE TagSlot,
    _In_ ULONG64 Pages,
    _In_ ULONG PoolTag)
{
    ASSERT(Pages != 0 && Pages < MI_PAGEFILE_SLOT_LIMIT);
    MiArchPteWrite(Slot, MiSoftMake(MiSoftNone, MI_PROT_NOACCESS, Pages) | ((MI_PTE)(PoolTag & 3) << MI_SOFT_FILE_SHIFT));
    MiArchPteWrite(TagSlot, ~(MI_PTE)MAXULONG | (PoolTag & ~3UL));
}

static
ULONG
MiMappingPages(
    _In_ PMI_PTE Slot)
{
    MI_PTE Header = MiArchPteRead(Slot);

    ASSERT(!MiArchPteIsValid(Header));
    ASSERT(MiSoftKind(Header) == MiSoftNone);
    ASSERT(MiSoftProtection(Header) == MI_PROT_NOACCESS);
    return (ULONG)MiSoftValue(Header);
}

static
ULONG
MiMappingTag(
    _In_ PMI_PTE Slot,
    _In_ PMI_PTE TagSlot)
{
    MI_PTE Tag = MiArchPteRead(TagSlot);

    ASSERT(!MiArchPteIsValid(Tag));
    ASSERT((Tag & ~(MI_PTE)MAXULONG) == ~(MI_PTE)MAXULONG);
    ASSERT((Tag & 3) == 0);
    return (ULONG)Tag | MiSoftFile(MiArchPteRead(Slot));
}

PVOID
NTAPI
MmAllocateMappingAddress(
    _In_ SIZE_T NumberOfBytes,
    _In_ ULONG PoolTag)
{
    ULONG64 Pages = BYTES_TO_PAGES((ULONG64)NumberOfBytes);
    ULONG64 Base;
    PMI_PTE Slot;
    PMI_PTE TagSlot;

    if (Pages == 0)
        KeBugCheckEx(SYSTEM_PTE_MISUSE, 0x100, 0, PoolTag, 0);

    if (PoolTag == 0 || Pages >= 0xFFFFFFFEULL || Pages >= MI_PAGEFILE_SLOT_LIMIT)
        return NULL;

    Base = MiReserveSystemPtes(&MiSystem, (ULONG)Pages + 2);
    if (Base == 0)
        return NULL;

    Slot = MiPtLookup(&MiSystem.SystemSpace, Base, NULL);
    TagSlot = MiPtLookup(&MiSystem.SystemSpace, Base + PAGE_SIZE, NULL);
    ASSERT(Slot != NULL && TagSlot != NULL);
    ASSERT(MiArchPteRead(Slot) == 0 && MiArchPteRead(TagSlot) == 0);
    MiMappingWriteHeader(Slot, TagSlot, Pages, PoolTag);
    ASSERT(MiMappingPages(Slot) == Pages);
    ASSERT(MiMappingTag(Slot, TagSlot) == PoolTag);
    return (PVOID)(ULONG_PTR)(Base + 2 * PAGE_SIZE);
}

VOID
NTAPI
MmFreeMappingAddress(
    _In_ PVOID BaseAddress,
    _In_ ULONG PoolTag)
{
    ULONG64 Base = (ULONG64)(ULONG_PTR)PAGE_ALIGN(BaseAddress) - 2 * PAGE_SIZE;
    PMI_PTE Slot = MiPtLookup(&MiSystem.SystemSpace, Base, NULL);
    PMI_PTE TagSlot = MiPtLookup(&MiSystem.SystemSpace, Base + PAGE_SIZE, NULL);
    ULONG Pages;
    ULONG Tag;

    ASSERT(Slot != NULL && TagSlot != NULL);
    Pages = MiMappingPages(Slot);
    ASSERT(Pages != 0 && Pages < 0xFFFFFFFEUL);
    Tag = MiMappingTag(Slot, TagSlot);
    if (Tag != PoolTag)
        KeBugCheckEx(SYSTEM_PTE_MISUSE, 0x101, (ULONG_PTR)BaseAddress, PoolTag, Tag);

    MiArchPteWrite(Slot, 0);
    MiArchPteWrite(TagSlot, 0);
    MiReleaseSystemPtes(&MiSystem, Base, Pages + 2);
}

PVOID
NTAPI
MmMapLockedPagesWithReservedMapping(
    _In_ PVOID MappingAddress,
    _In_ ULONG PoolTag,
    _In_ PMDL Mdl,
    _In_ MEMORY_CACHING_TYPE CacheType)
{
    ULONG64 Returned = (ULONG64)(ULONG_PTR)ALIGN_DOWN_POINTER_BY(MappingAddress, 16);
    ULONG64 Base = (ULONG64)(ULONG_PTR)PAGE_ALIGN(MappingAddress);
    PMI_PTE Slot = MiPtLookup(&MiSystem.SystemSpace, Base - 2 * PAGE_SIZE, NULL);
    PMI_PTE TagSlot = MiPtLookup(&MiSystem.SystemSpace, Base - PAGE_SIZE, NULL);
    ULONG Count = ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), Mdl->ByteCount);
    ULONG Type = (ULONG)CacheType;
    ULONG Tag;

    if (Type >= MmMaximumCacheType)
        return NULL;

    ASSERT(Slot != NULL && TagSlot != NULL);
    ASSERT(MiMappingPages(Slot) != 0);
    ASSERT(Mdl->ByteOffset < PAGE_SIZE);
    /* FIXME: MappingAddress must be the reservation start; Windows also takes an address inside it */
    Tag = MiMappingTag(Slot, TagSlot);
    if (Tag != PoolTag)
        KeBugCheckEx(SYSTEM_PTE_MISUSE, 0x104, (ULONG_PTR)MappingAddress, PoolTag, Tag);

    if (Count > MiMappingPages(Slot))
        return NULL;

    if (!NT_SUCCESS(MiSystemMapFrames(&MiSystem, Base, (const MI_FRAME_NUMBER *)MmGetMdlPfnArray(Mdl), Count,
                                      MI_PROT_READWRITE,
                                      MI_LEAF_PFN_CACHE |
                                      ((Type == MmNonCached || Type == MmNonCachedUnordered) ? MI_LEAF_NOCACHE :
                                       (Type == MmWriteCombined || Type == MmUSWCCached) ? MI_LEAF_WRITECOMBINE : 0),
                                      FALSE)))
    {
        return NULL;
    }

    Mdl->MappedSystemVa = (PVOID)(ULONG_PTR)(Returned + Mdl->ByteOffset);
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    return Mdl->MappedSystemVa;
}

VOID
NTAPI
MmUnmapReservedMapping(
    _In_ PVOID BaseAddress,
    _In_ ULONG PoolTag,
    _In_ PMDL Mdl)
{
    ULONG64 Base = (ULONG64)(ULONG_PTR)PAGE_ALIGN(BaseAddress);

    UNREFERENCED_PARAMETER(PoolTag);

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Mdl != NULL);
    ASSERT(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA);
    ASSERT(Mdl->MappedSystemVa != NULL);
    MiSystemUnmap(&MiSystem, Base, ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), Mdl->ByteCount), FALSE);
    Mdl->MdlFlags &= ~(MDL_MAPPED_TO_SYSTEM_VA | MDL_PARTIAL_HAS_BEEN_MAPPED);
}
