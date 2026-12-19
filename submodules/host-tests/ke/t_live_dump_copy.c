/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A live dump writes copies of physical pages, never a mapping of the pages themselves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/kd64/kddump.c"
#include <hostrt.h>

static UCHAR Ram[4 * PAGE_SIZE];
static UCHAR Written[4 * PAGE_SIZE];
static PVOID WrittenFrom;
static ULONG WrittenLength, Mapped;

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS PhysicalAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType)
{
    (void)NumberOfBytes; (void)CacheType;
    Mapped++;
    return Ram + PhysicalAddress.QuadPart;
}

NTSTATUS NTAPI MmCopyMemory(PVOID TargetAddress, MM_COPY_ADDRESS SourceAddress, SIZE_T NumberOfBytes, ULONG Flags, PSIZE_T NumberOfBytesTransferred)
{
    if (Flags != MM_COPY_MEMORY_PHYSICAL)
    {
        *NumberOfBytesTransferred = 0;
        return STATUS_INVALID_PARAMETER_4;
    }
    RtlCopyMemory(TargetAddress, Ram + SourceAddress.PhysicalAddress.QuadPart, NumberOfBytes);
    *NumberOfBytesTransferred = NumberOfBytes;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClearEvent(HANDLE EventHandle) { (void)EventHandle; return STATUS_SUCCESS; }

NTSTATUS NTAPI ZwWriteFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE ApcRoutine, PVOID ApcContext, PIO_STATUS_BLOCK IoStatusBlock,
                           PVOID Buffer, ULONG Length, PLARGE_INTEGER ByteOffset, PULONG Key)
{
    (void)FileHandle; (void)Event; (void)ApcRoutine; (void)ApcContext; (void)Key;
    WrittenFrom = Buffer;
    WrittenLength = Length;
    RtlCopyMemory(Written + ByteOffset->QuadPart, Buffer, Length);
    IoStatusBlock->Status = STATUS_SUCCESS;
    IoStatusBlock->Information = Length;
    return STATUS_SUCCESS;
}

int main(void)
{
    static UCHAR Buffer[2 * PAGE_SIZE];
    LARGE_INTEGER Offset;
    PHYSICAL_ADDRESS Address;
    ULONG i;

    for (i = 0; i < sizeof(Ram); i++)
        Ram[i] = (UCHAR)(i * 7 + 3);
    Offset.QuadPart = 0;
    Address.QuadPart = PAGE_SIZE;
    HOST_CHECK_MSG(NT_SUCCESS(KdpWritePhysicalPages(NULL, NULL, Address, 2 * PAGE_SIZE, Buffer, &Offset)), "the write of two pages failed");
    HOST_CHECK_MSG(WrittenFrom != (PVOID)(Ram + PAGE_SIZE) && !Mapped, "the dump file write was given a mapping of the physical pages");
    HOST_CHECK_MSG(WrittenFrom == (PVOID)Buffer, "the dump file write did not come from the caller's buffer");
    HOST_CHECK_MSG(WrittenLength == 2 * PAGE_SIZE && !memcmp(Written, Ram + PAGE_SIZE, 2 * PAGE_SIZE), "the written bytes are not those of the physical pages");
    HOST_CHECK_MSG(Offset.QuadPart == 2 * PAGE_SIZE, "the file offset did not advance by the written length");
    return HOST_CHECK_DONE();
}
