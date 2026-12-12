/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test heap reallocation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "heap_test.h"

typedef struct { size_t Size; int NonNull; int Error; unsigned Handler; size_t MSize; } HEAP_REALLOC_NULL_ROW;
typedef struct { size_t Size; int NonNull; int Error; unsigned Handler; size_t MSize; size_t Preserve; } HEAP_REALLOC_ROW;
typedef struct { size_t Count; size_t Size; int NonNull; int Error; unsigned Handler; size_t Zeroes; size_t Inspect; } HEAP_RECALLOC_NULL_ROW;
typedef struct { size_t Count; size_t Size; int NonNull; int Error; unsigned Handler; size_t Preserve; size_t Zeroes; } HEAP_RECALLOC_ROW;

static const HEAP_REALLOC_NULL_ROW ReallocNullRows[] =
{
    { 0, 1, 7, 0, 1 },
    { 1, 1, 7, 0, 1 },
    { 24, 1, 7, 0, 24 },
};

static const HEAP_REALLOC_ROW ReallocRows[] =
{
    { 0, 0, 7, 0, 0, 9999 },
    { 1, 1, 7, 0, 1, 1 },
    { 4, 1, 7, 0, 4, 4 },
    { 8, 1, 7, 0, 8, 8 },
    { 9, 1, 7, 0, 9, 8 },
    { 16, 1, 7, 0, 16, 8 },
    { 64, 1, 7, 0, 64, 8 },
    { 4096, 1, 7, 0, 4096, 8 },
};

static const HEAP_RECALLOC_NULL_ROW RecallocNullRows[] =
{
    { 0, 4, 1, 7, 0, 0, 0 },
    { 4, 4, 1, 7, 0, 16, 16 },
    { 1, 0, 1, 7, 0, 0, 0 },
    { 3, 5, 1, 7, 0, 15, 15 },
    { ((size_t)-1) / 2 + 1, 2, 0, 12, 0, 9999, 0 },
    { ((size_t)-1), 2, 0, 12, 0, 9999, 32 },
};

static const HEAP_RECALLOC_ROW RecallocRows[] =
{
    { 1, 4, 1, 7, 0, 4, 0 },
    { 2, 4, 1, 7, 0, 8, 0 },
    { 5, 4, 1, 7, 0, 8, 12 },
    { 1, 0, 0, 7, 0, 9999, 0 },
    { ((size_t)-1) / 2 + 1, 2, 0, 12, 0, 9999, 0 },
};

static void RunReallocNullRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(ReallocNullRows); ++Index)
    {
        void *Pointer;
        int Error;

        ResetHeapState();
        Pointer = realloc(NULL, ReallocNullRows[Index].Size);
        Error = errno;
        ok((Pointer != NULL) == ReallocNullRows[Index].NonNull && Error == ReallocNullRows[Index].Error &&
           HandlerCalls == ReallocNullRows[Index].Handler &&
           (Pointer ? _msize(Pointer) : 0) == ReallocNullRows[Index].MSize,
           "realloc NULL row %Iu failed\n", Index);
        free(Pointer);
    }
}

static void RunReallocRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(ReallocRows); ++Index)
    {
        void *Original = malloc(8);
        void *Result;
        size_t Size = ReallocRows[Index].Size;
        size_t Preserve = Size < 8 ? Size : 8;
        int Error;

        ok(Original != NULL, "realloc input allocation failed\n");
        if (!Original)
            continue;
        FillHeapBytes(Original, 8);
        ResetHeapState();
        Result = realloc(Original, Size);
        Error = errno;
        ok((Result != NULL) == ReallocRows[Index].NonNull && Error == ReallocRows[Index].Error &&
           HandlerCalls == ReallocRows[Index].Handler &&
           (Result ? _msize(Result) : 0) == ReallocRows[Index].MSize &&
           (Result ? CountHeapFilled(Result, Preserve) : 9999) == ReallocRows[Index].Preserve,
           "realloc row %Iu failed\n", Index);
        if (Result)
            free(Result);
        else if (Size != 0)
            free(Original);
    }
}

static void RunRecallocNullRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(RecallocNullRows); ++Index)
    {
        void *Pointer;
        int Error;

        ResetHeapState();
        Pointer = _recalloc(NULL, RecallocNullRows[Index].Count, RecallocNullRows[Index].Size);
        Error = errno;
        ok((Pointer != NULL) == RecallocNullRows[Index].NonNull && Error == RecallocNullRows[Index].Error &&
           HandlerCalls == RecallocNullRows[Index].Handler &&
           (Pointer ? CountHeapByte(Pointer, RecallocNullRows[Index].Inspect, 0) : 9999) == RecallocNullRows[Index].Zeroes,
           "_recalloc NULL row %Iu failed\n", Index);
        free(Pointer);
    }
}

static void RunRecallocRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(RecallocRows); ++Index)
    {
        void *Original = malloc(8);
        void *Result;
        size_t Bytes = RecallocRows[Index].Count * RecallocRows[Index].Size;
        int Overflow = RecallocRows[Index].Size && Bytes / RecallocRows[Index].Size != RecallocRows[Index].Count;
        size_t Preserve = Bytes < 8 ? Bytes : 8;
        int Error;

        ok(Original != NULL, "_recalloc input allocation failed\n");
        if (!Original)
            continue;
        FillHeapBytes(Original, 8);
        ResetHeapState();
        Result = _recalloc(Original, RecallocRows[Index].Count, RecallocRows[Index].Size);
        Error = errno;
        ok((Result != NULL) == RecallocRows[Index].NonNull && Error == RecallocRows[Index].Error &&
           HandlerCalls == RecallocRows[Index].Handler &&
           (Result && !Overflow ? CountHeapFilled(Result, Preserve) : 9999) == RecallocRows[Index].Preserve &&
           (Result && !Overflow && Bytes > 8 ? CountHeapByte((unsigned char *)Result + 8, Bytes - 8 < 24 ? Bytes - 8 : 24, 0) : 0) == RecallocRows[Index].Zeroes,
           "_recalloc row %Iu failed\n", Index);
        if (Result)
            free(Result);
        else if (Overflow || Bytes != 0)
            free(Original);
    }
}

START_TEST(heap_resize)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(HeapInvalidHandler);
    void *Pointer;

    RunReallocNullRows();
    RunReallocRows();
    RunRecallocNullRows();
    RunRecallocRows();

    ResetHeapState();
    Pointer = _expand(NULL, 1);
    ok(Pointer == NULL && errno == EINVAL && HandlerCalls == 1, "_expand NULL failed\n");

    _set_invalid_parameter_handler(OldHandler);
}
