/*
 * PROJECT:     LiberNT api tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Pins that a heap on user-supplied memory never grows past the
 *              end of the caller's allocation into an unrelated reservation
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 *
 * The CSR port heap is created with RtlCreateHeap over an existing fully
 * committed 64 KB view, mirroring the production csrlib call.  The heap
 * manager sizes a user heap by scanning the memory after the committed
 * extent; if the bytes right after the view belong to an independent
 * reservation that is not part of the caller's allocation, the heap must
 * still stay inside the 64 KB it was given.  Blocks are then allocated
 * until the view is exhausted: correct behavior is for allocation to fail
 * at the boundary while the neighboring reservation remains untouched.
 */

#include "precomp.h"

#define VIEW_SIZE       (64 * 1024)
#define HOLE_SIZE       (1024 * 1024)
#define NEIGHBOR_SIZE   (HOLE_SIZE - VIEW_SIZE)
#define BLOCK_SIZE      2048
#define MAX_BLOCKS      128 /* 256 KB, far beyond the view when the boundary leaks */

START_TEST(RtlUserHeapBoundary)
{
    NTSTATUS Status;
    PVOID HoleBase = NULL, NeighborBase = NULL, ViewBase = NULL;
    PVOID Base;
    SIZE_T Size;
    HANDLE Section = NULL;
    LARGE_INTEGER MaxSize;
    SIZE_T ViewSize;
    HANDLE Heap = NULL;
    PVOID Blocks[MAX_BLOCKS];
    ULONG BlockCount = 0;
    SIZE_T TotalAllocated = 0;
    ULONG NeighborCommitted = 0, NeighborReserved = 0;
    ULONG n;
    BOOLEAN SetupComplete = FALSE;

    memset(Blocks, 0, sizeof(Blocks));

    /*
     * Carve the layout out of one large hole so the section view and the
     * independent reservation are guaranteed adjacent: reserve a 1 MB hole,
     * release it, place the 64 KB view at its base and reserve the remaining
     * 960 KB right behind it.
     */
    Base = NULL;
    Size = HOLE_SIZE;
    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size,
                                     MEM_RESERVE, PAGE_READWRITE);
    ok(NT_SUCCESS(Status), "hole reservation failed: 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    HoleBase = Base;
    Size = 0;
    Status = NtFreeVirtualMemory(NtCurrentProcess(), &HoleBase, &Size, MEM_RELEASE);
    ok(NT_SUCCESS(Status), "hole release failed: 0x%lx\n", Status);

    /* A 64 KB pagefile-backed section, committed like the CSR port view. */
    MaxSize.QuadPart = VIEW_SIZE;
    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, &MaxSize,
                             PAGE_READWRITE, SEC_COMMIT, NULL);
    ok(NT_SUCCESS(Status), "NtCreateSection failed: 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        goto cleanup;

    ViewBase = HoleBase;
    ViewSize = VIEW_SIZE;
    Status = NtMapViewOfSection(Section, NtCurrentProcess(), &ViewBase, 0, 0,
                                NULL, &ViewSize, ViewShare, 0, PAGE_READWRITE);
    ok(NT_SUCCESS(Status) && ViewBase == HoleBase,
       "view mapping failed: 0x%lx base %p (wanted %p)\n", Status, ViewBase, HoleBase);
    if (!NT_SUCCESS(Status) || ViewBase != HoleBase)
        goto cleanup;

    NeighborBase = (PCHAR)HoleBase + VIEW_SIZE;
    Base = NeighborBase;
    Size = NEIGHBOR_SIZE;
    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size,
                                     MEM_RESERVE, PAGE_READWRITE);
    ok(NT_SUCCESS(Status) && Base == NeighborBase,
       "neighbor reservation failed: 0x%lx base %p (wanted %p)\n", Status, Base, NeighborBase);
    if (!NT_SUCCESS(Status) || Base != NeighborBase)
        goto cleanup;

    SetupComplete = TRUE;

    /* Exactly the production csrlib heap creation over the committed view. */
    Heap = RtlCreateHeap(0, ViewBase, VIEW_SIZE, PAGE_SIZE, NULL, NULL);
    ok(Heap != NULL, "RtlCreateHeap over the view failed\n");
    if (Heap == NULL)
        goto cleanup;

    /* Fill the heap well past the view capacity. */
    for (n = 0; n < MAX_BLOCKS; n++)
    {
        Blocks[n] = RtlAllocateHeap(Heap, 0, BLOCK_SIZE);
        if (Blocks[n] == NULL)
            break;
        BlockCount++;
        TotalAllocated += BLOCK_SIZE;
    }

    trace("heap %p on view %p: %lu blocks, %lu bytes total before exhaustion\n",
          Heap, ViewBase, BlockCount, (ULONG)TotalAllocated);

    /*
     * The heap was given 64 KB; once heap-internal overhead is accounted
     * it must run out well below 128 blocks.  Anything beyond the view size
     * means the heap committed memory that does not belong to it.
     */
    ok(TotalAllocated <= VIEW_SIZE,
       "heap handed out %lu bytes from a %lu-byte view\n", (ULONG)TotalAllocated, (ULONG)VIEW_SIZE);

    /* The neighboring reservation must remain purely reserved. */
    {
        ULONG_PTR Address;
        for (Address = (ULONG_PTR)NeighborBase;
             Address < (ULONG_PTR)NeighborBase + NEIGHBOR_SIZE;
             Address += 0x1000)
        {
            MEMORY_BASIC_INFORMATION mbi;
            SIZE_T retlen;
            Status = NtQueryVirtualMemory(NtCurrentProcess(), (PVOID)Address,
                                          MemoryBasicInformation, &mbi,
                                          sizeof(mbi), &retlen);
            if (!NT_SUCCESS(Status))
                break;
            if (mbi.State == MEM_COMMIT)
                NeighborCommitted++;
            else if (mbi.State == MEM_RESERVE)
                NeighborReserved++;
        }
    }

    trace("neighbor reservation %p: %lu committed pages, %lu reserved pages\n",
          NeighborBase, NeighborCommitted, NeighborReserved);

    ok(NeighborCommitted == 0,
       "%lu pages of the unrelated reservation were committed by heap growth\n",
       NeighborCommitted);

    /* Freeing is only meaningful for blocks inside the view, but is harmless. */
    for (n = 0; n < BlockCount; n++)
        RtlFreeHeap(Heap, 0, Blocks[n]);
    RtlDestroyHeap(Heap);

cleanup:
    if (!SetupComplete)
        skip("memory layout setup incomplete, test not conclusive\n");
    if (Section)
        NtClose(Section);
    if (ViewBase)
    {
        Base = ViewBase;
        NtUnmapViewOfSection(NtCurrentProcess(), Base);
    }
    if (NeighborBase)
    {
        Size = 0;
        NtFreeVirtualMemory(NtCurrentProcess(), &NeighborBase, &Size, MEM_RELEASE);
    }
}
