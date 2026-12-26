/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate CRT heap minimization
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <malloc.h>

typedef int (__cdecl *HEAPMIN)(void);

START_TEST(heap_minimize)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    HEAPMIN p_heapmin;
    void *Block;
    void *Held;
    int Result;

    p_heapmin = (HEAPMIN)GetProcAddress(Ucrt, "_heapmin");
    ok(p_heapmin != NULL, "_heapmin export is missing\n");
    if (!p_heapmin)
        return;

    errno = 7;
    Result = p_heapmin();
    ok(Result == 0, "initial heapmin result %d expected 0\n", Result);
    ok(errno == 7, "initial heapmin errno %d expected 7\n", errno);

    Block = malloc(65536);
    ok(Block != NULL, "large allocation failed\n");
    if (Block)
    {
        memset(Block, 0x5a, 65536);
        free(Block);
    }

    errno = 7;
    Result = p_heapmin();
    ok(Result == 0, "freed heapmin result %d expected 0\n", Result);
    ok(errno == 7, "freed heapmin errno %d expected 7\n", errno);

    Held = malloc(128);
    ok(Held != NULL, "held allocation failed\n");
    errno = 7;
    Result = p_heapmin();
    ok(Result == 0, "held heapmin result %d expected 0\n", Result);
    ok(errno == 7, "held heapmin errno %d expected 7\n", errno);
    free(Held);
}
