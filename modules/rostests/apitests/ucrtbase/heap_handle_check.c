/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate CRT heap handle and consistency checks
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <malloc.h>

typedef intptr_t (__cdecl *GETHEAPHANDLE)(void);
typedef int (__cdecl *HEAPCHK)(void);

START_TEST(heap_handle_check)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    GETHEAPHANDLE p_get_heap_handle;
    HEAPCHK p_heapchk;
    intptr_t Handle;
    intptr_t Second;
    void *Block;
    int Result;
    int Error;

    p_get_heap_handle = (GETHEAPHANDLE)GetProcAddress(Ucrt, "_get_heap_handle");
    p_heapchk = (HEAPCHK)GetProcAddress(Ucrt, "_heapchk");
    ok(p_get_heap_handle != NULL, "_get_heap_handle export is missing\n");
    ok(p_heapchk != NULL, "_heapchk export is missing\n");
    if (!p_get_heap_handle || !p_heapchk)
        return;

    errno = 7;
    Handle = p_get_heap_handle();
    Error = errno;
    ok(Handle != 0, "heap handle is zero\n");
    ok(Handle == (intptr_t)GetProcessHeap(), "heap handle %p is not GetProcessHeap %p\n",
       (void *)Handle, GetProcessHeap());
    ok(Error == 7, "heap handle errno %d expected 7\n", Error);

    errno = 7;
    Second = p_get_heap_handle();
    Error = errno;
    ok(Second == Handle, "second heap handle %p expected %p\n", (void *)Second, (void *)Handle);
    ok(Error == 7, "second heap handle errno %d expected 7\n", Error);

    errno = 7;
    Result = p_heapchk();
    Error = errno;
    ok(Result == _HEAPOK, "initial heapchk %d expected %d\n", Result, _HEAPOK);
    ok(Error == 7, "initial heapchk errno %d expected 7\n", Error);

    Block = malloc(8192);
    ok(Block != NULL, "heap allocation failed\n");
    if (Block)
    {
        memset(Block, 0xa5, 8192);
        errno = 7;
        Result = p_heapchk();
        Error = errno;
        ok(Result == _HEAPOK, "allocated heapchk %d expected %d\n", Result, _HEAPOK);
        ok(Error == 7, "allocated heapchk errno %d expected 7\n", Error);
        free(Block);
    }

    errno = 7;
    Result = p_heapchk();
    Error = errno;
    ok(Result == _HEAPOK, "freed heapchk %d expected %d\n", Result, _HEAPOK);
    ok(Error == 7, "freed heapchk errno %d expected 7\n", Error);
}
