/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Allocation tracking helpers for RPC memory ownership tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#pragma once

#define RPC_ALLOC_TRACK_MAX 512

typedef struct _RPC_ALLOC_TRACK
{
    PVOID Ptr;
    SIZE_T Size;
    DWORD ThreadId;
    ULONG Sequence;
    BOOL Freed;
} RPC_ALLOC_TRACK;

VOID RpcTestAllocFailNext(DWORD ThreadId);
VOID RpcTestAllocFailClear(VOID);
VOID RpcTestAllocTrackReset(VOID);
VOID RpcTestAllocTrackFinish(VOID);
VOID RpcTestAllocTrackAllocation(PVOID Ptr, SIZE_T Size);
VOID RpcTestAllocTrackRelease(PVOID Ptr);
ULONG RpcTestAllocTrackCountForThread(DWORD ThreadId);
BOOL RpcTestAllocTrackGetForThread(DWORD ThreadId, ULONG Ordinal, RPC_ALLOC_TRACK *Track);
VOID RpcTestAllocTrackFreeForThread(DWORD ThreadId);
