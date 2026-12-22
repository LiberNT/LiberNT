/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A crash dump writes physically adjacent pages in transfers as large as the storage takes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ntos/kd64/kddump.c"
#include <hostrt.h>

#define FIRST_PAGE 0x100
#define RUN_PAGES 37
#define SECOND_RUN_PAGE 0x200
#define MAX_TRANSFER (16 * PAGE_SIZE)
#define TOTAL_PAGES (RUN_PAGES + 3)

static UCHAR HeaderPage[DUMP_HEADER64_SIZE];
static UCHAR RetrievalBuffer[sizeof(RETRIEVAL_POINTERS_BUFFER)];
static ULONG DataWrites, LargestWrite, OversizedWrites, OutOfOrder;
static ULONG64 NextDataOffset, NextPhysical;
static ULONG PagesSeen;

NTSTATUS NTAPI KeInitializeCrashDumpHeader(ULONG Type, ULONG Flags, PVOID Buffer, ULONG BufferSize, PULONG BufferNeeded)
{
    PDUMP_HEADER64 Header = Buffer;

    RtlZeroMemory(Header, BufferSize);
    Header->ValidDump = 1;
    Header->DumpType = DUMP_TYPE_FULL;
    Header->PhysicalMemoryBlock.NumberOfRuns = 2;
    Header->PhysicalMemoryBlock.NumberOfPages = TOTAL_PAGES;
    Header->PhysicalMemoryBlock.Run[0].BasePage = FIRST_PAGE;
    Header->PhysicalMemoryBlock.Run[0].PageCount = RUN_PAGES;
    Header->PhysicalMemoryBlock.Run[1].BasePage = SECOND_RUN_PAGE;
    Header->PhysicalMemoryBlock.Run[1].PageCount = TOTAL_PAGES - RUN_PAGES;
    Header->RequiredDumpSpace.QuadPart = DUMP_HEADER64_SIZE + ((ULONG64)TOTAL_PAGES << PAGE_SHIFT);
    *BufferNeeded = DUMP_HEADER64_SIZE;
    return STATUS_SUCCESS;
}

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...)
{
    return 0;
}

BOOLEAN NTAPI InbvDisplayString(PCSTR String)
{
    return TRUE;
}

NTSTATUS NTAPI KdpWriteBootLogAtCrash(struct _ROS_STORAGE_DUMP_INTERFACE *Storage, PFILE_OBJECT DumpFileObject)
{
    return STATUS_NOT_FOUND;
}

BOOLEAN NTAPI KdBugCheckBreakInPending(VOID)
{
    return FALSE;
}

BOOLEAN KdpExternalDebugger(VOID)
{
    return FALSE;
}

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

static NTSTATUS NTAPI Prepare(PVOID Context)
{
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Flush(PVOID Context)
{
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Write(PVOID Context, ULONG64 DiskByteOffset, PHYSICAL_ADDRESS Buffer, ULONG Length)
{
    if (DiskByteOffset < DUMP_HEADER64_SIZE)
        return STATUS_SUCCESS;

    DataWrites++;
    LargestWrite = max(LargestWrite, Length);
    if (Length > MAX_TRANSFER)
        OversizedWrites++;
    if (DiskByteOffset != NextDataOffset || (NextPhysical != 0 && (ULONG64)Buffer.QuadPart != NextPhysical && PagesSeen != RUN_PAGES))
        OutOfOrder++;
    NextDataOffset = DiskByteOffset + Length;
    PagesSeen += Length / PAGE_SIZE;
    NextPhysical = (ULONG64)Buffer.QuadPart + Length;
    return STATUS_SUCCESS;
}

int main(void)
{
    PRETRIEVAL_POINTERS_BUFFER Retrieval = (PRETRIEVAL_POINTERS_BUFFER)RetrievalBuffer;
    NTSTATUS Status;

    Retrieval->ExtentCount = 1;
    Retrieval->StartingVcn.QuadPart = 0;
    Retrieval->Extents[0].NextVcn.QuadPart = 1024;
    Retrieval->Extents[0].Lcn.QuadPart = 0;

    KdpCrashDumpState.Header = (PDUMP_HEADER64)HeaderPage;
    KdpCrashDumpState.RetrievalPointers = Retrieval;
    KdpCrashDumpState.ClusterSize = PAGE_SIZE;
    KdpCrashDumpState.Capacity.QuadPart = 1024 * PAGE_SIZE;
    KdpCrashDumpState.DumpType = DUMP_TYPE_FULL;
    KdpCrashDumpState.Storage.Version = ROS_STORAGE_DUMP_INTERFACE_VERSION;
    KdpCrashDumpState.Storage.Size = sizeof(KdpCrashDumpState.Storage);
    KdpCrashDumpState.Storage.Context = &KdpCrashDumpState;
    KdpCrashDumpState.Storage.BytesPerSector = 512;
    KdpCrashDumpState.Storage.MaximumTransferLength = MAX_TRANSFER;
    KdpCrashDumpState.Storage.Prepare = Prepare;
    KdpCrashDumpState.Storage.WriteRoutine = Write;
    KdpCrashDumpState.Storage.Flush = Flush;
    KdpCrashDumpState.Initialized = TRUE;
    NextDataOffset = DUMP_HEADER64_SIZE;

    Status = KdpWriteCrashDump();
    HOST_CHECK_MSG(NT_SUCCESS(Status), "the dump failed: 0x%08x", Status);
    HOST_CHECK_MSG(PagesSeen == TOTAL_PAGES, "%u of %u pages were written", PagesSeen, TOTAL_PAGES);
    HOST_CHECK_MSG(OversizedWrites == 0, "%u writes were larger than the storage takes", OversizedWrites);
    HOST_CHECK_MSG(OutOfOrder == 0, "%u writes left a gap in the dump or in physical memory", OutOfOrder);
    HOST_CHECK_MSG(LargestWrite == MAX_TRANSFER, "the largest write was %u bytes", LargestWrite);
    HOST_CHECK_MSG(DataWrites == 4, "%u pages took %u writes", TOTAL_PAGES, DataWrites);
    return HOST_CHECK_DONE();
}
