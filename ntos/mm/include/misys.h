/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/include/misys.h
 * PURPOSE:     System virtual memory structures and interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <mm/include/mm.h>

#define MI_SYSPTE_CLASSES         7
#define MI_SYSPTE_CLASS_MAX_PAGES (1u << (MI_SYSPTE_CLASSES - 1))
#define MI_SYSPTE_CACHE_DEPTH     16
#define MI_SYSPTE_CPU_CACHES      64
#define MI_SYSPTE_SPARE_TABLES    32
#define MI_SYSPTE_CHUNKS          64

#define MI_KSTACK_CACHE_DEPTH     4

/* Reserve virtual capacity independently of RAM. Populate tables on demand,
 * apart from the initial paths needed to share kernel mappings across roots.
 * There is no arena-sized bitmap or full-arena table allocation.
 * This is an NVS layout choice, not a Windows implementation constant. */
#define MI_SYSPTE_64BIT_PAGES     (1ULL << (40 - PAGE_SHIFT))
#define MI_SYSTEM_IMAGE_BYTES     (1ULL << 35)
#define MI_SYSPTE_32BIT_INITIAL_BYTES (64ULL * 1024 * 1024)
#define MI_SYSPTE_32BIT_GROW_BYTES    (16ULL * 1024 * 1024)

typedef enum _MI_CACHE_TYPE
{
    MiCacheNone = 0,
    MiCacheFull,
    MiCacheWriteCombined
} MI_CACHE_TYPE;

typedef struct MI_CACHE_ALIGNED _MI_SYSPTE_CPU_CACHE
{
    MI_SPINLOCK Lock;
    ULONG Depth[MI_SYSPTE_CLASSES];
    ULONG64 Entry[MI_SYSPTE_CLASSES][MI_SYSPTE_CACHE_DEPTH];
    ULONG RetiredDepth[MI_SYSPTE_CLASSES];
    ULONG64 Retired[MI_SYSPTE_CLASSES][MI_SYSPTE_CACHE_DEPTH];
    ULONG StackDepth;
    ULONG64 Stack[MI_KSTACK_CACHE_DEPTH];
    ULONG64 Reservations;
    ULONG64 CacheHits;
} MI_SYSPTE_CPU_CACHE, *PMI_SYSPTE_CPU_CACHE;

typedef struct _MI_SYSPTE_CHUNK
{
    PMI_VAD Vad;
    ULONG64 Base;
    ULONG64 PageCount;
    MI_VAD_ROOT Allocations;
} MI_SYSPTE_CHUNK, *PMI_SYSPTE_CHUNK;

typedef struct _MI_SYSTEM_PTES
{
    PMI_SYSTEM System;
    ULONG64 PageCount;
    ULONG64 PageLimit;
    ULONG64 GrowPages;
    MI_SPINLOCK Lock;
    MI_MUTEX GrowLock;
    ULONG ChunkCount;
    MI_SYSPTE_CHUNK Chunk[MI_SYSPTE_CHUNKS];
    MI_SPINLOCK PopulateLock;
    ULONG SpareTableCount;
    ULONG SpareTable[MI_SYSPTE_SPARE_TABLES];
    volatile LONG64 FreePages;
    ULONG CacheCount;
    ULONG DefaultStackPages;
    MI_SYSPTE_CPU_CACHE Cache[MI_SYSPTE_CPU_CACHES];
} MI_SYSTEM_PTES, *PMI_SYSTEM_PTES;

typedef struct _MI_SYSTEM_IMAGES
{
    ULONG64 StartingVpn;
    ULONG64 EndingVpn;
    PMI_VAD Vad;
    MI_SPINLOCK Lock;
    MI_VAD_ROOT Allocations;
} MI_SYSTEM_IMAGES, *PMI_SYSTEM_IMAGES;

typedef struct _MI_MDL
{
    PMI_ADDRESS_SPACE Space;
    ULONG64 StartVa;
    ULONG ByteOffset;
    ULONG ByteCount;
    ULONG PageCount;
    BOOLEAN Locked;
    BOOLEAN WriteAccess;
    ULONG64 MappedSystemVa;
    MI_FRAME_NUMBER Frames[1];
} MI_MDL, *PMI_MDL;

NTSTATUS MiSystemRegionCreate(_Inout_ PMI_SYSTEM System, _In_ ULONG64 PageCount, _In_ BOOLEAN PinTables,
                              _Out_ PMI_VAD *Vad, _Out_ PULONG64 Base);
VOID MiSystemRegionDelete(_Inout_ PMI_SYSTEM System, _Inout_ PMI_VAD Vad, _In_ BOOLEAN PinnedTables);
NTSTATUS MiSystemMapFrames(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress,
                           _In_ const MI_FRAME_NUMBER *Frames,
                           _In_ ULONG Count, _In_ ULONG Protection, _In_ ULONG LeafFlags, _In_ BOOLEAN OwnFrames);
VOID MiSystemUnmap(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG Count,
                   _In_ BOOLEAN FreeFrames);
VOID MiSystemUnmapLocal(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG Count);
NTSTATUS MiSystemCommitPages(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG Count,
                             _In_ ULONG Protection);
VOID MiSystemDecommitPages(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG Count);

NTSTATUS MiSystemCommitPinned(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG Count,
                              _In_ ULONG Protection);
VOID MiSystemDecommitPinned(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG Count);
NTSTATUS MiSystemProtect(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG Count,
                         _In_ ULONG Protection);

NTSTATUS MiSystemPtesInitialize(_Inout_ PMI_SYSTEM System, _In_ ULONG64 PageCount, _In_ ULONG CpuCount);
VOID MiSystemPtesAllowGrowth(_Inout_ PMI_SYSTEM System, _In_ ULONG64 PageLimit, _In_ ULONG64 GrowPages);
BOOLEAN MiSystemPtesContain(_In_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG64 PageCount);
VOID MiSystemPtesUninitialize(_Inout_ PMI_SYSTEM System);
ULONG MiSystemPtesRefillTables(_Inout_ PMI_SYSTEM System);
ULONG64 MiReserveSystemPtes(_Inout_ PMI_SYSTEM System, _In_ ULONG PageCount);
NTSTATUS MiReserveSystemPtesEx(_Inout_ PMI_SYSTEM System, _In_ ULONG PageCount, _Out_ PULONG64 Base);
ULONG64 MiSystemPteCacheHits(_In_ PMI_SYSTEM System);
VOID MiReleaseSystemPtes(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG PageCount);
VOID MiRetireSystemPtes(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG PageCount);

NTSTATUS MiSystemImagesInitialize(_Inout_ PMI_SYSTEM System, _In_ ULONG64 PageCount);
VOID MiSystemImagesUninitialize(_Inout_ PMI_SYSTEM System);
NTSTATUS MiReserveSystemImage(_Inout_ PMI_SYSTEM System, _In_ ULONG PageCount, _Out_ PULONG64 Base);
VOID MiReleaseSystemImage(_Inout_ PMI_SYSTEM System, _In_ ULONG64 Base, _In_ ULONG PageCount);
BOOLEAN MiSystemImagesContain(_In_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG64 PageCount);

NTSTATUS MiCreateKernelStack(_Inout_ PMI_SYSTEM System, _In_ ULONG ReservePages, _In_ ULONG CommitPages,
                             _Out_ PULONG64 StackTop);
VOID MiDeleteKernelStack(_Inout_ PMI_SYSTEM System, _In_ ULONG64 StackTop, _In_ ULONG ReservePages);
NTSTATUS MiGrowKernelStack(_Inout_ PMI_SYSTEM System, _In_ ULONG64 StackTop, _In_ ULONG ReservePages,
                           _In_ ULONG64 NewLimit);

NTSTATUS MiMapIoSpace(_Inout_ PMI_SYSTEM System, _In_ ULONG64 PhysicalAddress, _In_ ULONG64 Bytes,
                      _In_ MI_CACHE_TYPE CacheType, _In_ ULONG Protection, _Out_ PULONG64 VirtualAddress);
VOID MiUnmapIoSpace(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress, _In_ ULONG64 Bytes);

NTSTATUS MiAllocateContiguousMemory(_Inout_ PMI_SYSTEM System, _In_ ULONG64 Bytes, _In_ ULONG64 LowestAddress,
                                    _In_ ULONG64 HighestAddress, _In_ ULONG64 BoundaryBytes,
                                    _In_ MI_CACHE_TYPE CacheType, _In_ ULONG Protection,
                                    _Out_ PULONG64 VirtualAddress);
NTSTATUS MiAllocateNonCachedMemory(_Inout_ PMI_SYSTEM System, _In_ ULONG64 Bytes, _Out_ PULONG64 VirtualAddress);
VOID MiFreeContiguousMemory(_Inout_ PMI_SYSTEM System, _In_ ULONG64 VirtualAddress);

NTSTATUS MiLockPages(_Inout_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 StartVa, _In_ ULONG PageCount,
                     _In_ BOOLEAN UserMode, _In_ BOOLEAN WriteAccess, _Out_ PMI_FRAME_NUMBER Frames);
NTSTATUS MiLockSelectedPages(_Inout_ PMI_ADDRESS_SPACE Space, _In_ const ULONG64 *Addresses,
                             _In_ ULONG PageCount, _In_ BOOLEAN UserMode, _In_ BOOLEAN WriteAccess,
                             _Out_ PMI_FRAME_NUMBER Frames);
VOID MiUnlockFrames(_Inout_ PMI_SYSTEM System, _In_ const MI_FRAME_NUMBER *Frames, _In_ ULONG PageCount,
                    _In_ BOOLEAN WriteAccess);
NTSTATUS MiMapFrames(_Inout_ PMI_SYSTEM System, _In_ const MI_FRAME_NUMBER *Frames, _In_ ULONG PageCount,
                     _In_ MI_CACHE_TYPE CacheType, _In_ ULONG Protection, _Out_ PULONG64 Base);
VOID MiUnmapFrames(_Inout_ PMI_SYSTEM System, _In_ ULONG64 Base, _In_ ULONG PageCount);
PMI_MDL MiMdlAllocate(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress, _In_ ULONG ByteCount);
VOID MiMdlFree(_Inout_ PMI_MDL Mdl);
NTSTATUS MiProbeAndLockPages(_Inout_ PMI_MDL Mdl, _In_ BOOLEAN UserMode, _In_ BOOLEAN WriteAccess);
NTSTATUS MiProbeAndLockPagesForCopy(_Inout_ PMI_MDL Mdl, _In_ BOOLEAN UserMode, _In_ BOOLEAN WriteAccess);
NTSTATUS MiMapPagesForCopy(_Inout_ PMI_MDL Mdl, _In_ BOOLEAN UserMode, _In_ BOOLEAN WriteAccess);
VOID MiUnlockPages(_Inout_ PMI_MDL Mdl);
NTSTATUS MiBuildMdlForSystemRange(_Inout_ PMI_MDL Mdl);
NTSTATUS MiMapLockedPages(_Inout_ PMI_MDL Mdl, _In_ MI_CACHE_TYPE CacheType, _Out_ PULONG64 SystemVa);
VOID MiUnmapLockedPages(_Inout_ PMI_MDL Mdl);
VOID MiUnmapLockedPagesLocal(_Inout_ PMI_MDL Mdl);
ULONG64 MiGetPhysicalAddress(_In_ PMI_ADDRESS_SPACE Space, _In_ ULONG64 VirtualAddress);
