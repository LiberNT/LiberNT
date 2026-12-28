/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A boot partition that ends past the size the firmware reports for the disk is found and read
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include "../../../bootloader/lib/disk.c"
#include "../../../bootloader/lib/gpt.c"

#include <stdio.h>
#include <stdlib.h>

/* Hyper-V reports 3120 cylinders * 16 heads * 63 sectors for a disk of 1.5 GiB, and reads all of its sectors */
#define TEST_SECTOR     512
#define TEST_REPORTED   0x2FFD00ULL
#define TEST_SECTORS    0x300000ULL
#define TEST_START      0x20800UL
#define TEST_SIGNATURE  0xACC360F5UL
#define TEST_ENTRIES    128

static UCHAR TestHead[(2 + TEST_ENTRIES / 4) * TEST_SECTOR];
static const UCHAR TestDiskId[16] = {1, 2, 3}, TestPartitionId[16] = {4, 5, 6};
static struct { ULONGLONG Reported, Sectors; } TestDisks[2];
static ULONG TestDiskCount;
static int Checks, Failures;

#define CHECK(Condition, ...) \
    do { Checks++; if (!(Condition)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } } while (0)

static UCHAR TestByte(ULONGLONG Block)
{
    return (UCHAR)(Block * 31 + (Block >> 8) * 7 + 1);
}

BOOLEAN FwReadBlocks(PVOID Firmware, ULONGLONG Block, ULONG Count, PVOID Buffer)
{
    ULONGLONG Sectors = TestDisks[(PUCHAR)Firmware - TestHead].Sectors;
    PUCHAR Output = Buffer;

    if (Block >= Sectors || Count > Sectors - Block)
        return FALSE;
    for (; Count != 0; Count--, Block++, Output += TEST_SECTOR)
    {
        if (Block < sizeof(TestHead) / TEST_SECTOR)
            memcpy(Output, TestHead + Block * TEST_SECTOR, TEST_SECTOR);
        else
            memset(Output, TestByte(Block), TEST_SECTOR);
    }
    return TRUE;
}

BOOLEAN FwWriteBlocks(PVOID Firmware, ULONGLONG Block, ULONG Count, PVOID Buffer)
{
    UNREFERENCED_PARAMETER(Firmware);
    UNREFERENCED_PARAMETER(Block);
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Buffer);
    return FALSE;
}

BOOLEAN FwGetDisk(ULONG Index, PDK_DEVICE Disk)
{
    if (Index >= TestDiskCount)
        return FALSE;
    memset(Disk, 0, sizeof(*Disk));
    Disk->Firmware = TestHead + Index;
    Disk->Length = TestDisks[Index].Reported * TEST_SECTOR;
    Disk->BlockSize = TEST_SECTOR;
    return TRUE;
}

PVOID FwAllocate(SIZE_T Size) { return malloc(Size); }
VOID FwFree(PVOID Memory) { free(Memory); }
PVOID FwAllocatePages(SIZE_T Size) { return malloc(Size); }
BOOLEAN FwFlushBlocks(PVOID Firmware) { UNREFERENCED_PARAMETER(Firmware); return TRUE; }
BOOLEAN FwBufferAligned(PVOID Firmware, PVOID Buffer) { UNREFERENCED_PARAMETER(Firmware); UNREFERENCED_PARAMETER(Buffer); return TRUE; }
BOOLEAN FwRescanDisks(VOID) { return FALSE; }
BOOLEAN FwGetBootDiskIndex(PULONG Index) { *Index = 0; return TRUE; }
BOOLEAN FwGetBootDevice(PDK_DEVICE Device) { UNREFERENCED_PARAMETER(Device); return FALSE; }

BOOLEAN FwGetBootPartition(PULONG Number, PUCHAR Signature, PBOOLEAN IsGpt)
{
    UNREFERENCED_PARAMETER(Number);
    UNREFERENCED_PARAMETER(Signature);
    UNREFERENCED_PARAMETER(IsGpt);
    return FALSE;
}

ULONG RtlComputeCrc32(ULONG Initial, const VOID* Data, ULONG Length)
{
    const UCHAR* Bytes = Data;
    ULONG Crc = ~Initial, Bit;

    while (Length--)
    {
        Crc ^= *Bytes++;
        for (Bit = 0; Bit < 8; Bit++)
            Crc = (Crc >> 1) ^ ((Crc & 1) ? 0xEDB88320UL : 0);
    }
    return ~Crc;
}

static VOID Put(ULONG Offset, ULONGLONG Value, ULONG Size)
{
    memcpy(TestHead + Offset, &Value, Size);
}

static VOID TestMbr(ULONG Start, ULONG Length)
{
    memset(TestHead, 0, sizeof(TestHead));
    Put(DK_MBR_SIGNATURE_OFFSET, TEST_SIGNATURE, 4);
    Put(DK_MBR_MAGIC_OFFSET, 0xAA55, 2);
    Put(DK_MBR_TABLE_OFFSET + DK_MBR_TYPE_OFFSET, 7, 1);
    Put(DK_MBR_TABLE_OFFSET + DK_MBR_START_OFFSET, Start, 4);
    Put(DK_MBR_TABLE_OFFSET + DK_MBR_LENGTH_OFFSET, Length, 4);
}

static VOID TestGpt(ULONGLONG First, ULONGLONG Last)
{
    memset(TestHead, 0, sizeof(TestHead));
    memcpy(TestHead + 2 * TEST_SECTOR, TestDiskId, 16);
    memcpy(TestHead + 2 * TEST_SECTOR + GPT_ENTRY_ID_OFFSET, TestPartitionId, 16);
    Put(2 * TEST_SECTOR + GPT_ENTRY_FIRST_LBA_OFFSET, First, 8);
    Put(2 * TEST_SECTOR + GPT_ENTRY_LAST_LBA_OFFSET, Last, 8);

    memcpy(TestHead + TEST_SECTOR, GptSignature, 8);
    Put(TEST_SECTOR + GPT_HEADER_SIZE_OFFSET, GPT_HEADER_MIN_SIZE, 4);
    memcpy(TestHead + TEST_SECTOR + GPT_HEADER_DISK_ID_OFFSET, TestDiskId, 16);
    Put(TEST_SECTOR + GPT_HEADER_ENTRY_LBA_OFFSET, 2, 8);
    Put(TEST_SECTOR + GPT_HEADER_COUNT_OFFSET, TEST_ENTRIES, 4);
    Put(TEST_SECTOR + GPT_HEADER_ENTRY_SIZE_OFFSET, GPT_ENTRY_MIN_SIZE, 4);
    Put(TEST_SECTOR + GPT_HEADER_ENTRY_CRC_OFFSET,
        RtlComputeCrc32(0, TestHead + 2 * TEST_SECTOR, TEST_ENTRIES * GPT_ENTRY_MIN_SIZE), 4);
    Put(TEST_SECTOR + GPT_HEADER_CRC_OFFSET, RtlComputeCrc32(0, TestHead + TEST_SECTOR, GPT_HEADER_MIN_SIZE), 4);
}

static BOOLEAN TestOpen(BCD_DEVICE_TYPE Type, ULONGLONG Start, PDK_DEVICE Partition)
{
    BCD_DEVICE Device = {0};

    Device.Type = Type;
    Device.Signature = TEST_SIGNATURE;
    Device.PartitionOffset = Start * TEST_SECTOR;
    memcpy(Device.Disk, TestDiskId, 16);
    memcpy(Device.Partition, TestPartitionId, 16);

    /* The sectors that hold the partition table were read for the disk before */
    memset(DkCacheTags, 0, sizeof(DkCacheTags));
    memset(Partition, 0, sizeof(*Partition));
    return DkOpenBcdDevice(&Device, Partition);
}

static VOID TestSetDisk(ULONG Index, ULONGLONG Reported, ULONGLONG Sectors)
{
    TestDisks[Index].Reported = Reported;
    TestDisks[Index].Sectors = Sectors;
    TestDiskCount = Index + 1;
}

static VOID TestFound(BCD_DEVICE_TYPE Type, ULONGLONG Sectors, ULONG DiskIndex, const char* What)
{
    UCHAR Sector[TEST_SECTOR];
    DK_DEVICE Partition;

    if (!TestOpen(Type, TEST_START, &Partition))
    {
        CHECK(FALSE, "%s: the partition was not found", What);
        return;
    }
    CHECK(Partition.Offset == (ULONGLONG)TEST_START * TEST_SECTOR && Partition.Length == Sectors * TEST_SECTOR,
          "%s: offset %llu length %llu", What, (unsigned long long)Partition.Offset, (unsigned long long)Partition.Length);
    CHECK(Partition.PartitionNumber == 1 && Partition.DiskIndex == DiskIndex,
          "%s: disk %u partition %u", What, Partition.DiskIndex, Partition.PartitionNumber);
    CHECK(DkRead(&Partition, (Sectors - 1) * TEST_SECTOR, sizeof(Sector), Sector) &&
          Sector[0] == TestByte(TEST_START + Sectors - 1) && Sector[TEST_SECTOR - 1] == Sector[0],
          "%s: the last sector does not read back", What);
    CHECK(!DkRead(&Partition, Sectors * TEST_SECTOR, sizeof(Sector), Sector), "%s: read past the partition", What);
}

int main(void)
{
    DK_DEVICE Partition;
    ULONG Pass;

    for (Pass = 0; Pass < 2; Pass++)
    {
        TestSetDisk(0, Pass ? TEST_REPORTED : TEST_SECTORS, TEST_SECTORS);
        TestMbr(TEST_START, TEST_SECTORS - TEST_START);
        TestFound(BcdDeviceMbrPartition, TEST_SECTORS - TEST_START, 0, Pass ? "MBR, short size" : "MBR, right size");
        TestGpt(TEST_START, TEST_SECTORS - 34);
        TestFound(BcdDeviceGptPartition, TEST_SECTORS - 33 - TEST_START, 0, Pass ? "GPT, short size" : "GPT, right size");

        TestMbr(TEST_START, 0);
        CHECK(!TestOpen(BcdDeviceMbrPartition, TEST_START, &Partition), "an empty MBR partition was found");
        TestMbr(TEST_START, 100);
        CHECK(!TestOpen(BcdDeviceMbrPartition, TEST_START + 1, &Partition), "an MBR partition was found at another offset");
        TestGpt(TEST_START, TEST_START - 1);
        CHECK(!TestOpen(BcdDeviceGptPartition, 0, &Partition), "a GPT partition that ends before it starts was found");
        TestGpt(TEST_START, MAXULONGLONG);
        CHECK(!TestOpen(BcdDeviceGptPartition, 0, &Partition), "a GPT partition whose end has no byte offset was found");
        TestGpt(TEST_START, MAXULONGLONG / TEST_SECTOR);
        CHECK(!TestOpen(BcdDeviceGptPartition, 0, &Partition), "a GPT partition whose end is one sector too far was found");
    }

    /* The sectors around the last one may not exist */
    TestSetDisk(0, TEST_REPORTED, TEST_SECTORS - 3);
    TestMbr(TEST_START, TEST_SECTORS - 3 - TEST_START);
    TestFound(BcdDeviceMbrPartition, TEST_SECTORS - 3 - TEST_START, 0, "MBR, end of the disk");
    TestGpt(TEST_START, TEST_SECTORS - 4);
    TestFound(BcdDeviceGptPartition, TEST_SECTORS - 3 - TEST_START, 0, "GPT, end of the disk");

    /* The boot disk is a copy of the second disk, but it really is as short as the firmware reports */
    for (Pass = 0; Pass < 2; Pass++)
    {
        TestSetDisk(0, TEST_REPORTED, TEST_REPORTED);
        TestMbr(TEST_START, TEST_SECTORS - TEST_START);
        CHECK(!TestOpen(BcdDeviceMbrPartition, TEST_START, &Partition), "an MBR partition was found on a disk that is too short");
        TestSetDisk(1, Pass ? TEST_REPORTED : TEST_SECTORS, TEST_SECTORS);
        TestFound(BcdDeviceMbrPartition, TEST_SECTORS - TEST_START, 1, Pass ? "MBR, copy, short size" : "MBR, copy");

        TestSetDisk(0, TEST_REPORTED, TEST_REPORTED);
        TestGpt(TEST_START, TEST_SECTORS - 34);
        CHECK(!TestOpen(BcdDeviceGptPartition, 0, &Partition), "a GPT partition was found on a disk that is too short");
        TestSetDisk(1, Pass ? TEST_REPORTED : TEST_SECTORS, TEST_SECTORS);
        TestFound(BcdDeviceGptPartition, TEST_SECTORS - 33 - TEST_START, 1, Pass ? "GPT, copy, short size" : "GPT, copy");
    }

    free(DkCache);
    free(DkBounce);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
