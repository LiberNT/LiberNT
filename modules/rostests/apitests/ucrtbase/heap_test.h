/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Share heap validation helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef HEAP_TEST_H
#define HEAP_TEST_H

#include <apitest.h>
#include <errno.h>
#include <malloc.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static unsigned HandlerCalls;

static inline void __cdecl HeapInvalidHandler(const wchar_t *Expression, const wchar_t *Function,
                                       const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    ++HandlerCalls;
}

static inline void ResetHeapState(void)
{
    errno = 7;
    HandlerCalls = 0;
}

static inline void FillHeapBytes(void *Memory, size_t Count)
{
    unsigned char *Bytes = Memory;
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
        Bytes[Index] = (unsigned char)(0x40 + Index);
}

static inline size_t CountHeapFilled(const void *Memory, size_t Count)
{
    const unsigned char *Bytes = Memory;
    size_t Index;
    size_t Result = 0;

    for (Index = 0; Index < Count; ++Index)
        Result += Bytes[Index] == (unsigned char)(0x40 + Index);
    return Result;
}

static inline size_t CountHeapByte(const void *Memory, size_t Count, unsigned char Byte)
{
    const unsigned char *Bytes = Memory;
    size_t Index;
    size_t Result = 0;

    for (Index = 0; Index < Count; ++Index)
        Result += Bytes[Index] == Byte;
    return Result;
}

static inline size_t HeapAlignmentOf(const void *Pointer, size_t Alignment)
{
    return Alignment ? (size_t)((uintptr_t)Pointer % Alignment) : 9999;
}

#endif
