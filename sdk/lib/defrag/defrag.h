/*
 * PROJECT:     LiberNT Drive Optimization Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Analysis and defragmentation engine, independent of how the volume is reached
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DEFRAG_NO_CLUSTER ((ULONGLONG)-1)
#define DEFRAG_LARGE_FRAGMENT_BYTES (64ULL * 1024 * 1024)
#define DEFRAG_RECOMMENDED_PERCENT 10

#define DEFRAG_STREAM_DIRECTORY 0x1
#define DEFRAG_STREAM_UNMOVABLE 0x2

typedef struct _DEFRAG_EXTENT
{
    ULONGLONG Vcn;
    ULONGLONG Lcn;
    ULONGLONG Count;
} DEFRAG_EXTENT, *PDEFRAG_EXTENT;

typedef struct _DEFRAG_GEOMETRY
{
    ULONGLONG TotalClusters;
    ULONG BytesPerCluster;
    BOOL HasMft;
    ULONGLONG MftBytes;
    ULONGLONG MftRecords;
    ULONG MftUsage;
    ULONG MftFragments;
} DEFRAG_GEOMETRY, *PDEFRAG_GEOMETRY;

typedef struct _DEFRAG_STATISTICS
{
    DEFRAG_GEOMETRY Geometry;
    ULONGLONG UsedClusters;
    ULONGLONG FreeClusters;
    ULONGLONG FreeExtents;
    ULONGLONG LargestFree;
    ULONGLONG Streams;
    ULONGLONG Extents;
    ULONGLONG Movable;
    ULONGLONG Unmovable;
    ULONGLONG FragmentedFiles;
    ULONGLONG FileFragments;
    ULONGLONG Directories;
    ULONGLONG FragmentedDirectories;
    ULONGLONG DirectoryFragments;
    ULONGLONG FragmentedClusters;
    ULONG FragmentedPercent;
} DEFRAG_STATISTICS, *PDEFRAG_STATISTICS;

typedef enum _DEFRAG_PHASE
{
    DefragPhaseAnalysis,
    DefragPhaseDefragment,
    DefragPhaseConsolidate
} DEFRAG_PHASE;

typedef BOOL (*PDEFRAG_STREAM_CALLBACK)(_In_ PVOID Context, _In_ PCWSTR Path, _In_ ULONG Flags);

/* Extents and bitmaps are handed over in memory from malloc. Move and GetExtents take a stream returned by Open. */
typedef struct _DEFRAG_BACKEND
{
    PVOID Context;
    DWORD (*QueryGeometry)(_In_ PVOID Context, _Out_ PDEFRAG_GEOMETRY Geometry);
    DWORD (*ReadBitmap)(_In_ PVOID Context, _Outptr_ PUCHAR *Bitmap, _Out_ PULONGLONG Clusters);
    DWORD (*Enumerate)(_In_ PVOID Context, _In_ PDEFRAG_STREAM_CALLBACK Callback, _In_ PVOID CallbackContext);
    DWORD (*Open)(_In_ PVOID Context, _In_ PCWSTR Path, _Outptr_ PVOID *Stream);
    DWORD (*GetExtents)(_In_ PVOID Context, _In_ PVOID Stream, _Outptr_result_maybenull_ PDEFRAG_EXTENT *Extents,
                        _Out_ PULONG Count);
    DWORD (*Move)(_In_ PVOID Context, _In_ PVOID Stream, _In_ ULONGLONG Vcn, _In_ ULONGLONG Lcn, _In_ ULONG Count);
    VOID (*Close)(_In_ PVOID Context, _In_ PVOID Stream);
    BOOL (*Progress)(_In_ PVOID Context, _In_ DEFRAG_PHASE Phase, _In_ ULONG Percent);
} DEFRAG_BACKEND;

DWORD DefragAnalyze(_In_ const DEFRAG_BACKEND *Backend, _Out_ PDEFRAG_STATISTICS Statistics);
DWORD DefragDefragment(_In_ const DEFRAG_BACKEND *Backend);
DWORD DefragConsolidate(_In_ const DEFRAG_BACKEND *Backend);

#ifdef __cplusplus
}
#endif
