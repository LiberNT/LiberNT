/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test basic heap allocation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "heap_test.h"

typedef struct { size_t Size; int NonNull; int Error; unsigned Handler; size_t MSize; size_t Alignment; } HEAP_MALLOC_ROW;
typedef struct { size_t Count; size_t Size; int NonNull; int Error; unsigned Handler; size_t MSize; size_t Zeroes; size_t Inspect; } HEAP_CALLOC_ROW;

static const HEAP_MALLOC_ROW MallocRows[] =
{
    { 0, 1, 7, 0, 1, 0 },
    { 1, 1, 7, 0, 1, 0 },
    { 2, 1, 7, 0, 2, 0 },
    { 7, 1, 7, 0, 7, 0 },
    { 8, 1, 7, 0, 8, 0 },
    { 9, 1, 7, 0, 9, 0 },
    { 15, 1, 7, 0, 15, 0 },
    { 16, 1, 7, 0, 16, 0 },
    { 17, 1, 7, 0, 17, 0 },
    { 24, 1, 7, 0, 24, 0 },
    { 32, 1, 7, 0, 32, 0 },
    { 64, 1, 7, 0, 64, 0 },
    { 100, 1, 7, 0, 100, 0 },
    { 4096, 1, 7, 0, 4096, 0 },
};

static const HEAP_CALLOC_ROW CallocRows[] =
{
    { 0, 8, 1, 7, 0, 1, 0, 0 },
    { 8, 0, 1, 7, 0, 1, 0, 0 },
    { 0, 0, 1, 7, 0, 1, 0, 0 },
    { 1, 1, 1, 7, 0, 1, 1, 1 },
    { 3, 5, 1, 7, 0, 15, 15, 15 },
    { 16, 4, 1, 7, 0, 64, 64, 64 },
    { ((size_t)-1) / 2 + 1, 2, 0, 12, 0, 0, 0, 0 },
    { ((size_t)-1), 2, 0, 12, 0, 0, 0, 64 },
};

static void RunMallocRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(MallocRows); ++Index)
    {
        void *Pointer;
        int Error;

        ResetHeapState();
        Pointer = malloc(MallocRows[Index].Size);
        Error = errno;
        ok((Pointer != NULL) == MallocRows[Index].NonNull && Error == MallocRows[Index].Error &&
           HandlerCalls == MallocRows[Index].Handler &&
           (Pointer ? _msize(Pointer) : 0) == MallocRows[Index].MSize &&
           HeapAlignmentOf(Pointer, 16) == MallocRows[Index].Alignment,
           "malloc row %Iu failed\n", Index);
        free(Pointer);
    }
}

static void RunCallocRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(CallocRows); ++Index)
    {
        void *Pointer;
        int Error;

        ResetHeapState();
        Pointer = calloc(CallocRows[Index].Count, CallocRows[Index].Size);
        Error = errno;
        ok((Pointer != NULL) == CallocRows[Index].NonNull && Error == CallocRows[Index].Error &&
           HandlerCalls == CallocRows[Index].Handler &&
           (Pointer ? _msize(Pointer) : 0) == CallocRows[Index].MSize &&
           (Pointer ? CountHeapByte(Pointer, CallocRows[Index].Inspect, 0) : 0) == CallocRows[Index].Zeroes,
           "calloc row %Iu failed\n", Index);
        free(Pointer);
    }
}

START_TEST(heap_alloc)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(HeapInvalidHandler);
    void *Pointer;
    size_t Size;

    RunMallocRows();
    RunCallocRows();

    ResetHeapState();
    Pointer = malloc((size_t)-1);
    ok(Pointer == NULL && errno == ENOMEM && HandlerCalls == 0, "huge malloc failed\n");
    free(Pointer);

    ResetHeapState();
    free(NULL);
    ok(errno == 7 && HandlerCalls == 0, "free NULL changed state\n");

    ResetHeapState();
    Size = _msize(NULL);
    ok(Size == (size_t)-1 && errno == EINVAL && HandlerCalls == 1, "_msize NULL failed\n");

    _set_invalid_parameter_handler(OldHandler);
}
