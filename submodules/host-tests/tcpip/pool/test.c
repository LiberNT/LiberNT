/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check allocation failure, integer limits and network buffer lifetime
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include "precomp.h"
#include <stdio.h>

#undef malloc
#undef free
#undef realloc
#undef calloc

static unsigned Live;
static int Fail;

PVOID GetBlock(size_t Bytes)
{
    if (Fail)
        return NULL;
    Live++;
    return malloc(Bytes);
}

void PutBlock(PVOID Data)
{
    ASSERT(Live);
    Live--;
    free(Data);
}

int main(void)
{
    UCHAR *Data, *Grown;
    PVOID Result;

    Result = NetAllocate(SIZE_MAX);
    ASSERT(!Result && !Live);
    Result = NetAllocateZero(SIZE_MAX / 2 + 1, 2);
    ASSERT(!Result && !Live);
    Data = NetAllocateZero(8, 2);
    ASSERT(Data && Live == 1 && (uintptr_t)Data % MEMORY_ALLOCATION_ALIGNMENT == 0);
    for (unsigned i = 0; i < 16; ++i)
    {
        ASSERT(Data[i] == 0);
        Data[i] = (UCHAR)(i + 1);
    }
    Fail = 1;
    Grown = NetResize(Data, 64);
    ASSERT(!Grown && Live == 1 && Data[15] == 16);
    Fail = 0;
    Grown = NetResize(Data, 64);
    ASSERT(Grown && Live == 1);
    for (unsigned i = 0; i < 16; ++i)
        ASSERT(Grown[i] == i + 1);
    Data = NetResize(Grown, 4);
    ASSERT(Data && Data[3] == 4 && Live == 1);
    Result = NetResize(Data, 0);
    ASSERT(!Live && !Result);
    NetFree(NULL);
    puts("Network pool allocation, growth, failure and release passed");
    return 0;
}
