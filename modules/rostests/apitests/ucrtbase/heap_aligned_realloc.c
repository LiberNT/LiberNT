/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test aligned heap reallocation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "heap_test.h"
#include <windows.h>

typedef void *(__cdecl *ALIGNED_RECALLOC)(void *, size_t, size_t, size_t);
typedef void *(__cdecl *ALIGNED_OFFSET_RECALLOC)(void *, size_t, size_t, size_t, size_t);
typedef struct { size_t Size; int NonNull; int Error; unsigned Handler; size_t Preserve; size_t Alignment; } HEAP_ALIGNED_REALLOC_ROW;
typedef struct { size_t Count; size_t Size; int NonNull; int Error; unsigned Handler; size_t Zeroes; size_t Inspect; size_t Alignment; } HEAP_ALIGNED_RECALLOC_NULL_ROW;
typedef struct { size_t Count; size_t Size; int NonNull; int Error; unsigned Handler; size_t Preserve; size_t Zeroes; size_t Alignment; } HEAP_ALIGNED_RECALLOC_ROW;
typedef struct { size_t Count; size_t Size; int NonNull; int Error; unsigned Handler; size_t Preserve; size_t Zeroes; size_t OffsetMod; } HEAP_ALIGNED_OFFSET_RECALLOC_ROW;

static const HEAP_ALIGNED_REALLOC_ROW AlignedReallocRows[] =
{
    { 4, 1, 7, 0, 4, 0 },
    { 17, 1, 7, 0, 17, 0 },
    { 64, 1, 7, 0, 17, 0 },
    { 0, 0, 7, 0, 9999, 9999 },
};

static const HEAP_ALIGNED_RECALLOC_NULL_ROW AlignedRecallocNullRows[] =
{
    { 0, 4, 1, 7, 0, 0, 0, 0 },
    { 4, 4, 1, 7, 0, 16, 16, 0 },
    { 1, 0, 1, 7, 0, 0, 0, 0 },
    { 3, 5, 1, 7, 0, 15, 15, 0 },
    { ((size_t)-1) / 2 + 1, 2, 0, 12, 0, 9999, 0, 9999 },
};

static const HEAP_ALIGNED_RECALLOC_ROW AlignedRecallocRows[] =
{
    { 1, 4, 1, 7, 0, 4, 0, 0 },
    { 2, 4, 1, 7, 0, 8, 0, 0 },
    { 5, 4, 1, 7, 0, 17, 3, 0 },
    { 1, 0, 0, 7, 0, 9999, 0, 9999 },
    { ((size_t)-1) / 2 + 1, 2, 0, 12, 0, 9999, 0, 9999 },
};

static const HEAP_ALIGNED_OFFSET_RECALLOC_ROW AlignedOffsetRecallocRows[] =
{
    { 1, 4, 1, 7, 0, 4, 0, 2 },
    { 5, 4, 1, 7, 0, 17, 3, 2 },
};

static void RunAlignedReallocRows(void)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(AlignedReallocRows); ++Index)
    {
        void *Original = _aligned_malloc(17, 16);
        void *Result;
        size_t Size = AlignedReallocRows[Index].Size;
        size_t Preserve = Size < 17 ? Size : 17;
        int Error;

        ok(Original != NULL, "aligned realloc input allocation failed\n");
        if (!Original)
            continue;
        FillHeapBytes(Original, 17);
        ResetHeapState();
        Result = _aligned_realloc(Original, Size, 16);
        Error = errno;
        ok((Result != NULL) == AlignedReallocRows[Index].NonNull && Error == AlignedReallocRows[Index].Error &&
           HandlerCalls == AlignedReallocRows[Index].Handler &&
           (Result ? CountHeapFilled(Result, Preserve) : 9999) == AlignedReallocRows[Index].Preserve &&
           (Result ? HeapAlignmentOf(Result, 16) : 9999) == AlignedReallocRows[Index].Alignment,
           "aligned realloc row %Iu failed\n", Index);
        if (Result)
            _aligned_free(Result);
        else if (Size != 0)
            _aligned_free(Original);
    }
}

static void RunAlignedReallocInvalid(void)
{
    void *Original = _aligned_malloc(17, 16);
    void *Result;
    int Error;

    if (!Original)
        return;
    FillHeapBytes(Original, 17);
    ResetHeapState();
    Result = _aligned_realloc(Original, 17, 3);
    Error = errno;
    ok(Result == NULL && Error == EINVAL && HandlerCalls == 1 && CountHeapFilled(Original, 17) == 17,
       "invalid aligned realloc failed\n");
    _aligned_free(Original);
}

static void RunAlignedRecallocNullRows(ALIGNED_RECALLOC AlignedRecalloc)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(AlignedRecallocNullRows); ++Index)
    {
        void *Pointer;
        size_t Bytes = AlignedRecallocNullRows[Index].Count * AlignedRecallocNullRows[Index].Size;
        int Overflow = AlignedRecallocNullRows[Index].Size && Bytes / AlignedRecallocNullRows[Index].Size != AlignedRecallocNullRows[Index].Count;
        int Error;

        ResetHeapState();
        Pointer = AlignedRecalloc(NULL, AlignedRecallocNullRows[Index].Count, AlignedRecallocNullRows[Index].Size, 16);
        Error = errno;
        ok((Pointer != NULL) == AlignedRecallocNullRows[Index].NonNull && Error == AlignedRecallocNullRows[Index].Error &&
           HandlerCalls == AlignedRecallocNullRows[Index].Handler &&
           (Pointer && !Overflow ? CountHeapByte(Pointer, AlignedRecallocNullRows[Index].Inspect, 0) : 9999) == AlignedRecallocNullRows[Index].Zeroes &&
           (Pointer ? HeapAlignmentOf(Pointer, 16) : 9999) == AlignedRecallocNullRows[Index].Alignment,
           "aligned recalloc NULL row %Iu failed\n", Index);
        _aligned_free(Pointer);
    }
}

static void RunAlignedRecallocRows(ALIGNED_RECALLOC AlignedRecalloc)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(AlignedRecallocRows); ++Index)
    {
        void *Original = _aligned_malloc(17, 16);
        void *Result;
        size_t Bytes = AlignedRecallocRows[Index].Count * AlignedRecallocRows[Index].Size;
        int Overflow = AlignedRecallocRows[Index].Size && Bytes / AlignedRecallocRows[Index].Size != AlignedRecallocRows[Index].Count;
        size_t Preserve = Bytes < 17 ? Bytes : 17;
        int Error;

        ok(Original != NULL, "aligned recalloc input allocation failed\n");
        if (!Original)
            continue;
        FillHeapBytes(Original, 17);
        ResetHeapState();
        Result = AlignedRecalloc(Original, AlignedRecallocRows[Index].Count, AlignedRecallocRows[Index].Size, 16);
        Error = errno;
        ok((Result != NULL) == AlignedRecallocRows[Index].NonNull && Error == AlignedRecallocRows[Index].Error &&
           HandlerCalls == AlignedRecallocRows[Index].Handler &&
           (Result && !Overflow ? CountHeapFilled(Result, Preserve) : 9999) == AlignedRecallocRows[Index].Preserve &&
           (Result && !Overflow && Bytes > 17 ? CountHeapByte((unsigned char *)Result + 17, Bytes - 17 < 15 ? Bytes - 17 : 15, 0) : 0) == AlignedRecallocRows[Index].Zeroes &&
           (Result ? HeapAlignmentOf(Result, 16) : 9999) == AlignedRecallocRows[Index].Alignment,
           "aligned recalloc row %Iu failed\n", Index);
        if (Result)
            _aligned_free(Result);
        else if (Overflow || Bytes != 0)
            _aligned_free(Original);
    }
}

static void RunAlignedOffsetRecallocRows(ALIGNED_OFFSET_RECALLOC AlignedOffsetRecalloc)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(AlignedOffsetRecallocRows); ++Index)
    {
        void *Original = _aligned_offset_malloc(17, 8, 3);
        void *Result;
        size_t Bytes = AlignedOffsetRecallocRows[Index].Count * AlignedOffsetRecallocRows[Index].Size;
        size_t Preserve = Bytes < 17 ? Bytes : 17;
        int Error;

        ok(Original != NULL, "aligned offset recalloc input allocation failed\n");
        if (!Original)
            continue;
        FillHeapBytes(Original, 17);
        ResetHeapState();
        Result = AlignedOffsetRecalloc(Original, AlignedOffsetRecallocRows[Index].Count, AlignedOffsetRecallocRows[Index].Size, 8, 3);
        Error = errno;
        ok((Result != NULL) == AlignedOffsetRecallocRows[Index].NonNull && Error == AlignedOffsetRecallocRows[Index].Error &&
           HandlerCalls == AlignedOffsetRecallocRows[Index].Handler &&
           (Result ? CountHeapFilled(Result, Preserve) : 9999) == AlignedOffsetRecallocRows[Index].Preserve &&
           (Result && Bytes > 17 ? CountHeapByte((unsigned char *)Result + 17, Bytes - 17 < 15 ? Bytes - 17 : 15, 0) : 0) == AlignedOffsetRecallocRows[Index].Zeroes &&
           (Result ? (size_t)(((uintptr_t)Result - 3) % 8) : 9999) == AlignedOffsetRecallocRows[Index].OffsetMod,
           "aligned offset recalloc row %Iu failed\n", Index);
        _aligned_free(Result);
    }
}

START_TEST(heap_aligned_realloc)
{
    _invalid_parameter_handler OldHandler = _set_invalid_parameter_handler(HeapInvalidHandler);
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    ALIGNED_RECALLOC AlignedRecalloc = (ALIGNED_RECALLOC)GetProcAddress(Module, "_aligned_recalloc");
    ALIGNED_OFFSET_RECALLOC AlignedOffsetRecalloc = (ALIGNED_OFFSET_RECALLOC)GetProcAddress(Module, "_aligned_offset_recalloc");

    ok(AlignedRecalloc != NULL, "_aligned_recalloc export is missing\n");
    ok(AlignedOffsetRecalloc != NULL, "_aligned_offset_recalloc export is missing\n");

    RunAlignedReallocRows();
    RunAlignedReallocInvalid();
    if (AlignedRecalloc)
    {
        RunAlignedRecallocNullRows(AlignedRecalloc);
        RunAlignedRecallocRows(AlignedRecalloc);
    }
    if (AlignedOffsetRecalloc)
        RunAlignedOffsetRecallocRows(AlignedOffsetRecalloc);

    _set_invalid_parameter_handler(OldHandler);
}
