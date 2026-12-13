/*
 * PROJECT:     LiberNT api tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Pins the memory state of the CSR port heap shared section
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 *
 * The CSR port heap lives in a pagefile-backed section shared with csrss,
 * so it sits in MEM_MAPPED memory.  On Windows 11 every page of that memory
 * is committed in every process (black-box verified on a console process:
 * the committed region at the heap base spans the whole 64 KB allocation).
 * Besides being the reference behavior, this is what error-checking tooling
 * such as Dr. Memory relies on when it reuses the committed slack of
 * pre-existing shared-memory heaps for its own bookkeeping.
 */

#include "precomp.h"

START_TEST(CsrPortHeapState)
{
    HANDLE Heaps[32];
    ULONG NumHeaps;
    ULONG MmappedHeaps = 0;
    ULONG n;

    NumHeaps = RtlGetProcessHeaps(_countof(Heaps), Heaps);
    ok(NumHeaps > 0 && NumHeaps <= _countof(Heaps),
       "RtlGetProcessHeaps returned %lu\n", NumHeaps);
    if (NumHeaps == 0)
        return;
    if (NumHeaps > _countof(Heaps))
        NumHeaps = _countof(Heaps);

    for (n = 0; n < NumHeaps; n++)
    {
        MEMORY_BASIC_INFORMATION mbi;
        SIZE_T retlen;
        NTSTATUS Status;
        ULONG_PTR AllocBase;
        ULONG_PTR Address;
        ULONG CommittedPages = 0, ReservedPages = 0, OtherPages = 0;
        ULONG TotalPages;

        Status = NtQueryVirtualMemory(NtCurrentProcess(),
                                      Heaps[n],
                                      MemoryBasicInformation,
                                      &mbi,
                                      sizeof(mbi),
                                      &retlen);
        ok(NT_SUCCESS(Status), "NtQueryVirtualMemory(heap[%lu]) failed: 0x%lx\n", n, Status);
        if (!NT_SUCCESS(Status))
            continue;

        if (mbi.Type != MEM_MAPPED)
            continue;

        MmappedHeaps++;
        AllocBase = (ULONG_PTR)mbi.AllocationBase;

        /* Walk the whole allocation page by page, bounded to 16 MB. */
        TotalPages = 0;
        for (Address = AllocBase;
             TotalPages < 4096;
             Address += 0x1000, TotalPages++)
        {
            MEMORY_BASIC_INFORMATION pageinfo;

            Status = NtQueryVirtualMemory(NtCurrentProcess(),
                                          (PVOID)Address,
                                          MemoryBasicInformation,
                                          &pageinfo,
                                          sizeof(pageinfo),
                                          &retlen);
            if (!NT_SUCCESS(Status) ||
                (ULONG_PTR)pageinfo.AllocationBase != AllocBase)
                break;

            if (pageinfo.State == MEM_COMMIT)
                CommittedPages++;
            else if (pageinfo.State == MEM_RESERVE)
                ReservedPages++;
            else
                OtherPages++;
        }

        trace("heap[%lu] %p: MEM_MAPPED, allocation %lu pages: %lu committed, %lu reserved, %lu other\n",
              n, Heaps[n], TotalPages, CommittedPages, ReservedPages, OtherPages);

        /* Windows 11 commits every page of the CSR port heap memory. */
        ok(ReservedPages == 0,
           "heap[%lu] %p in MEM_MAPPED memory has %lu of %lu pages still reserved\n",
           n, Heaps[n], ReservedPages, TotalPages);
        ok(CommittedPages == TotalPages && TotalPages > 0,
           "heap[%lu] %p: %lu of %lu pages committed\n",
           n, Heaps[n], CommittedPages, TotalPages);
    }

    /* A process always carries its CSR port heap in shared memory on Windows 11. */
    ok(MmappedHeaps >= 1, "expected at least one heap in MEM_MAPPED memory, got %lu\n", MmappedHeaps);
}
