/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMA common buffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hal.h>

typedef struct _COMMON_BUFFER_ELEMENT
{
    PVOID VirtualAddress;
    PHYSICAL_ADDRESS LogicalAddress;
} COMMON_BUFFER_ELEMENT, *PCOMMON_BUFFER_ELEMENT;

struct _DMA_COMMON_BUFFER_VECTOR
{
    PVOID Block;
    ULONG NumberOfElements;
    COMMON_BUFFER_ELEMENT Elements[ANYSIZE_ARRAY];
};

static
PVOID
HalpAllocateBuffer(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONGLONG LowestAddress,
    _In_ ULONGLONG HighestAddress,
    _In_ SIZE_T Length,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _Out_ PPHYSICAL_ADDRESS LogicalAddress)
{
    PHYSICAL_ADDRESS Lowest, Highest, Boundary;
    PVOID Buffer;

    Lowest.QuadPart = LowestAddress;
    Highest.QuadPart = min(HighestAddress, AdapterObject->HighestAddress);
    Boundary.QuadPart = AdapterObject->MasterDevice ? 0x100000000LL : 0x10000;

    Buffer = MmAllocateContiguousNodeMemory(Length,
                                            Lowest,
                                            Highest,
                                            Boundary,
                                            CacheType == MmCached ? PAGE_READWRITE : PAGE_READWRITE | PAGE_NOCACHE,
                                            MM_ANY_NODE_OK);
    if (Buffer)
        *LogicalAddress = MmGetPhysicalAddress(Buffer);

    return Buffer;
}

PVOID
NTAPI
HalAllocateCommonBuffer(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG Length,
    _Out_ PPHYSICAL_ADDRESS LogicalAddress,
    _In_ BOOLEAN CacheEnabled)
{
    UNREFERENCED_PARAMETER(CacheEnabled);

    return HalpAllocateBuffer(AdapterObject, 0, MAXULONGLONG, Length, MmCached, LogicalAddress);
}

VOID
NTAPI
HalFreeCommonBuffer(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG Length,
    _In_ PHYSICAL_ADDRESS LogicalAddress,
    _In_ PVOID VirtualAddress,
    _In_ BOOLEAN CacheEnabled)
{
    UNREFERENCED_PARAMETER(AdapterObject);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(LogicalAddress);
    UNREFERENCED_PARAMETER(CacheEnabled);

    MmFreeContiguousMemory(VirtualAddress);
}

BOOLEAN
NTAPI
HalFlushCommonBuffer(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG Length,
    _In_ PHYSICAL_ADDRESS LogicalAddress,
    _In_ PVOID VirtualAddress)
{
    UNREFERENCED_PARAMETER(AdapterObject);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(LogicalAddress);
    UNREFERENCED_PARAMETER(VirtualAddress);

    return TRUE;
}

static
PVOID
NTAPI
HalpAllocateCommonBufferEx(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_opt_ PPHYSICAL_ADDRESS MaximumAddress,
    _In_ ULONG Length,
    _Out_ PPHYSICAL_ADDRESS LogicalAddress,
    _In_ BOOLEAN CacheEnabled,
    _In_ NODE_REQUIREMENT PreferredNode)
{
    UNREFERENCED_PARAMETER(CacheEnabled);
    UNREFERENCED_PARAMETER(PreferredNode);

    return HalpAllocateBuffer((PADAPTER_OBJECT)DmaAdapter,
                              0,
                              MaximumAddress ? MaximumAddress->QuadPart : MAXULONGLONG,
                              Length,
                              MmCached,
                              LogicalAddress);
}

static
PVOID
NTAPI
HalpAllocateCommonBufferWithBounds(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_opt_ PPHYSICAL_ADDRESS MinimumAddress,
    _In_opt_ PPHYSICAL_ADDRESS MaximumAddress,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_opt_ MEMORY_CACHING_TYPE *CacheType,
    _In_ NODE_REQUIREMENT PreferredNode,
    _Out_ PPHYSICAL_ADDRESS LogicalAddress)
{
    MEMORY_CACHING_TYPE Type = CacheType ? *CacheType : MmCached;
    PVOID Buffer;

    /* TODO: the request for large pages is ignored */
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(PreferredNode);

    if (Type != MmCached && Type != MmNonCached)
        return NULL;

    Buffer = HalpAllocateBuffer((PADAPTER_OBJECT)DmaAdapter,
                                MinimumAddress ? MinimumAddress->QuadPart : 0,
                                MaximumAddress ? MaximumAddress->QuadPart : MAXULONGLONG,
                                Length,
                                Type,
                                LogicalAddress);
    if (Buffer)
        RtlZeroMemory(Buffer, Length);

    return Buffer;
}

static
NTSTATUS
NTAPI
HalpAllocateDomainCommonBuffer(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ HANDLE DomainHandle,
    _In_opt_ PPHYSICAL_ADDRESS MaximumAddress,
    _In_ ULONG Length,
    _In_ ULONG Flags,
    _In_opt_ MEMORY_CACHING_TYPE *CacheType,
    _In_ NODE_REQUIREMENT PreferredNode,
    _Out_ PPHYSICAL_ADDRESS LogicalAddress,
    _Out_ PVOID *VirtualAddress)
{
    UNREFERENCED_PARAMETER(DomainHandle);

    if (CacheType && *CacheType != MmCached && *CacheType != MmNonCached)
        return STATUS_INVALID_PARAMETER;

    *VirtualAddress = HalpAllocateCommonBufferWithBounds(DmaAdapter,
                                                         NULL,
                                                         MaximumAddress,
                                                         Length,
                                                         Flags,
                                                         CacheType,
                                                         PreferredNode,
                                                         LogicalAddress);
    return *VirtualAddress ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

static
VOID
NTAPI
HalpFreeCommonBufferVector(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDMA_COMMON_BUFFER_VECTOR Vector)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(DmaAdapter);

    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        KeBugCheckEx(DMA_COMMON_BUFFER_VECTOR_ERROR, 1, KeGetCurrentIrql(), 0, 0);

    if (Vector->Block)
    {
        MmFreeContiguousMemory(Vector->Block);
    }
    else
    {
        for (Index = 0; Index < Vector->NumberOfElements; Index++)
        {
            if (Vector->Elements[Index].VirtualAddress)
                MmFreeContiguousMemory(Vector->Elements[Index].VirtualAddress);
        }
    }

    ExFreePoolWithTag(Vector, TAG_DMA);
}

static
NTSTATUS
NTAPI
HalpAllocateCommonBufferVector(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PHYSICAL_ADDRESS LowAddress,
    _In_ PHYSICAL_ADDRESS HighAddress,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _In_ ULONG IdealNode,
    _In_ ULONG Flags,
    _In_ ULONG NumberOfElements,
    _In_ ULONGLONG SizeOfElements,
    _Out_ PDMA_COMMON_BUFFER_VECTOR *VectorOut)
{
    PADAPTER_OBJECT AdapterObject = (PADAPTER_OBJECT)DmaAdapter;
    ULONGLONG Low = LowAddress.QuadPart, High = HighAddress.QuadPart;
    PDMA_COMMON_BUFFER_VECTOR Vector;
    PCOMMON_BUFFER_ELEMENT Element;
    PHYSICAL_ADDRESS LogicalAddress;
    SIZE_T ElementSize;
    ULONG Index;

    UNREFERENCED_PARAMETER(IdealNode);

    *VectorOut = NULL;

    if (Flags || !NumberOfElements || !SizeOfElements || SizeOfElements > MAXULONG)
        return STATUS_INVALID_PARAMETER;
    if (Low >= min(High, AdapterObject->HighestAddress))
        return STATUS_INVALID_PARAMETER_2;

    Vector = ExAllocatePool2(POOL_FLAG_NON_PAGED,
                             FIELD_OFFSET(DMA_COMMON_BUFFER_VECTOR, Elements) +
                                 (SIZE_T)NumberOfElements * sizeof(COMMON_BUFFER_ELEMENT),
                             TAG_DMA);
    if (!Vector)
        return STATUS_INSUFFICIENT_RESOURCES;

    ElementSize = ROUND_TO_PAGES(SizeOfElements);
    Vector->NumberOfElements = NumberOfElements;
    Vector->Block = HalpAllocateBuffer(AdapterObject,
                                       Low,
                                       High,
                                       NumberOfElements * ElementSize,
                                       CacheType,
                                       &LogicalAddress);

    for (Index = 0; Index < NumberOfElements; Index++)
    {
        Element = &Vector->Elements[Index];
        if (Vector->Block)
        {
            Element->VirtualAddress = (PUCHAR)Vector->Block + Index * ElementSize;
            Element->LogicalAddress.QuadPart = LogicalAddress.QuadPart + Index * ElementSize;
        }
        else
        {
            Element->VirtualAddress = HalpAllocateBuffer(AdapterObject,
                                                         Low,
                                                         High,
                                                         ElementSize,
                                                         CacheType,
                                                         &Element->LogicalAddress);
            if (!Element->VirtualAddress)
            {
                HalpFreeCommonBufferVector(DmaAdapter, Vector);
                return STATUS_INSUFFICIENT_RESOURCES;
            }
        }

        RtlZeroMemory(Element->VirtualAddress, ElementSize);
    }

    *VectorOut = Vector;
    return STATUS_SUCCESS;
}

static
PCOMMON_BUFFER_ELEMENT
HalpGetVectorElement(
    _In_ PDMA_COMMON_BUFFER_VECTOR Vector,
    _In_ ULONG Index)
{
    if (Index >= Vector->NumberOfElements)
        KeBugCheckEx(DMA_COMMON_BUFFER_VECTOR_ERROR, 3, Vector->NumberOfElements, Index, 0);
    if (!Vector->Elements[Index].VirtualAddress)
        KeBugCheckEx(DMA_COMMON_BUFFER_VECTOR_ERROR, 4, Index, 0, 0);

    return &Vector->Elements[Index];
}

static
VOID
NTAPI
HalpGetCommonBufferFromVectorByIndex(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDMA_COMMON_BUFFER_VECTOR Vector,
    _In_ ULONG Index,
    _Out_ PVOID *VirtualAddressOut,
    _Out_ PPHYSICAL_ADDRESS LogicalAddressOut)
{
    PCOMMON_BUFFER_ELEMENT Element = HalpGetVectorElement(Vector, Index);

    UNREFERENCED_PARAMETER(DmaAdapter);

    *VirtualAddressOut = Element->VirtualAddress;
    *LogicalAddressOut = Element->LogicalAddress;
}

static
VOID
NTAPI
HalpFreeCommonBufferFromVector(
    _In_ PDMA_ADAPTER DmaAdapter,
    _In_ PDMA_COMMON_BUFFER_VECTOR Vector,
    _In_ ULONG Index)
{
    PCOMMON_BUFFER_ELEMENT Element = HalpGetVectorElement(Vector, Index);

    UNREFERENCED_PARAMETER(DmaAdapter);

    if (!Vector->Block)
        MmFreeContiguousMemory(Element->VirtualAddress);
    Element->VirtualAddress = NULL;
}

CODE_SEG("INIT")
VOID
HalpAddCommonBufferOperations(
    _Inout_ PDMA_OPERATIONS Operations)
{
    Operations->AllocateCommonBuffer = (PALLOCATE_COMMON_BUFFER)HalAllocateCommonBuffer;
    Operations->FreeCommonBuffer = (PFREE_COMMON_BUFFER)HalFreeCommonBuffer;
    Operations->AllocateCommonBufferEx = HalpAllocateCommonBufferEx;
    Operations->AllocateCommonBufferWithBounds = HalpAllocateCommonBufferWithBounds;
    Operations->AllocateDomainCommonBuffer = HalpAllocateDomainCommonBuffer;
    Operations->AllocateCommonBufferVector = HalpAllocateCommonBufferVector;
    Operations->GetCommonBufferFromVectorByIndex = HalpGetCommonBufferFromVectorByIndex;
    Operations->FreeCommonBufferFromVector = HalpFreeCommonBufferFromVector;
    Operations->FreeCommonBufferVector = HalpFreeCommonBufferVector;
}
