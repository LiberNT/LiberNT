/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Extended MDL, contiguous memory, cache attribute and verifier entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <mm/nt/mint.h>

NTSTATUS
NTAPI
MmAllocateContiguousMemoryEx(
    _In_ PSIZE_T NumberOfBytes,
    _In_ PHYSICAL_ADDRESS LowestAcceptableAddress,
    _In_ PHYSICAL_ADDRESS HighestAcceptableAddress,
    _In_ PHYSICAL_ADDRESS BoundaryAddressMultiple,
    _In_ NODE_REQUIREMENT PreferredNode,
    _In_ ULONG Protect,
    _In_opt_ PVOID PartitionObject,
    _In_ ULONG Tag,
    _In_ ULONG Flags,
    _Out_ PVOID *BaseAddress)
{
    PVOID Va;

    UNREFERENCED_PARAMETER(Tag);

    if (BaseAddress == NULL || NumberOfBytes == NULL)
        return STATUS_INVALID_PARAMETER;
    *BaseAddress = NULL;
    if (*NumberOfBytes == 0 || PartitionObject != NULL ||
        (Flags & ~(ULONG)MM_ALLOCATE_CONTIGUOUS_MEMORY_FAST_ONLY) != 0)
        return STATUS_INVALID_PARAMETER;

    Va = MmAllocateContiguousNodeMemory(*NumberOfBytes, LowestAcceptableAddress, HighestAcceptableAddress,
                                        BoundaryAddressMultiple, Protect, PreferredNode);
    if (Va == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    *BaseAddress = Va;
    *NumberOfBytes = ROUND_TO_PAGES(*NumberOfBytes);
    return STATUS_SUCCESS;
}

PVOID
NTAPI
MmAllocateMappingAddressEx(
    _In_ SIZE_T NumberOfBytes,
    _In_ ULONG PoolTag,
    _In_ ULONG Flags)
{
    /* TODO: MM_MAPPING_ADDRESS_DIVISIBLE does not let parts of the range be mapped independently */
    UNREFERENCED_PARAMETER(Flags);
    return MmAllocateMappingAddress(NumberOfBytes, PoolTag);
}

PMDL
NTAPI
MmAllocatePartitionNodePagesForMdlEx(
    _In_ PHYSICAL_ADDRESS LowAddress,
    _In_ PHYSICAL_ADDRESS HighAddress,
    _In_ PHYSICAL_ADDRESS SkipBytes,
    _In_ SIZE_T TotalBytes,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _In_ MM_NODE_NUMBER_ZERO_BASED IdealNode,
    _In_ ULONG Flags,
    _In_opt_ PVOID PartitionObject)
{
    if (PartitionObject != NULL)
        return NULL;
    return MmAllocateNodePagesForMdlEx(LowAddress, HighAddress, SkipBytes, TotalBytes, CacheType, IdealNode, Flags);
}

VOID
NTAPI
MmFreePagesFromMdlEx(
    _Inout_ PMDL MemoryDescriptorList,
    _In_ ULONG Flags)
{
    /* TODO: MM_DONT_ZERO_ALLOCATION-style free flags do not skip the zeroing of freed pages */
    UNREFERENCED_PARAMETER(Flags);
    MmFreePagesFromMdl(MemoryDescriptorList);
}

static
NTSTATUS
MiCacheTypeOfFrame(
    _In_ ULONG64 Frame,
    _Out_ MEMORY_CACHING_TYPE *CacheType)
{
    LONG Flags;

    if (!MiPfnTracked(&MiSystem.Pfn, Frame))
        return STATUS_INVALID_PARAMETER;

    Flags = MI_ATOMIC_READ32(&MiSystem.Pfn.Pfn[Frame].CacheFlags);
    if (Flags == MI_PFN_CACHE_UNASSIGNED || (Flags & MI_LEAF_CACHE_MASK) == 0)
        *CacheType = MmCached;
    else if (Flags & MI_LEAF_WRITECOMBINE)
        *CacheType = MmWriteCombined;
    else
        *CacheType = MmNonCached;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MmGetCacheAttribute(
    _In_ PHYSICAL_ADDRESS PhysicalAddress,
    _Out_ MEMORY_CACHING_TYPE *CacheType)
{
    if (CacheType == NULL)
        return STATUS_INVALID_PARAMETER;
    return MiCacheTypeOfFrame((ULONG64)PhysicalAddress.QuadPart >> PAGE_SHIFT, CacheType);
}

NTSTATUS
NTAPI
MmGetCacheAttributeEx(
    _In_ PHYSICAL_ADDRESS PhysicalAddress,
    _In_ ULONG Flags,
    _Out_ MEMORY_CACHING_TYPE *CacheType)
{
    if (CacheType == NULL || Flags != 0)
        return STATUS_INVALID_PARAMETER;
    return MiCacheTypeOfFrame((ULONG64)PhysicalAddress.QuadPart >> PAGE_SHIFT, CacheType);
}

PPHYSICAL_MEMORY_RANGE
NTAPI
MmGetPhysicalMemoryRangesEx2(
    _In_opt_ PVOID PartitionObject,
    _In_ ULONG Flags)
{
    if (Flags != 0)
        return NULL;
    return MmGetPhysicalMemoryRangesEx(PartitionObject);
}

LOGICAL
NTAPI
MmIsDriverSuspectForVerifier(
    _In_ struct _DRIVER_OBJECT *DriverObject)
{
    ASSERT(DriverObject != NULL);
    return MmIsDriverVerifying(DriverObject);
}

NTSTATUS
NTAPI
MmAddVerifierSpecialThunks(
    _In_ ULONG_PTR EntryRoutine,
    _In_reads_bytes_(ThunkBufferSize) PVOID ThunkBuffer,
    _In_ ULONG ThunkBufferSize)
{
    UNREFERENCED_PARAMETER(EntryRoutine);
    UNREFERENCED_PARAMETER(ThunkBuffer);
    UNREFERENCED_PARAMETER(ThunkBufferSize);
    /* FIXME: there is no driver verifier to route the thunks through */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
MmMapMdl(
    _Inout_ PMDL MemoryDescriptorList,
    _In_ ULONG Protection,
    _In_ PMM_MDL_ROUTINE DriverRoutine,
    _In_opt_ PVOID DriverContext)
{
    ULONG Priority = NormalPagePriority;
    PVOID Va;

    if (MemoryDescriptorList == NULL || DriverRoutine == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Protection != PAGE_READONLY && Protection != PAGE_READWRITE)
        return STATUS_INVALID_PARAMETER_2;
    if (Protection == PAGE_READONLY)
        Priority |= MdlMappingNoWrite;

    Va = MmMapLockedPagesSpecifyCache(MemoryDescriptorList, KernelMode, MmCached, NULL, FALSE, Priority);
    if (Va == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    DriverRoutine(DriverContext, Va);
    MmUnmapLockedPages(Va, MemoryDescriptorList);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MmMapMemoryDumpMdlEx(
    _In_ PVOID Va,
    _In_ PFN_NUMBER PageTotal,
    _Inout_ PMDL MemoryDumpMdl,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Va);
    UNREFERENCED_PARAMETER(PageTotal);
    UNREFERENCED_PARAMETER(MemoryDumpMdl);
    UNREFERENCED_PARAMETER(Flags);
    /* FIXME: the dump stack maps its pages itself and has no reserved dump mapping to hand out */
    return STATUS_NOT_SUPPORTED;
}

MM_MDL_PAGE_CONTENTS_STATE
NTAPI
MmMdlPageContentsState(
    _Inout_ PMDL MemoryDescriptorList,
    _In_ MM_MDL_PAGE_CONTENTS_STATE State)
{
    ASSERT(MemoryDescriptorList != NULL);

    if (State == MmMdlPageContentsInvariant)
        MemoryDescriptorList->MdlFlags |= MDL_PAGE_CONTENTS_INVARIANT;
    else if (State == MmMdlPageContentsDynamic)
        MemoryDescriptorList->MdlFlags &= ~MDL_PAGE_CONTENTS_INVARIANT;
    return (MemoryDescriptorList->MdlFlags & MDL_PAGE_CONTENTS_INVARIANT) ?
           MmMdlPageContentsInvariant : MmMdlPageContentsDynamic;
}

LOGICAL
NTAPI
MmMdlPagesAreZero(
    _In_ PMDL Mdl)
{
    PUCHAR Va;
    ULONG Length, Index;
    BOOLEAN Mapped;
    LOGICAL Zero = TRUE;

    ASSERT(Mdl != NULL);

    Mapped = (Mdl->MdlFlags & (MDL_MAPPED_TO_SYSTEM_VA | MDL_SOURCE_IS_NONPAGED_POOL)) == 0;
    Va = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority | MdlMappingNoExecute);
    if (Va == NULL)
        return FALSE;
    Length = MmGetMdlByteCount(Mdl);
    for (Index = 0; Index < Length; Index++)
    {
        if (Va[Index] != 0)
        {
            Zero = FALSE;
            break;
        }
    }
    if (Mapped)
        MmUnmapLockedPages(Va, Mdl);
    ASSERT(!Mapped || !(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA));
    return Zero;
}

LOGICAL
NTAPI
MmAreMdlPagesCached(
    _In_ PMDL MemoryDescriptorList)
{
    PPFN_NUMBER Pages;
    ULONG Count, Index;
    MEMORY_CACHING_TYPE CacheType;

    ASSERT(MemoryDescriptorList != NULL);

    if (MemoryDescriptorList->MdlFlags & MDL_IO_SPACE)
        return FALSE;
    Pages = MmGetMdlPfnArray(MemoryDescriptorList);
    Count = ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(MemoryDescriptorList),
                                           MmGetMdlByteCount(MemoryDescriptorList));
    for (Index = 0; Index < Count; Index++)
    {
        if (!NT_SUCCESS(MiCacheTypeOfFrame(Pages[Index], &CacheType)) || CacheType != MmCached)
            return FALSE;
    }
    return TRUE;
}

HANDLE
NTAPI
MmSecureVirtualMemoryEx(
    _In_reads_bytes_(Size) PVOID Address,
    _In_ SIZE_T Size,
    _In_ ULONG ProbeMode,
    _In_ ULONG Flags)
{
    if (Flags & ~(ULONG)(MM_SECURE_EXCLUSIVE | MM_SECURE_NO_CHANGE | MM_SECURE_USER_MODE_ONLY | MM_SECURE_NO_INHERIT))
        return NULL;
    /* TODO: the secure flags do not change how the range is protected against later changes */
    return MmSecureVirtualMemory(Address, Size, ProbeMode);
}

NTSTATUS
NTAPI
MmSetPermanentCacheAttribute(
    _In_ PHYSICAL_ADDRESS StartAddress,
    _In_ LARGE_INTEGER NumberOfBytes,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(StartAddress);
    UNREFERENCED_PARAMETER(Flags);

    if (NumberOfBytes.QuadPart <= 0 || CacheType < MmNonCached || CacheType >= MmMaximumCacheType)
        return STATUS_INVALID_PARAMETER;
    /* FIXME: physical ranges outside the PFN database have no attribute table to make permanent */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
MmProtectDriverSection(
    _In_ PVOID AddressWithinSection,
    _In_ SIZE_T Size,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Flags);

    if (AddressWithinSection == NULL)
        return STATUS_INVALID_PARAMETER;
    /* FIXME: driver image sections cannot be made read-only after initialization yet */
    return STATUS_NOT_SUPPORTED;
}

ULONGLONG
NTAPI
MmGetMaximumFileSectionSize(VOID)
{
    PAGED_CODE();

    return MI_MAXIMUM_SEGMENT_PAGES * PAGE_SIZE;
}

NTSTATUS
NTAPI
MmIsFileSectionActive(
    _In_ PSECTION_OBJECT_POINTERS FsSectionPointer,
    _In_ ULONG Flags,
    _Out_ PLOGICAL SectionIsActive)
{
    PMI_CONTROL_AREA Control;
    LOGICAL Active = FALSE;

    PAGED_CODE();

    if (FsSectionPointer == NULL || SectionIsActive == NULL || Flags == 0 ||
        (Flags & ~(MM_IS_FILE_SECTION_ACTIVE_IMAGE | MM_IS_FILE_SECTION_ACTIVE_DATA | MM_IS_FILE_SECTION_ACTIVE_USER)))
        return STATUS_INVALID_PARAMETER;
    if (!(Flags & (MM_IS_FILE_SECTION_ACTIVE_IMAGE | MM_IS_FILE_SECTION_ACTIVE_DATA)) ||
        (Flags & (MM_IS_FILE_SECTION_ACTIVE_IMAGE | MM_IS_FILE_SECTION_ACTIVE_DATA)) ==
        (MM_IS_FILE_SECTION_ACTIVE_IMAGE | MM_IS_FILE_SECTION_ACTIVE_DATA))
        return STATUS_INVALID_PARAMETER;

    if ((Flags & MM_IS_FILE_SECTION_ACTIVE_IMAGE) && FsSectionPointer->ImageSectionObject != NULL)
    {
        /* FIXME: an image control area kept only as a cache counts as active */
        Active = TRUE;
    }
    if (!Active && (Flags & MM_IS_FILE_SECTION_ACTIVE_DATA))
    {
        Control = MiReferenceDataControlArea(FsSectionPointer);
        if (Control != NULL)
        {
            /* FIXME: MM_IS_FILE_SECTION_ACTIVE_USER does not exclude system views; the segment keeps no separate user view count */
            Active = MI_ATOMIC_READ32(&Control->Segment->MappedViews) != 0 ||
                     MI_ATOMIC_READ32(&Control->Segment->SectionObjects) != 0;
            MiDereferenceControlArea(Control);
        }
    }
    *SectionIsActive = Active;
    return STATUS_SUCCESS;
}
