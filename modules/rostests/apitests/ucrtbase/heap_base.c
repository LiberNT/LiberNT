/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate base CRT heap allocation entry points
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <malloc.h>
#include <string.h>

typedef void *(__cdecl *MALLOCBASE)(size_t);
typedef void *(__cdecl *CALLOCBASE)(size_t, size_t);
typedef void *(__cdecl *REALLOCBASE)(void *, size_t);
typedef void (__cdecl *FREEBASE)(void *);

static void CheckErrno7(const char *Label, int Error)
{
    ok(Error == 7, "%s errno %d expected 7\n", Label, Error);
}

START_TEST(heap_base)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    MALLOCBASE p_malloc_base;
    CALLOCBASE p_calloc_base;
    REALLOCBASE p_realloc_base;
    FREEBASE p_free_base;
    unsigned char *Block;
    unsigned char *ZeroA;
    unsigned char *ZeroB;
    unsigned char *Grown;
    unsigned char *Shrunk;
    unsigned char *ReallocZeroMalloc;
    unsigned char *HugeOriginal;
    void *Result;
    size_t Index;
    int Error;
    int AllZero;
    size_t OverflowCount;

    p_malloc_base = (MALLOCBASE)GetProcAddress(Ucrt, "_malloc_base");
    p_calloc_base = (CALLOCBASE)GetProcAddress(Ucrt, "_calloc_base");
    p_realloc_base = (REALLOCBASE)GetProcAddress(Ucrt, "_realloc_base");
    p_free_base = (FREEBASE)GetProcAddress(Ucrt, "_free_base");
    ok(p_malloc_base != NULL, "_malloc_base export is missing\n");
    ok(p_calloc_base != NULL, "_calloc_base export is missing\n");
    ok(p_realloc_base != NULL, "_realloc_base export is missing\n");
    ok(p_free_base != NULL, "_free_base export is missing\n");
    if (!p_malloc_base || !p_calloc_base || !p_realloc_base || !p_free_base)
        return;

    errno = 7;
    ZeroA = (unsigned char *)p_malloc_base(0);
    Error = errno;
    ok(ZeroA != NULL, "_malloc_base(0) returned null\n");
    CheckErrno7("_malloc_base(0)", Error);
    errno = 7;
    ZeroB = (unsigned char *)p_malloc_base(0);
    Error = errno;
    ok(ZeroB != NULL, "second _malloc_base(0) returned null\n");
    ok(ZeroA != ZeroB, "_malloc_base(0) allocations are not distinct\n");
    CheckErrno7("second _malloc_base(0)", Error);
    if (ZeroA != ZeroB)
    {
        if (ZeroA)
            p_free_base(ZeroA);
        if (ZeroB)
            p_free_base(ZeroB);
    }
    else if (ZeroA)
    {
        p_free_base(ZeroA);
    }

    errno = 7;
    Block = (unsigned char *)p_malloc_base(17);
    Error = errno;
    ok(Block != NULL, "_malloc_base(17) returned null\n");
    CheckErrno7("_malloc_base(17)", Error);
    if (!Block)
        return;
    for (Index = 0; Index < 17; ++Index)
        Block[Index] = (unsigned char)(0x40 + Index);
    ok(Block[0] == 0x40 && Block[16] == 0x50, "_malloc_base bytes are not writable\n");

    errno = 7;
    Grown = (unsigned char *)p_realloc_base(Block, 128);
    Error = errno;
    ok(Grown != NULL, "_realloc_base growth returned null\n");
    CheckErrno7("_realloc_base growth", Error);
    if (!Grown)
    {
        p_free_base(Block);
        return;
    }
    for (Index = 0; Index < 17; ++Index)
    {
        if (Grown[Index] != (unsigned char)(0x40 + Index))
            break;
    }
    ok(Index == 17, "_realloc_base growth did not preserve first 17 bytes\n");
    for (Index = 17; Index < 128; ++Index)
        Grown[Index] = (unsigned char)Index;

    errno = 7;
    Shrunk = (unsigned char *)p_realloc_base(Grown, 8);
    Error = errno;
    ok(Shrunk != NULL, "_realloc_base shrink returned null\n");
    CheckErrno7("_realloc_base shrink", Error);
    if (!Shrunk)
    {
        p_free_base(Grown);
        return;
    }
    Block = Shrunk;
    for (Index = 0; Index < 8; ++Index)
    {
        if (Block[Index] != (unsigned char)(0x40 + Index))
            break;
    }
    ok(Index == 8, "_realloc_base shrink did not preserve first 8 bytes\n");

    errno = 7;
    Result = p_realloc_base(Block, 0);
    Error = errno;
    ok(Result == NULL, "_realloc_base(block,0) result %p\n", Result);
    CheckErrno7("_realloc_base(block,0)", Error);
    if (Result)
        p_free_base(Result);

    errno = 7;
    ReallocZeroMalloc = (unsigned char *)p_realloc_base(NULL, 0);
    Error = errno;
    ok(ReallocZeroMalloc != NULL, "_realloc_base(NULL,0) returned null\n");
    CheckErrno7("_realloc_base(NULL,0)", Error);
    p_free_base(ReallocZeroMalloc);

    errno = 7;
    Block = (unsigned char *)p_calloc_base(4, 8);
    Error = errno;
    ok(Block != NULL, "_calloc_base(4,8) returned null\n");
    CheckErrno7("_calloc_base(4,8)", Error);
    if (!Block)
        return;
    AllZero = 1;
    for (Index = 0; Index < 32; ++Index)
    {
        if (Block[Index] != 0)
            AllZero = 0;
    }
    ok(AllZero, "_calloc_base did not zero 32 bytes\n");
    for (Index = 0; Index < 32; ++Index)
        Block[Index] = (unsigned char)(0x80 + Index);
    ok(Block[0] == 0x80 && Block[31] == 0x9f, "_calloc_base bytes are not writable\n");
    p_free_base(Block);

    errno = 7;
    ZeroA = (unsigned char *)p_calloc_base(0, 17);
    Error = errno;
    ok(ZeroA != NULL, "_calloc_base(0,17) returned null\n");
    CheckErrno7("_calloc_base(0,17)", Error);
    p_free_base(ZeroA);
    errno = 7;
    ZeroB = (unsigned char *)p_calloc_base(17, 0);
    Error = errno;
    ok(ZeroB != NULL, "_calloc_base(17,0) returned null\n");
    CheckErrno7("_calloc_base(17,0)", Error);
    p_free_base(ZeroB);

    errno = 7;
    Result = p_malloc_base((size_t)-1);
    Error = errno;
    ok(Result == NULL, "huge _malloc_base result %p\n", Result);
    ok(Error == ENOMEM, "huge _malloc_base errno %d expected %d\n", Error, ENOMEM);
    if (Result)
        p_free_base(Result);

    OverflowCount = ((size_t)-1 / 2) + 1;
    errno = 7;
    Result = p_calloc_base(OverflowCount, 2);
    Error = errno;
    ok(Result == NULL, "overflowing _calloc_base result %p\n", Result);
    ok(Error == ENOMEM, "overflowing _calloc_base errno %d expected %d\n", Error, ENOMEM);
    if (Result)
        p_free_base(Result);

    HugeOriginal = (unsigned char *)p_malloc_base(13);
    ok(HugeOriginal != NULL, "small allocation before huge realloc failed\n");
    if (HugeOriginal)
    {
        memset(HugeOriginal, 0x5a, 13);
        errno = 7;
        Result = p_realloc_base(HugeOriginal, (size_t)-1);
        Error = errno;
        ok(Result == NULL, "huge _realloc_base result %p\n", Result);
        if (Result == NULL)
        {
            ok(Error == ENOMEM, "huge _realloc_base errno %d expected %d\n", Error, ENOMEM);
            ok(HugeOriginal[0] == 0x5a && HugeOriginal[12] == 0x5a,
               "huge _realloc_base did not preserve the original block\n");
            p_free_base(HugeOriginal);
        }
        else
        {
            p_free_base(Result);
        }
    }

    errno = 7;
    p_free_base(NULL);
    Error = errno;
    CheckErrno7("_free_base(NULL)", Error);
}
