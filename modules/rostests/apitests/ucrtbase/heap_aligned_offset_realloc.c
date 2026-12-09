/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test aligned offset heap reallocation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "heap_test.h"

typedef struct
{
    size_t Size;
    size_t Alignment;
    size_t Offset;
    int NonNull;
    int Error;
    unsigned Handler;
    size_t MSize;
} ALIGNED_OFFSET_NULL_ROW;

typedef struct
{
    size_t Size;
    size_t Alignment;
    size_t Offset;
    int NonNull;
    int Error;
    unsigned Handler;
    size_t Preserve;
    size_t MSize;
} ALIGNED_OFFSET_REALLOC_ROW;

static const ALIGNED_OFFSET_NULL_ROW NullRows[] =
{
    { 0, 16, 0, 1, 7, 0, 0 },
    { 1, 16, 0, 1, 7, 0, 1 },
    { 17, 16, 3, 1, 7, 0, 17 },
    { 100, 8, 7, 1, 7, 0, 100 },
    { 24, 64, 5, 1, 7, 0, 24 },
    { 17, 3, 0, 0, EINVAL, 1, 9999 },
    { 17, 16, 17, 0, EINVAL, 1, 9999 },
    { 17, 16, 18, 0, EINVAL, 1, 9999 },
    { 0, 16, 1, 0, EINVAL, 1, 9999 },
    { (size_t)-8, 16, 0, 0, ENOMEM, 0, 9999 },
};

static ALIGNED_OFFSET_REALLOC_ROW ReallocRows[] =
{
    { 4, 16, 3, 1, 7, 0, 4, 17 },
    { 17, 16, 3, 1, 7, 0, 17, 17 },
    { 64, 16, 3, 1, 7, 0, 17, 64 },
    { 32, 8, 3, 1, 7, 0, 17, 32 },
    { 32, 64, 3, 1, 7, 0, 17, 32 },
    { 32, 16, 0, 1, 7, 0, 17, 32 },
    { 8, 16, 7, 1, 7, 0, 8, 17 },
    { (size_t)-8, 16, 3, 0, ENOMEM, 0, 17, 9999 },
    { 17, 3, 3, 0, EINVAL, 1, 17, 9999 },
    { 4, 16, 4, 0, EINVAL, 1, 17, 9999 },
};

static size_t OffsetAlignmentRemainder(const void *Pointer, size_t Alignment, size_t Offset)
{
    return Pointer ? (size_t)(((uintptr_t)Pointer + Offset) % Alignment) : 9999;
}

static void RunNullRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(NullRows); ++Index)
    {
        void *Result;
        int Error;

        ResetHeapState();
        Result = _aligned_offset_realloc(NULL, NullRows[Index].Size,
                                         NullRows[Index].Alignment, NullRows[Index].Offset);
        Error = errno;
        ok((Result != NULL) == NullRows[Index].NonNull &&
           Error == NullRows[Index].Error &&
           HandlerCalls == NullRows[Index].Handler &&
           (Result ? OffsetAlignmentRemainder(Result, NullRows[Index].Alignment, NullRows[Index].Offset) : 0) == 0 &&
           (Result ? _aligned_msize(Result, NullRows[Index].Alignment, NullRows[Index].Offset) : 9999) == NullRows[Index].MSize,
           "null row %Iu result %p error %d handler %u alignment %Iu msize %Iu\n",
           Index, Result, Error, HandlerCalls,
           Result ? OffsetAlignmentRemainder(Result, NullRows[Index].Alignment, NullRows[Index].Offset) : 9999,
           Result ? _aligned_msize(Result, NullRows[Index].Alignment, NullRows[Index].Offset) : 9999);
        _aligned_free(Result);
    }
}

static void ActivateLowFragmentationHeap(void)
{
    void *Blocks[18];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Blocks); ++Index)
        Blocks[Index] = _aligned_offset_malloc(17, 16, 3);
    for (Index = 0; Index < ARRAYSIZE(Blocks); ++Index)
        _aligned_free(Blocks[Index]);
}

static void RunReallocRows(void)
{
    size_t Index;

    /* Shrinking with offset 7 to size 8 reports the original size in a 32-bit
     * heap (the block is kept) and the resized block in a 64-bit heap. */
    ReallocRows[6].MSize = sizeof(void *) == 8 ? 21 : 17;

    for (Index = 0; Index < ARRAYSIZE(ReallocRows); ++Index)
    {
        void *Original = _aligned_offset_malloc(17, 16, 3);
        void *Result;
        int Error;

        ok(Original != NULL, "realloc row %Iu input allocation failed\n", Index);
        if (!Original)
            continue;
        FillHeapBytes(Original, 17);
        ResetHeapState();
        Result = _aligned_offset_realloc(Original, ReallocRows[Index].Size,
                                         ReallocRows[Index].Alignment, ReallocRows[Index].Offset);
        Error = errno;
        ok((Result != NULL) == ReallocRows[Index].NonNull &&
           Error == ReallocRows[Index].Error &&
           HandlerCalls == ReallocRows[Index].Handler &&
           (Result ? CountHeapFilled(Result, ReallocRows[Index].Preserve) : CountHeapFilled(Original, ReallocRows[Index].Preserve)) == ReallocRows[Index].Preserve &&
           (Result ? OffsetAlignmentRemainder(Result, ReallocRows[Index].Alignment, ReallocRows[Index].Offset) : 0) == 0 &&
           (Result ? _aligned_msize(Result, ReallocRows[Index].Alignment, ReallocRows[Index].Offset) : 9999) == ReallocRows[Index].MSize,
           "realloc row %Iu result %p error %d handler %u preserve %Iu alignment %Iu msize %Iu\n",
           Index, Result, Error, HandlerCalls,
           Result ? CountHeapFilled(Result, ReallocRows[Index].Preserve) : CountHeapFilled(Original, ReallocRows[Index].Preserve),
           Result ? OffsetAlignmentRemainder(Result, ReallocRows[Index].Alignment, ReallocRows[Index].Offset) : 9999,
           Result ? _aligned_msize(Result, ReallocRows[Index].Alignment, ReallocRows[Index].Offset) : 9999);
        if (Result)
            _aligned_free(Result);
        else
            _aligned_free(Original);
    }
}

static void RunZeroSize(void)
{
    void *Original = _aligned_offset_malloc(17, 16, 3);
    void *Result;
    int Error;

    ok(Original != NULL, "zero-size input allocation failed\n");
    if (!Original)
        return;
    FillHeapBytes(Original, 17);
    ResetHeapState();
    Result = _aligned_offset_realloc(Original, 0, 16, 3);
    Error = errno;
    ok(Result == NULL && Error == 7 && HandlerCalls == 0,
       "zero-size realloc result %p error %d handler %u\n", Result, Error, HandlerCalls);
}

START_TEST(heap_aligned_offset_realloc)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(HeapInvalidHandler);

    RunNullRows();
    ActivateLowFragmentationHeap();
    RunReallocRows();
    RunZeroSize();

    _set_invalid_parameter_handler(OldHandler);
}
