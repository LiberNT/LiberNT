/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network allocation test bindings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <lwip/pbuf.h>

typedef void *PVOID;
typedef unsigned char UCHAR;
typedef size_t SIZE_T;

#define C_ASSERT(c) _Static_assert(c, #c)
#define ASSERT(c) assert(c)
#define MAXULONG_PTR UINTPTR_MAX
#define MEMORY_ALLOCATION_ALIGNMENT _Alignof(max_align_t)
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() DISPATCH_LEVEL
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define ExAllocatePoolWithTag(pool,bytes,tag) GetBlock(bytes)
#define ExFreePoolWithTag(p,tag) PutBlock(p)
void LibIPPoolInit(void);
void LibIPPoolShutdown(void);
typedef struct { size_t Size; PVOID Cached; } NPAGED_LOOKASIDE_LIST;
#define ExInitializeNPagedLookasideList(l,a,f,flags,n,t,d) ((l)->Size = (n))
#define ExDeleteNPagedLookasideList(l) do { if ((l)->Cached) PutBlock((l)->Cached); (l)->Cached = NULL; } while (0)
PVOID ExAllocateFromNPagedLookasideList(NPAGED_LOOKASIDE_LIST *List);
void ExFreeToNPagedLookasideList(NPAGED_LOOKASIDE_LIST *List, PVOID Entry);
PVOID GetBlock(size_t Size);
void PutBlock(PVOID Data);
#define malloc NetAllocate
#define free NetFree
#define realloc NetResize
#define calloc NetAllocateZero
void *NetAllocate(size_t Size);
void *NetAllocateZero(size_t Count, size_t Size);
void *NetResize(void *Data, size_t Size);
void NetFree(void *Data);
