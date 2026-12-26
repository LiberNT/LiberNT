/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CAtlList reuses removed node storage instead of leaking it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <new>
#include <cstdlib>
#include <cctype>
#include <cwctype>

#ifndef __MINGW_ATTRIB_UNUSED
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#endif

static int HostMemicmp(const void *Left, const void *Right, size_t Count)
{
    const unsigned char *LeftBytes = (const unsigned char *)Left;
    const unsigned char *RightBytes = (const unsigned char *)Right;

    while (Count--)
    {
        int Difference = std::tolower(*LeftBytes++) - std::tolower(*RightBytes++);
        if (Difference)
            return Difference;
    }
    return 0;
}

#define _memicmp HostMemicmp
#define UNICODE
#define _UNICODE
#define _ATL_NO_EXCEPTIONS
#include "sdk/lib/atl/atlcoll.h"

static unsigned HostChecks;
static unsigned HostCheckFailures;

#define HOST_CHECK(condition)     do     {         HostChecks++;         if (!(condition))         {             HostCheckFailures++;             printf("%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);         }     } while (0)

#define HOST_CHECK_MSG(condition, ...)     do     {         HostChecks++;         if (!(condition))         {             HostCheckFailures++;             printf("%s:%d: check failed: %s: ", __FILE__, __LINE__, #condition);             printf(__VA_ARGS__);             printf("\n");         }     } while (0)

#define HOST_CHECK_DONE()     (printf("%u checks, %u failures\n", HostChecks, HostCheckFailures), HostCheckFailures != 0)

static SIZE_T HostHeapAllocations;
static SIZE_T HostHeapFrees;
static SIZE_T HostCppAllocations;
static SIZE_T HostCppFrees;

void* operator new(size_t Size)
{
    void *Memory = malloc(Size);

    if (!Memory)
        abort();

    HostCppAllocations++;
    return Memory;
}

void operator delete(void *Memory) noexcept
{
    if (Memory)
        HostCppFrees++;
    free(Memory);
}

void operator delete(void *Memory, size_t) noexcept
{
    if (Memory)
        HostCppFrees++;
    free(Memory);
}

extern "C" HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)1;
}

extern "C" BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR ModuleName, HMODULE *Module)
{
    (void)Flags;
    (void)ModuleName;

    *Module = (HMODULE)(ULONG_PTR)1;
    return TRUE;
}

extern "C" VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION CriticalSection)
{
    memset(CriticalSection, 0, sizeof(*CriticalSection));
}

extern "C" void WINAPI DeleteCriticalSection(LPCRITICAL_SECTION CriticalSection)
{
    (void)CriticalSection;
}

extern "C" void WINAPI EnterCriticalSection(LPCRITICAL_SECTION CriticalSection)
{
    (void)CriticalSection;
}

extern "C" void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION CriticalSection)
{
    (void)CriticalSection;
}

extern "C" LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    void *Memory;

    (void)Heap;
    (void)Flags;

    Memory = malloc(Size);
    if (Memory)
        HostHeapAllocations++;

    return Memory;
}

extern "C" BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    (void)Heap;
    (void)Flags;

    if (Memory)
        HostHeapFrees++;
    free(Memory);

    return TRUE;
}

static VOID TestFreeNodeReuse(VOID)
{
    const int Cycles = 8;
    int Index;

    HostCppAllocations = 0;
    HostCppFrees = 0;
    HostHeapAllocations = 0;
    HostHeapFrees = 0;

    {
        ATL::CAtlList<int> List(4);

        List.AddTail(100);
        HOST_CHECK(List.GetCount() == 1);

        for (Index = 0; Index < Cycles; Index++)
        {
            POSITION Position;

            Position = List.AddTail(Index);
            HOST_CHECK(Position != NULL);
            HOST_CHECK(List.GetCount() == 2);
            HOST_CHECK(List.GetAt(Position) == Index);

            List.RemoveAt(Position);
            HOST_CHECK(List.GetCount() == 1);
            HOST_CHECK(List.GetAt(List.GetHeadPosition()) == 100);
        }

        HOST_CHECK(List.GetAt(List.GetTailPosition()) == 100);
    }

    HOST_CHECK_MSG(HostCppAllocations == HostCppFrees,
        "cpp allocations=%lu frees=%lu",
        (unsigned long)HostCppAllocations,
        (unsigned long)HostCppFrees);
    HOST_CHECK(HostHeapAllocations == HostHeapFrees);
}

int main(void)
{
    TestFreeNodeReuse();
    return HOST_CHECK_DONE();
}
