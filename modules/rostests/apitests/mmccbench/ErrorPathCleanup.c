/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Error-path cleanup tests for the mmccbench worker allocation
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

/*
 * The production benchmark source is compiled into this binary with the
 * allocator interposed, so the worker buffer allocation failure can be
 * driven deterministically and the outstanding-allocation balance counted.
 * mmccbench_main() returns before running any benchmark on this path.
 */

static int CallocOutstanding;
static int VaOutstanding;
static int VaFailAt = -1;
static int VaCalls;

static void *TestCalloc(size_t count, size_t size)
{
    void *mem = calloc(count, size);
    if (mem != NULL)
        CallocOutstanding++;
    return mem;
}

static void TestFree(void *mem)
{
    if (mem != NULL)
        CallocOutstanding--;
    free(mem);
}

static LPVOID WINAPI TestVirtualAlloc(LPVOID base, SIZE_T size, DWORD type, DWORD protect)
{
    LPVOID mem;
    VaCalls++;
    if (VaFailAt >= 0 && VaCalls >= VaFailAt)
        return NULL;
    mem = VirtualAlloc(base, size, type, protect);
    if (mem != NULL && (type & MEM_RESERVE))
        VaOutstanding++;
    return mem;
}

static BOOL WINAPI TestVirtualFree(LPVOID base, SIZE_T size, DWORD type)
{
    if (base != NULL && type == MEM_RELEASE)
        VaOutstanding--;
    return VirtualFree(base, size, type);
}

#define calloc TestCalloc
#define free TestFree
#define VirtualAlloc TestVirtualAlloc
#define VirtualFree TestVirtualFree
#define main mmccbench_main

#include "mmccbench.c"

#undef main
#undef VirtualFree
#undef VirtualAlloc
#undef free
#undef calloc

/*
 * The second worker buffer allocation fails. Before the fix main() returned
 * without releasing the Workers array or the buffer of the first worker.
 */
static void TestBufferAllocFailure(void)
{
    char arg0[] = "mmccbench";
    char arg1[] = "-t";
    char arg2[] = "2";
    char *args[] = { arg0, arg1, arg2 };
    int rc;

    CallocOutstanding = 0;
    VaOutstanding = 0;
    VaCalls = 0;
    VaFailAt = 2;

    fflush(stdout);
    rc = mmccbench_main(3, args);

    ok(rc == 1, "allocation failure must exit with 1, got %d\n", rc);
    ok(CallocOutstanding == 0,
       "the Workers array must be released on the error path, %d outstanding\n",
       CallocOutstanding);
    ok(VaOutstanding == 0,
       "committed worker buffers must be released on the error path, %d outstanding\n",
       VaOutstanding);
}

START_TEST(ErrorPathCleanup)
{
    TestBufferAllocFailure();
}
