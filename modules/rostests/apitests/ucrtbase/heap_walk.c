/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate CRT heap walking
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <malloc.h>

typedef int (__cdecl *HEAPWALK)(_HEAPINFO *);

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

START_TEST(heap_walk)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    HEAPWALK p_heapwalk;
    _invalid_parameter_handler OldHandler;
    _HEAPINFO Entry;
    void *Block;
    int Result;
    int Error;
    int Status = 0;
    int Found = 0;
    int FoundSize = 0;
    int Entries = 0;

    p_heapwalk = (HEAPWALK)GetProcAddress(Ucrt, "_heapwalk");
    ok(p_heapwalk != NULL, "_heapwalk export is missing\n");
    if (!p_heapwalk)
        return;

    OldHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    errno = 7;
    Result = p_heapwalk(NULL);
    Error = errno;
    ok(Result == _HEAPBADPTR, "null entry result %d expected %d\n", Result, _HEAPBADPTR);
    ok(Error == EINVAL, "null entry errno %d expected %d\n", Error, EINVAL);
    ok(InvalidParameters == 1, "null entry handlers %u expected 1\n", InvalidParameters);
    _set_invalid_parameter_handler(OldHandler);

    Block = malloc(40);
    ok(Block != NULL, "walk allocation failed\n");
    if (!Block)
        return;
    memset(Block, 0xc3, 40);

    memset(&Entry, 0, sizeof(Entry));
    errno = 7;
    Result = p_heapwalk(&Entry);
    Error = errno;
    ok(Result == _HEAPOK, "first walk result %d expected %d\n", Result, _HEAPOK);
    ok(Error == 7, "first walk errno %d expected 7\n", Error);
    ok(Entry._pentry != NULL, "first walk entry is null\n");
    ok(Entry._size != 0, "first walk size is zero\n");
    ok(Entry._useflag == _USEDENTRY, "first walk useflag %d expected %d\n", Entry._useflag, _USEDENTRY);

    while (Result == _HEAPOK && Entries < 100000)
    {
        ++Entries;
        if (Entry._pentry == (int *)Block)
        {
            Found = 1;
            FoundSize = Entry._size >= 40;
        }
        Status = Result;
        Result = p_heapwalk(&Entry);
    }

    ok(Entries > 0 && Entries < 100000, "walk entry count %d outside expected range\n", Entries);
    ok(Status == _HEAPOK, "last successful status %d expected %d\n", Status, _HEAPOK);
    ok(Result == _HEAPEND, "walk end result %d expected %d\n", Result, _HEAPEND);
    ok(Found, "walk did not find the allocated block\n");
    ok(FoundSize, "walk allocated block size is below requested size\n");
    free(Block);

    errno = 7;
    Result = p_heapwalk(&Entry);
    Error = errno;
    ok(Result == _HEAPEND, "post-end walk result %d expected %d\n", Result, _HEAPEND);
    ok(Error == 7, "post-end walk errno %d expected 7\n", Error);
}
