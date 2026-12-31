/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The memory manager under the Linux memory tests, with the types of neither
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#define LX_WORLD_API __attribute__((visibility("default")))
#define LX_WORLD_USER_LIMIT 0x100000000ULL

/* Protections and allocation types are those of the Win32 API, statuses are NTSTATUS values */
typedef struct _LX_WORLD_REGION
{
    uint64_t Base, Size, AllocationBase;
    uint32_t State, Protect, AllocationProtect, Type;
} LX_WORLD_REGION;

typedef enum _LX_WORLD_COUNTER
{
    LxWorldCommittedPages,
    LxWorldPageTablePages,
    LxWorldCopyOnWriteFaults,
    LxWorldRegions
} LX_WORLD_COUNTER;

LX_WORLD_API void LxWorldCreate(uint32_t Frames, int64_t CommitLimit);
LX_WORLD_API int LxWorldClose(uint32_t Frames);

LX_WORLD_API void *LxWorldSpaceCreate(void);
LX_WORLD_API void LxWorldSpaceDestroy(void *Space);
LX_WORLD_API void LxWorldAttach(void *Space);
LX_WORLD_API int LxWorldClone(void *Parent, void *Child);
LX_WORLD_API uint64_t LxWorldCount(void *Space, LX_WORLD_COUNTER Counter);

LX_WORLD_API int LxWorldRead(uint64_t Address, void *Buffer, size_t Length);
LX_WORLD_API int LxWorldWrite(uint64_t Address, const void *Buffer, size_t Length);
LX_WORLD_API uint64_t LxWorldFrame(void *Space, uint64_t Address);

LX_WORLD_API int LxWorldAllocate(void *Space, uint64_t *Base, uint64_t *Size, uint32_t Type, uint32_t Protect,
                                 uint64_t Lowest, uint64_t Highest);
LX_WORLD_API int LxWorldFree(void *Space, uint64_t *Base, uint64_t *Size, uint32_t Type);
LX_WORLD_API int LxWorldProtect(void *Space, uint64_t *Base, uint64_t *Size, uint32_t Protect, uint32_t *Old);
LX_WORLD_API int LxWorldQuery(void *Space, uint64_t Address, LX_WORLD_REGION *Region);
LX_WORLD_API int LxWorldValid(void *Space, uint64_t Address);

LX_WORLD_API int LxWorldLock(void *Space, uint64_t Start, uint64_t End, uint64_t Limit);
LX_WORLD_API int LxWorldUnlock(void *Space, uint64_t Start, uint64_t End);
LX_WORLD_API uint64_t LxWorldLocked(void *Space, uint64_t Start, uint64_t End);
LX_WORLD_API void LxWorldTrim(void *Space);

LX_WORLD_API void *LxWorldFileCreate(uint64_t Size, uint8_t **Data);
LX_WORLD_API void LxWorldFileDestroy(void *File);
LX_WORLD_API int LxWorldSegmentCreate(void *File, uint64_t Size, void **Segment);
LX_WORLD_API void LxWorldSegmentReference(void *Segment);
LX_WORLD_API void LxWorldSegmentDereference(void *Segment);
LX_WORLD_API int LxWorldMap(void *Space, void *Segment, uint64_t *Base, uint64_t Offset, uint64_t *Size, uint32_t Type,
                            uint32_t Protect, uint32_t MaximumProtect, int Inherit);
LX_WORLD_API int LxWorldUnmap(void *Space, uint64_t Base);
