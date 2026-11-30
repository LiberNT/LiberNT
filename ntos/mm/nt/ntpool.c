/*
 * PROJECT:     ReactOS NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntpool.c
 * PURPOSE:     NT pool allocator integration
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>

PVOID MmNonPagedPoolStart;
PVOID MmNonPagedPoolExpansionStart;
PVOID MmNonPagedPoolEnd;
PVOID MmPagedPoolStart;
PVOID MmPagedPoolEnd;
SIZE_T MmSizeOfNonPagedPoolInBytes;
SIZE_T MmMaximumNonPagedPoolInBytes;
SIZE_T MmSizeOfPagedPoolInBytes;
SIZE_T MmPagedPoolCommit;
PFN_NUMBER MmAllocatedNonPagedPool;
ULONG MmConsumedPoolPercentage;
ULONG MmProtectFreedNonPagedPool;
ULONG MmSpecialPoolTag;
MM_PAGED_POOL_INFO MmPagedPoolInfo;

#define MI_SPECIAL_POOL_SLOTS 128
#define MI_SPECIAL_POOL_STRIDE (2 * PAGE_SIZE)
#define MI_SPECIAL_POOL_FILL 0xD3

typedef enum
{
    MiSpecialUnused,
    MiSpecialBusy,
    MiSpecialLive,
    MiSpecialRetired
} MI_SPECIAL_STATE;

typedef struct
{
    volatile LONG State;
    PVOID Address;
    SIZE_T Size;
    ULONG Tag;
    PVOID AllocationSite;
} MI_SPECIAL_SLOT;

static ULONG_PTR MiSpecialBase;
static volatile LONG MiSpecialCursor;
static volatile LONG MiSpecialAllocations;
static volatile LONG MiSpecialFallbacks;
static MI_SPECIAL_SLOT MiSpecialSlots[MI_SPECIAL_POOL_SLOTS];

VOID
MiInitializeSpecialPool(
    _In_opt_ PCSTR Options)
{
    static const CHAR Option[] = "SPECIALPOOL=";
    ULONG Tag = 0;
    ULONG Index;

    if (Options == NULL)
        return;
    while (*Options)
    {
        if (!_strnicmp(Options, Option, sizeof(Option) - 1))
            break;
        while (*Options && *Options != ' ' && *Options != '\t')
            Options++;
        while (*Options == ' ' || *Options == '\t')
            Options++;
    }
    if (!*Options)
        return;
    Options += sizeof(Option) - 1;
    for (Index = 0; Index < 4; Index++)
    {
        UCHAR Byte = (UCHAR)Options[Index];
        if (Byte <= ' ' || Byte > '~')
            return;
        Tag |= (ULONG)Byte << (Index * 8);
    }
    if (Options[4] && Options[4] != ' ' && Options[4] != '\t')
        return;

    MiSpecialBase = (ULONG_PTR)MiReserveSystemPtes(&MiSystem, 2 * MI_SPECIAL_POOL_SLOTS);
    if (MiSpecialBase)
        MmSpecialPoolTag = Tag;
}

static MI_SPECIAL_SLOT *
MiSpecialSlot(_In_ PVOID Address)
{
    ULONG_PTR Offset = (ULONG_PTR)Address - MiSpecialBase;

    if (!MiSpecialBase || Offset >= MI_SPECIAL_POOL_SLOTS * MI_SPECIAL_POOL_STRIDE)
        return NULL;

    return &MiSpecialSlots[Offset / MI_SPECIAL_POOL_STRIDE];
}

BOOLEAN
NTAPI
MmUseSpecialPool(
    _In_ SIZE_T NumberOfBytes,
    _In_ ULONG Tag)
{
    return MmSpecialPoolTag != 0 && (Tag & ~PROTECTED_POOL) == MmSpecialPoolTag &&
           NumberOfBytes != 0 && NumberOfBytes < PAGE_SIZE;
}

BOOLEAN
NTAPI
MmIsSpecialPoolAddress(_In_ PVOID P)
{
    return MiSpecialSlot(P) != NULL;
}

BOOLEAN
NTAPI
MmIsSpecialPoolAddressFree(_In_ PVOID P)
{
    MI_SPECIAL_SLOT *Slot = MiSpecialSlot(P);

    return Slot != NULL && InterlockedCompareExchange(&Slot->State, 0, 0) == MiSpecialRetired;
}

SIZE_T
MmQuerySpecialPoolSize(_In_ PVOID P)
{
    MI_SPECIAL_SLOT *Slot = MiSpecialSlot(P);

    if (Slot != NULL && InterlockedCompareExchange(&Slot->State, 0, 0) == MiSpecialLive &&
        Slot->Address == P)
        return Slot->Size;
    return 0;
}

PVOID
NTAPI
MmAllocateSpecialPool(
    _In_ SIZE_T NumberOfBytes,
    _In_ ULONG Tag,
    _In_ POOL_TYPE PoolType,
    _In_ ULONG SpecialType,
    _In_ PVOID AllocationSite)
{
    ULONG Start, Attempt;

    if (!MmUseSpecialPool(NumberOfBytes, Tag) ||
        (PoolType & ~POOL_ZERO_ALLOCATION) != NonPagedPoolNx || SpecialType != 2)
        return NULL;

    Start = (ULONG)InterlockedIncrement(&MiSpecialCursor);
    for (Attempt = 0; Attempt < MI_SPECIAL_POOL_SLOTS; Attempt++)
    {
        ULONG Index = (Start + Attempt) % MI_SPECIAL_POOL_SLOTS;
        MI_SPECIAL_SLOT *Slot = &MiSpecialSlots[Index];
        ULONG_PTR Base = MiSpecialBase + Index * MI_SPECIAL_POOL_STRIDE;
        LONG State = InterlockedCompareExchange(&Slot->State, 0, 0);
        SIZE_T Rounded;

        if ((State != MiSpecialUnused && State != MiSpecialRetired) ||
            InterlockedCompareExchange(&Slot->State, MiSpecialBusy, State) != State)
            continue;

        if (!NT_SUCCESS(MiSystemCommitPinned(&MiSystem, Base, 1, MI_PROT_READWRITE)))
        {
            InterlockedExchange(&Slot->State, State);
            InterlockedIncrement(&MiSpecialFallbacks);
            return NULL;
        }

        Rounded = ALIGN_UP_BY(NumberOfBytes, MEMORY_ALLOCATION_ALIGNMENT);
        Slot->Address = (PVOID)(Base + PAGE_SIZE - Rounded);
        Slot->Size = NumberOfBytes;
        Slot->Tag = Tag;
        Slot->AllocationSite = AllocationSite;
        RtlFillMemory((PVOID)Base, PAGE_SIZE, MI_SPECIAL_POOL_FILL);
        InterlockedExchange(&Slot->State, MiSpecialLive);
        InterlockedIncrement(&MiSpecialAllocations);
        return Slot->Address;
    }
    InterlockedIncrement(&MiSpecialFallbacks);
    return NULL;
}

VOID
NTAPI
MmFreeSpecialPool(_In_ PVOID P)
{
    MI_SPECIAL_SLOT *Slot = MiSpecialSlot(P);
    PUCHAR Base = PAGE_ALIGN(P);
    PUCHAR End = Base + PAGE_SIZE;
    PUCHAR Byte;
    ULONG Frame;

    if (Slot == NULL || InterlockedCompareExchange(&Slot->State, MiSpecialBusy, MiSpecialLive) != MiSpecialLive ||
        Slot->Address != P)
        KeBugCheckEx(BAD_POOL_CALLER, 0x07, (ULONG_PTR)P, 0, 0);

    for (Byte = Base; Byte < (PUCHAR)P; Byte++)
        if (*Byte != MI_SPECIAL_POOL_FILL)
            break;
    if (Byte == (PUCHAR)P)
        for (Byte += Slot->Size; Byte < End && *Byte == MI_SPECIAL_POOL_FILL; Byte++)
            continue;
    if (Byte != End)
        KeBugCheckEx(BAD_POOL_HEADER, (ULONG_PTR)P, (ULONG_PTR)Byte, Slot->Tag, (ULONG_PTR)Slot->AllocationSite);

    /* Retire the mapping on every CPU before its frame can be reused. */
    Frame = (ULONG)(MiGetPhysicalAddress(&MiSystem.SystemSpace, (ULONG_PTR)Base) >> PAGE_SHIFT);
    MiSystemUnmap(&MiSystem, (ULONG_PTR)Base, 1, FALSE);
    MiPfnShareDecrement(&MiSystem.Pfn, Frame, TRUE);
    MiReturnCommit(&MiSystem.SystemSpace, 1);
    MI_ATOMIC_ADD64(&MiSystem.SystemSpace.ResidentPages, -1);
    InterlockedExchange(&Slot->State, MiSpecialRetired);
}

BOOLEAN
NTAPI
MmRaisePoolQuota(
    _In_ POOL_TYPE PoolType,
    _In_ SIZE_T CurrentMaxQuota,
    _Out_ PSIZE_T NewMaxQuota)
{
    SIZE_T Limit = ((PoolType & 1) == PagedPool) ? MmSizeOfPagedPoolInBytes
                                                                   : MmMaximumNonPagedPoolInBytes;

    if (CurrentMaxQuota + 64 * _1KB > Limit / 2)
        return FALSE;

    *NewMaxQuota = CurrentMaxQuota + 64 * _1KB;
    return TRUE;
}

VOID
NTAPI
MmReturnPoolQuota(
    _In_ POOL_TYPE PoolType,
    _In_ SIZE_T QuotaToReturn)
{
    UNREFERENCED_PARAMETER(PoolType);
    UNREFERENCED_PARAMETER(QuotaToReturn);
}
