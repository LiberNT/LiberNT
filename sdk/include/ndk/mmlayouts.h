/*
 * PROJECT:     LiberNT Native Development Kit
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Preserve existing complete MM records for architecture profiles with layout declarations
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <mmtypes.h>
#define NDK_MM_HAS_KERNEL_LAYOUTS 1

#ifndef NTOS_MODE_USER
struct _SEGMENT
{
    struct _CONTROL_AREA *ControlArea;
    ULONG TotalNumberOfPtes;
    ULONG NonExtendedPtes;
    ULONG Spare0;
    ULONGLONG SizeOfSegment;
    MMPTE SegmentPteTemplate;
    ULONG NumberOfCommittedPages;
    PMMEXTEND_INFO ExtendInfo;
    SEGMENT_FLAGS SegmentFlags;
    PVOID BasedAddress;
    union
    {
        SIZE_T ImageCommitment;
        PEPROCESS CreatingProcess;
    } u1;
    union
    {
        PSECTION_IMAGE_INFORMATION ImageInformation;
        PVOID FirstMappedVa;
    } u2;
    PMMPTE PrototypePte;
    MMPTE ThePtes[1];
};

struct _MAPPED_FILE_SEGMENT
{
    struct _CONTROL_AREA *ControlArea;
    ULONG TotalNumberOfPtes;
    ULONG NonExtendedPtes;
    ULONG Spare0;
    UINT64 SizeOfSegment;
    MMPTE SegmentPteTemplate;
    SIZE_T NumberOfCommittedPages;
    PMMEXTEND_INFO ExtendInfo;
    SEGMENT_FLAGS SegmentFlags;
    PVOID BasedAddress;
    struct _MSUBSECTION *LastSubsectionHint;
};

struct _MMWSLENTRY
{
    ULONG_PTR Valid:1;
    ULONG_PTR LockedInWs:1;
    ULONG_PTR LockedInMemory:1;
    ULONG_PTR Protection:5;
    ULONG_PTR Hashed:1;
    ULONG_PTR Direct:1;
    ULONG_PTR Age:2;
    ULONG_PTR VirtualPageNumber: MM_PAGE_FRAME_NUMBER_SIZE;
};

struct _MMWSLE_FREE_ENTRY
{
    ULONG MustBeZero:1;
#ifdef _WIN64
    ULONG PreviousFree: 31;
    LONG NextFree;
#define MMWSLE_PREVIOUS_FREE_MASK 0x7FFFFFFF
#else
    ULONG PreviousFree: 11;
#define MMWSLE_PREVIOUS_FREE_MASK 0x7FF
#define MMWSLE_PREVIOUS_FREE_JUMP 0x800
    LONG NextFree: 20;
#endif
};

struct _MMWSLE
{
    union
    {
        PVOID VirtualAddress;
        ULONG_PTR Long;
        MMWSLENTRY e1;
        MMWSLE_FREE_ENTRY Free;
    } u1;
};

struct _MMWSLE_HASH
{
    PVOID Key;
    ULONG Index;
};

struct _MMWSL
{
    ULONG FirstFree;
    ULONG FirstDynamic;
    ULONG LastEntry;
    ULONG NextSlot;
    PMMWSLE Wsle;
    ULONG LastInitializedWsle;
    ULONG NonDirectCount;
    PMMWSLE_HASH HashTable;
    ULONG HashTableSize;
    ULONG NumberOfCommittedPageTables;
    PVOID HashTableStart;
    PVOID HighestPermittedHashAddress;
    ULONG NumberOfImageWaiters;
    ULONG VadBitMapHint;
#ifndef _M_AMD64
    USHORT UsedPageTableEntries[768];
    ULONG CommittedPageTables[24];
#else
    VOID* HighestUserAddress;
    ULONG MaximumUserPageTablePages;
    ULONG MaximumUserPageDirectoryPages;
    ULONG* CommittedPageTables;
    ULONG NumberOfCommittedPageDirectories;
    ULONG* CommittedPageDirectories;
    ULONG NumberOfCommittedPageDirectoryParents;
    ULONGLONG CommittedPageDirectoryParents[1];
#endif
};
#endif
