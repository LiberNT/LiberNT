/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A video command list hands every aliasing barrier to the driver, and refuses more than it can count
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <limits.h>
#include <strings.h>
#include "../../../dll/directx/wine/d3d12/native12_video.cpp"

#include <stdio.h>
#include <stdlib.h>

static int Checks, Failures;
static UINT Allocations, Frees, Calls, Received;
static SIZE_T LastSize;
static D3D12DDIARG_RESOURCE_BARRIER_0022 Seen[64];

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    ++Allocations;
    LastSize = Size;
    return Size > 0x100000 ? NULL : malloc(Size);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block) { ++Frees; free(Block); return TRUE; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)(ULONG_PTR)0x10; }

static VOID APIENTRY
RecordBarrier(D3D12DDI_HCOMMANDLIST List, UINT Count, const D3D12DDIARG_RESOURCE_BARRIER_0022 *Barriers)
{
    ++Calls;
    Received = Count;
    for (UINT i = 0; i < Count && i < ARRAYSIZE(Seen); i++)
        Seen[i] = Barriers[i];
}

static void
Submit(Native12VideoListCore *List, UINT Count, const D3D12_RESOURCE_BARRIER *Barriers)
{
    Allocations = Frees = Calls = Received = 0;
    LastSize = 0;
    List->CoreResourceBarrier(Count, Barriers);
}

static void
CheckHalf(UINT Index, void *Resource, UINT Flag)
{
    CHECK(Seen[Index].Type == D3D12DDI_RESOURCE_BARRIER_TYPE_0022_RANGED);
    CHECK(Seen[Index].Flags == (D3D12DDI_RESOURCE_BARRIER_FLAG_0022_ALIASING | Flag));
    CHECK(Seen[Index].Ranged.hResource.pDrvPrivate == Resource);
}

static void
TestCounts(Native12VideoListCore *List, Native12Resource *A, Native12Resource *B)
{
    static const UINT Counts[] = { 1, 8, 9, 17 };
    D3D12_RESOURCE_BARRIER Barriers[17] = {};

    for (UINT i = 0; i < ARRAYSIZE(Barriers); i++)
    {
        Barriers[i].Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
        Barriers[i].Aliasing.pResourceBefore = (i & 1) ? B : A;
        Barriers[i].Aliasing.pResourceAfter = (i & 1) ? A : B;
    }
    for (UINT i = 0; i < ARRAYSIZE(Counts); i++)
    {
        const UINT Expected = Counts[i] > 8 ? 1 : 0;

        Submit(List, Counts[i], Barriers);
        CHECK(Calls == 1);
        CHECK(Received == 2 * Counts[i]);
        CHECK(Allocations == Expected);
        CHECK(Frees == Expected);
        CHECK(!Expected || LastSize >= 2 * Counts[i] * sizeof(*Seen));
        for (UINT j = 0; j < Counts[i] && Received == 2 * Counts[i]; j++)
        {
            CheckHalf(2 * j, (j & 1) ? B->driver.pDrvPrivate : A->driver.pDrvPrivate, D3D12DDI_RESOURCE_BARRIER_FLAG_BEGIN_ONLY);
            CheckHalf(2 * j + 1, (j & 1) ? A->driver.pDrvPrivate : B->driver.pDrvPrivate, D3D12DDI_RESOURCE_BARRIER_FLAG_END_ONLY);
        }
    }
}

/* The driver takes a 32-bit count, and a 32-bit process has 32-bit sizes */
static void
TestLimits(Native12VideoListCore *List)
{
    static const D3D12_RESOURCE_BARRIER Unread = {};
    const UINT Entry = 2 * sizeof(*Seen), Most = UINT_MAX / Entry;
    UINT32 Narrow = 0;
    UINT64 Wide = 0;

    CHECK(Native12BarrierBytes(Most, &Narrow) && Narrow == Most * Entry);
    CHECK(!Native12BarrierBytes(Most + 1, &Narrow));
    CHECK(!Native12BarrierBytes(UINT_MAX, &Narrow));
    CHECK(Native12BarrierBytes(Most + 1, &Wide) && Wide == (UINT64)(Most + 1) * Entry);
    CHECK(Native12BarrierBytes(UINT_MAX / 2, &Wide) && Wide == (UINT64)(UINT_MAX / 2) * Entry);
    CHECK(!Native12BarrierBytes(UINT_MAX / 2 + 1, &Wide));

    Submit(List, UINT_MAX / 2 + 1, &Unread);
    CHECK(Allocations == 0);
    CHECK(Calls == 0);
    Submit(List, UINT_MAX / 2, &Unread);
    CHECK(Allocations == 1);
    CHECK(Calls == 0);
}

int
main(void)
{
    Native12VideoListCore *List = static_cast<Native12VideoListCore *>(calloc(1, sizeof(*List)));
    Native12Resource *A = static_cast<Native12Resource *>(calloc(1, sizeof(*A)));
    Native12Resource *B = static_cast<Native12Resource *>(calloc(1, sizeof(*B)));

    List->table.barrier = RecordBarrier;
    A->driver.pDrvPrivate = &A->driver;
    B->driver.pDrvPrivate = &B->driver;
    TestCounts(List, A, B);
    TestLimits(List);
    free(B);
    free(A);
    free(List);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
