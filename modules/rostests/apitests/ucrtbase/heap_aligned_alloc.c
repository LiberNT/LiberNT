/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test aligned heap allocation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "heap_test.h"

typedef struct { size_t Size; size_t Alignment; int NonNull; int Error; unsigned Handler; size_t AlignmentMod; size_t MSize; } HEAP_ALIGNED_MALLOC_ROW;
typedef struct { size_t Alignment; int NonNull; int Error; unsigned Handler; } HEAP_ALIGNED_INVALID_ROW;
typedef struct { size_t Size; size_t Alignment; size_t Offset; int NonNull; int Error; unsigned Handler; size_t AlignmentMod; size_t OffsetMod; } HEAP_ALIGNED_OFFSET_ROW;

static const HEAP_ALIGNED_MALLOC_ROW AlignedMallocRows[] =
{
    { 0, 1, 1, 7, 0, 0, 0 },
    { 1, 1, 1, 7, 0, 0, 1 },
    { 17, 1, 1, 7, 0, 0, 17 },
    { 100, 1, 1, 7, 0, 0, 100 },
    { 0, 2, 1, 7, 0, 0, 0 },
    { 1, 2, 1, 7, 0, 0, 1 },
    { 17, 2, 1, 7, 0, 0, 17 },
    { 100, 2, 1, 7, 0, 0, 100 },
    { 0, 4, 1, 7, 0, 0, 0 },
    { 1, 4, 1, 7, 0, 0, 1 },
    { 17, 4, 1, 7, 0, 0, 17 },
    { 100, 4, 1, 7, 0, 0, 100 },
    { 0, 8, 1, 7, 0, 0, 0 },
    { 1, 8, 1, 7, 0, 0, 1 },
    { 17, 8, 1, 7, 0, 0, 17 },
    { 100, 8, 1, 7, 0, 0, 100 },
    { 0, 16, 1, 7, 0, 0, 0 },
    { 1, 16, 1, 7, 0, 0, 1 },
    { 17, 16, 1, 7, 0, 0, 17 },
    { 100, 16, 1, 7, 0, 0, 100 },
    { 0, 32, 1, 7, 0, 0, 0 },
    { 1, 32, 1, 7, 0, 0, 1 },
    { 17, 32, 1, 7, 0, 0, 17 },
    { 100, 32, 1, 7, 0, 0, 100 },
    { 0, 64, 1, 7, 0, 0, 0 },
    { 1, 64, 1, 7, 0, 0, 1 },
    { 17, 64, 1, 7, 0, 0, 17 },
    { 100, 64, 1, 7, 0, 0, 100 },
    { 0, 4096, 1, 7, 0, 0, 0 },
    { 1, 4096, 1, 7, 0, 0, 1 },
    { 17, 4096, 1, 7, 0, 0, 17 },
    { 100, 4096, 1, 7, 0, 0, 100 },
};

static const HEAP_ALIGNED_INVALID_ROW AlignedInvalidRows[] =
{
    { 0, 0, 22, 1 },
    { 3, 0, 22, 1 },
    { 6, 0, 22, 1 },
    { 12, 0, 22, 1 },
    { 24, 0, 22, 1 },
};

static const HEAP_ALIGNED_OFFSET_ROW AlignedOffsetRows[] =
{
    { 17, 16, 0, 1, 7, 0, 0, 0 },
    { 17, 16, 1, 1, 7, 0, 15, 14 },
    { 17, 16, 4, 1, 7, 0, 12, 8 },
    { 17, 16, 15, 1, 7, 0, 1, 2 },
    { 17, 16, 16, 1, 7, 0, 0, 0 },
    { 0, 16, 0, 1, 7, 0, 0, 0 },
    { 0, 16, 1, 0, 22, 1, 0, 9999 },
    { 17, 8, 3, 1, 7, 0, 5, 2 },
};

static void RunAlignedMallocRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(AlignedMallocRows); ++Index)
    {
        void *Pointer;
        size_t Effective = AlignedMallocRows[Index].Alignment < sizeof(void *) ? sizeof(void *) : AlignedMallocRows[Index].Alignment;
        int Error;

        ResetHeapState();
        Pointer = _aligned_malloc(AlignedMallocRows[Index].Size, AlignedMallocRows[Index].Alignment);
        Error = errno;
        ok((Pointer != NULL) == AlignedMallocRows[Index].NonNull && Error == AlignedMallocRows[Index].Error &&
           HandlerCalls == AlignedMallocRows[Index].Handler &&
           HeapAlignmentOf(Pointer, Effective) == AlignedMallocRows[Index].AlignmentMod &&
           (Pointer ? _aligned_msize(Pointer, AlignedMallocRows[Index].Alignment, 0) : 0) == AlignedMallocRows[Index].MSize,
           "aligned malloc row %Iu failed\n", Index);
        _aligned_free(Pointer);
    }
}

static void RunAlignedInvalidRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(AlignedInvalidRows); ++Index)
    {
        void *Pointer;
        int Error;

        ResetHeapState();
        Pointer = _aligned_malloc(17, AlignedInvalidRows[Index].Alignment);
        Error = errno;
        ok((Pointer != NULL) == AlignedInvalidRows[Index].NonNull && Error == AlignedInvalidRows[Index].Error &&
           HandlerCalls == AlignedInvalidRows[Index].Handler, "invalid aligned malloc row %Iu failed\n", Index);
        _aligned_free(Pointer);
    }
}

static void RunAlignedOffsetRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(AlignedOffsetRows); ++Index)
    {
        void *Pointer;
        size_t Offset = AlignedOffsetRows[Index].Offset;
        int Error;

        ResetHeapState();
        Pointer = _aligned_offset_malloc(AlignedOffsetRows[Index].Size, AlignedOffsetRows[Index].Alignment, Offset);
        Error = errno;
        ok((Pointer != NULL) == AlignedOffsetRows[Index].NonNull && Error == AlignedOffsetRows[Index].Error &&
           HandlerCalls == AlignedOffsetRows[Index].Handler &&
           HeapAlignmentOf(Pointer, AlignedOffsetRows[Index].Alignment) == AlignedOffsetRows[Index].AlignmentMod &&
           (Pointer ? (size_t)(((uintptr_t)Pointer - Offset) % AlignedOffsetRows[Index].Alignment) : 9999) == AlignedOffsetRows[Index].OffsetMod,
           "aligned offset row %Iu failed\n", Index);
        _aligned_free(Pointer);
    }
}

START_TEST(heap_aligned_alloc)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(HeapInvalidHandler);
    size_t Size;

    RunAlignedMallocRows();
    RunAlignedInvalidRows();
    RunAlignedOffsetRows();

    ResetHeapState();
    _aligned_free(NULL);
    ok(errno == 7 && HandlerCalls == 0, "_aligned_free NULL changed state\n");

    ResetHeapState();
    Size = _aligned_msize(NULL, 16, 0);
    ok(Size == (size_t)-1 && errno == EINVAL && HandlerCalls == 1, "_aligned_msize NULL failed\n");

    _set_invalid_parameter_handler(OldHandler);
}
