/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared helpers for memory copy tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef MEMORY_COPY_TESTLIB_H
#define MEMORY_COPY_TESTLIB_H

#include <apitest.h>
#include <string.h>

static inline unsigned char
McPatternByte(size_t Index, unsigned int Salt)
{
    return (unsigned char)((Index * 37u + Salt * 11u + 0x13u) & 0xffu);
}

static inline void
McFillPattern(unsigned char *Buffer, size_t Length, unsigned int Salt)
{
    size_t Index;

    for (Index = 0; Index < Length; ++Index)
        Buffer[Index] = McPatternByte(Index, Salt);
}

static inline void
McFillByte(unsigned char *Buffer, size_t Length, unsigned char Value)
{
    size_t Index;

    for (Index = 0; Index < Length; ++Index)
        Buffer[Index] = Value;
}

static inline int
McBytesEqual(const unsigned char *Left, const unsigned char *Right, size_t Length)
{
    size_t Index;

    for (Index = 0; Index < Length; ++Index)
    {
        if (Left[Index] != Right[Index])
            return 0;
    }

    return 1;
}

static inline int
McRangeIsByte(const unsigned char *Buffer, size_t Length, unsigned char Value)
{
    size_t Index;

    for (Index = 0; Index < Length; ++Index)
    {
        if (Buffer[Index] != Value)
            return 0;
    }

    return 1;
}

static inline void
McCopyBytes(unsigned char *Destination, const unsigned char *Source, size_t Length)
{
    size_t Index;

    for (Index = 0; Index < Length; ++Index)
        Destination[Index] = Source[Index];
}

static inline void
McMoveExpected(unsigned char *Expected, const unsigned char *Original,
               size_t Length, size_t Source, size_t Destination, size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Length; ++Index)
    {
        if (Index >= Destination && Index < Destination + Count)
            Expected[Index] = Original[Index - Destination + Source];
        else
            Expected[Index] = Original[Index];
    }
}

#endif
