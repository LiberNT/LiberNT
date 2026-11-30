/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Crash dump header physical-memory descriptor parity probe
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <kmt_test.h>
#include <libernt/dump.h>

#define TAG_KCDH 'HdcK'

START_TEST(KeCrashDumpHeader)
{
    PUCHAR Buffer;
    PDUMP_HEADER64 Header;
    PPHYSICAL_MEMORY_RANGE Ranges;
    ULONG BufferNeeded = 0;
    ULONG Runs;
    ULONG Capacity;
    ULONG Index;
    NTSTATUS Status;
    ULONG64 Pages = 0;
    ULONG64 LastEnd = 0;

    Buffer = ExAllocatePoolWithTag(NonPagedPool, DUMP_HEADER64_SIZE, TAG_KCDH);
    ok(Buffer != NULL, "ExAllocatePoolWithTag failed\n");
    if (skip(Buffer != NULL, "No buffer\n"))
        return;

    Status = KeInitializeCrashDumpHeader(DUMP_TYPE_FULL, 0, Buffer, DUMP_HEADER64_SIZE, &BufferNeeded);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(BufferNeeded, DUMP_HEADER64_SIZE);

    Header = (PDUMP_HEADER64)Buffer;
    ok_eq_ulong(Header->Signature, DUMP_SIGNATURE64);
    ok_eq_ulong(Header->ValidDump, DUMP_VALID_DUMP64);
    ok_eq_ulong(Header->DumpType, DUMP_TYPE_FULL);

    Runs = Header->PhysicalMemoryBlock.NumberOfRuns;
    Capacity = (DUMP_PHYSICAL_MEMORY_BLOCK_SIZE64 -
                FIELD_OFFSET(DUMP_PHYSICAL_MEMORY_DESCRIPTOR64, Run)) / sizeof(DUMP_PHYSICAL_MEMORY_RUN64);
    trace("physical memory block: %lu runs, %I64u pages, capacity %lu\n",
          Runs, Header->PhysicalMemoryBlock.NumberOfPages, Capacity);

    ok(Runs > 0, "PhysicalMemoryBlock has no runs\n");
    ok(Runs <= Capacity, "PhysicalMemoryBlock has %lu runs, capacity %lu\n", Runs, Capacity);
    ok(Header->PhysicalMemoryBlock.NumberOfPages > 0, "PhysicalMemoryBlock has no pages\n");

    for (Index = 0; Index < Runs && Index < Capacity; Index++)
    {
        DUMP_PHYSICAL_MEMORY_RUN64 Run = Header->PhysicalMemoryBlock.Run[Index];

        trace("run %lu: base %I64x pages %I64x\n", Index, Run.BasePage, Run.PageCount);
        ok(Run.PageCount > 0, "Run %lu has no pages\n", Index);
        ok(Run.BasePage >= LastEnd, "Run %lu overlaps or precedes the previous run\n", Index);
        Pages += Run.PageCount;
        LastEnd = Run.BasePage + Run.PageCount;
    }

    ok_eq_ulonglong(Pages, Header->PhysicalMemoryBlock.NumberOfPages);
    trace("RequiredDumpSpace %I64x\n", Header->RequiredDumpSpace.QuadPart);

    Ranges = MmGetPhysicalMemoryRanges();
    ok(Ranges != NULL, "MmGetPhysicalMemoryRanges failed\n");
    if (Ranges != NULL)
    {
        ULONG RangeCount = 0;

        while (Ranges[RangeCount].NumberOfBytes.QuadPart != 0)
            RangeCount++;

        trace("MmGetPhysicalMemoryRanges: %lu ranges\n", RangeCount);
        ok_eq_ulong(Runs, min(RangeCount, Capacity));
        for (Index = 0; Index < Runs && Index < RangeCount && Index < Capacity; Index++)
        {
            ok_eq_ulonglong(Header->PhysicalMemoryBlock.Run[Index].BasePage,
                            (ULONG64)Ranges[Index].BaseAddress.QuadPart >> PAGE_SHIFT);
            ok_eq_ulonglong(Header->PhysicalMemoryBlock.Run[Index].PageCount,
                            (ULONG64)Ranges[Index].NumberOfBytes.QuadPart >> PAGE_SHIFT);
        }

        ExFreePool(Ranges);
    }

    ExFreePoolWithTag(Buffer, TAG_KCDH);
}
