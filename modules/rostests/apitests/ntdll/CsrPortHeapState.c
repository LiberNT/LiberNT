/*
 * PROJECT:     LiberNT api tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Pins the memory state of the CSR port heap shared section
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 *
 * The CSR port heap lives in a pagefile-backed section shared with csrss,
 * so it sits in MEM_MAPPED memory.  On Windows 11 every page of that memory
 * is committed in every process and the allocation spans exactly 64 KB
 * (black-box verified on a console process).  Besides being the reference
 * behavior, this is what error-checking tooling such as Dr. Memory relies
 * on when it reuses the committed slack of pre-existing shared-memory
 * heaps for its own bookkeeping.
 *
 * The heap is identified directly rather than by walking every process
 * heap: a capture buffer is always allocated from the CSR port heap, so
 * the allocation base of the capture buffer pointer selects exactly the
 * view under test and nothing else.
 */

#include "precomp.h"

/* ntdll CSR client API, not in the NDK headers */
PVOID
NTAPI
CsrAllocateCaptureBuffer(
    _In_ ULONG ArgumentCount,
    _In_ ULONG BufferSize);

VOID
NTAPI
CsrFreeCaptureBuffer(
    _In_ PVOID CaptureBuffer);

#define CSR_PORT_HEAP_PAGES 16 /* 64 KB, the Windows 11 extent */

START_TEST(CsrPortHeapState)
{
    PVOID CaptureBuffer;
    MEMORY_BASIC_INFORMATION mbi;
    SIZE_T retlen;
    NTSTATUS Status;
    ULONG_PTR AllocBase;
    ULONG_PTR Address;
    ULONG CommittedPages = 0, ReservedPages = 0, OtherPages = 0;
    ULONG TotalPages = 0;
    BOOLEAN QueryFailed = FALSE;

    /* Allocate a capture buffer: it always comes from the CSR port heap. */
    CaptureBuffer = CsrAllocateCaptureBuffer(1, 16);
    ok(CaptureBuffer != NULL, "CsrAllocateCaptureBuffer returned NULL\n");
    if (CaptureBuffer == NULL)
    {
        skip("no capture buffer, cannot identify the CSR port heap\n");
        return;
    }

    /* The buffer's allocation base is the base of the CSR port heap view. */
    Status = NtQueryVirtualMemory(NtCurrentProcess(),
                                  CaptureBuffer,
                                  MemoryBasicInformation,
                                  &mbi,
                                  sizeof(mbi),
                                  &retlen);
    ok(NT_SUCCESS(Status), "NtQueryVirtualMemory(capture buffer) failed: 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
    {
        CsrFreeCaptureBuffer(CaptureBuffer);
        return;
    }

    ok(mbi.Type == MEM_MAPPED,
       "CSR port heap memory type is 0x%lx, expected MEM_MAPPED\n", mbi.Type);
    AllocBase = (ULONG_PTR)mbi.AllocationBase;

    /*
     * Walk the whole allocation page by page.  A query error inside the
     * walk is a test failure, not an end condition: the allocation is
     * bounded by its allocation base changing, not by a failing query.
     */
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
        if (!NT_SUCCESS(Status))
        {
            QueryFailed = TRUE;
            break;
        }
        if ((ULONG_PTR)pageinfo.AllocationBase != AllocBase)
            break;

        if (pageinfo.State == MEM_COMMIT)
            CommittedPages++;
        else if (pageinfo.State == MEM_RESERVE)
            ReservedPages++;
        else
            OtherPages++;
    }

    trace("CSR port heap view at %p: %lu pages total, %lu committed, %lu reserved, %lu other\n",
          (PVOID)AllocBase, TotalPages, CommittedPages, ReservedPages, OtherPages);

    ok(!QueryFailed,
       "NtQueryVirtualMemory failed inside the walk at page %lu (%p): 0x%lx\n",
       TotalPages, (PVOID)Address, Status);

    /* Windows 11 spans exactly 64 KB and commits every page of it. */
    ok(TotalPages == CSR_PORT_HEAP_PAGES,
       "CSR port heap extent is %lu pages, expected %u (64 KB)\n",
       TotalPages, CSR_PORT_HEAP_PAGES);
    ok(ReservedPages == 0,
       "CSR port heap has %lu of %lu pages still reserved\n",
       ReservedPages, TotalPages);
    ok(CommittedPages == TotalPages && TotalPages > 0,
       "CSR port heap: %lu of %lu pages committed\n",
       CommittedPages, TotalPages);

    CsrFreeCaptureBuffer(CaptureBuffer);
}
