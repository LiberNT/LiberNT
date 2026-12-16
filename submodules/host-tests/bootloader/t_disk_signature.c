/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The boot disk gets its own signature and still boots from a store with the built-in one
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul.i@gmail.com>
 */

#include <bl.h>

#include <stdio.h>
#include <stdlib.h>

#define _Out_writes_(Count)
#define _In_reads_opt_(Count)
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define RtlEqualMemory(First, Second, Length) (memcmp((First), (Second), (Length)) == 0)
#define FW_ENTROPY_SIZE 32

typedef enum _BCD_DEVICE_TYPE
{
    BcdDeviceBoot,
    BcdDeviceGptPartition,
    BcdDeviceMbrPartition
} BCD_DEVICE_TYPE;

typedef struct _BCD_DEVICE
{
    BCD_DEVICE_TYPE Type;
    UCHAR Partition[16];
    UCHAR Disk[16];
    ULONGLONG PartitionOffset;
    ULONG Signature;
} BCD_DEVICE, *PBCD_DEVICE;

PVOID FwAllocatePages(SIZE_T Size);
BOOLEAN FwFlushBlocks(PVOID Firmware);
BOOLEAN FwBufferAligned(PVOID Firmware, PVOID Buffer);
BOOLEAN FwGetBootDiskIndex(PULONG Index);
BOOLEAN FwGetBootDevice(PDK_DEVICE Device);
BOOLEAN FwGetBootPartition(PULONG Number, PUCHAR Signature, PBOOLEAN IsGpt);
BOOLEAN FwRescanDisks(void);
VOID FwGetEntropy(PUCHAR Entropy);
BOOLEAN GptFindPartition(PDK_DEVICE Disk, const UCHAR* DiskId, const UCHAR* PartitionId, PDK_DEVICE Partition);
BOOLEAN DkLocateBootPartition(PDK_DEVICE Partition);

#include "../../../bootloader/lib/disk.c"
#include "../../../bootloader/lib/sha256.c"

#define TEST_SECTORS    4096
#define TEST_START      2048
#define TEST_OFFSET     (TEST_START * 512ULL)
#define OTHER_SIGNATURE 0x5A17C3E9

static UCHAR Disks[2][TEST_SECTORS * 512];
static ULONG DiskCount, BootDisk, Writes;
static ULONG TestBlockSize;
static BOOLEAN WritesFail;
static UCHAR EntropySeed;
static ULONG FirmwareSignature;
static int Failures;

#define CHECK(Condition, ...) \
    do { if (!(Condition)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } } while (0)

PVOID FwAllocatePages(SIZE_T Size) { return malloc(Size); }
BOOLEAN FwFlushBlocks(PVOID Firmware) { return TRUE; }
BOOLEAN FwBufferAligned(PVOID Firmware, PVOID Buffer) { return TRUE; }
BOOLEAN FwRescanDisks(void) { return FALSE; }
VOID FwGetEntropy(PUCHAR Entropy) { memset(Entropy, EntropySeed, FW_ENTROPY_SIZE); }

BOOLEAN FwGetDisk(ULONG Index, PDK_DEVICE Disk)
{
    if (Index >= DiskCount)
        return FALSE;
    memset(Disk, 0, sizeof(*Disk));
    Disk->Firmware = Disks[Index];
    Disk->Length = sizeof(Disks[Index]);
    Disk->BlockSize = TestBlockSize;
    Disk->DiskIndex = Index;
    return TRUE;
}

BOOLEAN FwReadBlocks(PVOID Firmware, ULONGLONG Block, ULONG Count, PVOID Buffer)
{
    memcpy(Buffer, (UCHAR*)Firmware + Block * TestBlockSize, (SIZE_T)Count * TestBlockSize);
    return TRUE;
}

BOOLEAN FwWriteBlocks(PVOID Firmware, ULONGLONG Block, ULONG Count, PVOID Buffer)
{
    Writes++;
    if (WritesFail)
        return FALSE;
    memcpy((UCHAR*)Firmware + Block * TestBlockSize, Buffer, (SIZE_T)Count * TestBlockSize);
    return TRUE;
}

BOOLEAN FwGetBootDiskIndex(PULONG Index)
{
    *Index = BootDisk;
    return BootDisk != MAXULONG;
}

BOOLEAN FwGetBootDevice(PDK_DEVICE Device)
{
    return FwGetDisk(BootDisk, Device);
}

BOOLEAN FwGetBootPartition(PULONG Number, PUCHAR Signature, PBOOLEAN IsGpt)
{
    memset(Signature, 0, 16);
    memcpy(Signature, &FirmwareSignature, sizeof(FirmwareSignature));
    *Number = 1;
    *IsGpt = FALSE;
    return TRUE;
}

BOOLEAN GptFindPartition(PDK_DEVICE Disk, const UCHAR* DiskId, const UCHAR* PartitionId, PDK_DEVICE Partition)
{
    return FALSE;
}

static ULONG TestSignature(ULONG Index)
{
    return LeUlong(Disks[Index] + 0x1B8);
}

static void TestDisk(ULONG Index, ULONG Signature, UCHAR Type)
{
    ULONG Start = TEST_START * 512 / TestBlockSize, Length = 1024 * 512 / TestBlockSize, i;
    UCHAR* Sector = Disks[Index];

    for (i = 0; i < sizeof(Disks[Index]); i++)
        Sector[i] = (UCHAR)(i * 7 + Index);
    memset(Sector + 0x1BE, 0, 64);
    memcpy(Sector + 0x1B8, &Signature, 4);
    Sector[0x1BE + 4] = Type;
    memcpy(Sector + 0x1BE + 8, &Start, 4);
    memcpy(Sector + 0x1BE + 12, &Length, 4);
    Sector[0x1FE] = 0x55;
    Sector[0x1FF] = 0xAA;
}

static void TestReset(ULONG First, ULONG Second)
{
    DiskCount = 2;
    BootDisk = 0;
    Writes = 0;
    WritesFail = FALSE;
    EntropySeed = 1;
    FirmwareSignature = First;
    memset(DkCacheTags, 0, sizeof(DkCacheTags));
    TestDisk(0, First, 7);
    TestDisk(1, Second, 7);
}

static BOOLEAN TestOpen(ULONG Signature, PDK_DEVICE Device)
{
    BCD_DEVICE BcdDevice = {BcdDeviceMbrPartition};

    BcdDevice.PartitionOffset = TEST_OFFSET;
    BcdDevice.Signature = Signature;
    return DkOpenBcdDevice(&BcdDevice, Device);
}

static void TestResolve(void)
{
    DK_DEVICE Device;

    TestReset(OTHER_SIGNATURE, LIBERNT_STANDARD_SIGNATURE);
    CHECK(TestOpen(LIBERNT_STANDARD_SIGNATURE, &Device) && Device.DiskIndex == 0 && Device.PartitionNumber == 1,
          "the built-in signature does not name the boot disk");
    CHECK(TestOpen(OTHER_SIGNATURE, &Device) && Device.DiskIndex == 0, "the boot disk's own signature is not found");
    CHECK(!TestOpen(0x11111111, &Device), "an unknown signature is found");

    Disks[0][0x1BE + 8] ^= 1;
    memset(DkCacheTags, 0, sizeof(DkCacheTags));
    CHECK(TestOpen(LIBERNT_STANDARD_SIGNATURE, &Device) && Device.DiskIndex == 1,
          "a disk that has the built-in signature is not found when the boot disk has no such partition");

    TestReset(OTHER_SIGNATURE, 0x22222222);
    BootDisk = 1;
    FirmwareSignature = 0x22222222;
    CHECK(TestOpen(LIBERNT_STANDARD_SIGNATURE, &Device) && Device.DiskIndex == 1,
          "the built-in signature names a disk other than the boot disk");

    TestReset(OTHER_SIGNATURE, LIBERNT_STANDARD_SIGNATURE);
    BootDisk = MAXULONG;
    CHECK(TestOpen(LIBERNT_STANDARD_SIGNATURE, &Device) && Device.DiskIndex == 1,
          "without a known boot disk the built-in signature is not matched exactly");

    TestReset(OTHER_SIGNATURE, 0x22222222);
    FirmwareSignature = LIBERNT_STANDARD_SIGNATURE;
    CHECK(DkLocateBootPartition(&Device) && Device.DiskIndex == 0 && Device.PartitionNumber == 1,
          "the boot partition is lost while the firmware still has the old signature");
    FirmwareSignature = 0x33333333;
    CHECK(!DkLocateBootPartition(&Device), "an unrelated firmware signature matches the boot disk");
}

static void TestUnique(void)
{
    static UCHAR Before[sizeof(Disks[0])];
    DK_DEVICE Device;
    ULONG First;

    TestReset(LIBERNT_STANDARD_SIGNATURE, LIBERNT_STANDARD_SIGNATURE);
    memcpy(Before, Disks[0], sizeof(Before));
    CHECK(DkMakeBootDiskUnique(), "the built-in signature is not replaced");
    First = TestSignature(0);
    CHECK(First != 0 && First != LIBERNT_STANDARD_SIGNATURE, "new signature %08x", First);
    CHECK(TestSignature(1) == LIBERNT_STANDARD_SIGNATURE, "the second disk was changed");
    CHECK(!memcmp(Disks[0], Before, 0x1B8) && !memcmp(Disks[0] + 0x1BC, Before + 0x1BC, sizeof(Before) - 0x1BC),
          "bytes beside the signature were changed");
    CHECK(TestOpen(LIBERNT_STANDARD_SIGNATURE, &Device) && Device.DiskIndex == 0, "the store no longer finds the boot disk");
    CHECK(DkLocateBootPartition(&Device) && Device.DiskIndex == 0, "the boot partition is lost after the change");

    Writes = 0;
    EntropySeed = 2;
    CHECK(!DkMakeBootDiskUnique() && Writes == 0 && TestSignature(0) == First, "the second start changes the signature again");

    TestReset(LIBERNT_STANDARD_SIGNATURE, First);
    CHECK(DkMakeBootDiskUnique() && TestSignature(0) != First && TestSignature(0) != LIBERNT_STANDARD_SIGNATURE,
          "the new signature belongs to another disk");

    TestReset(LIBERNT_STANDARD_SIGNATURE, OTHER_SIGNATURE);
    EntropySeed = 2;
    CHECK(DkMakeBootDiskUnique() && TestSignature(0) != First, "other entropy gives the same signature");

    TestReset(LIBERNT_STANDARD_SIGNATURE, OTHER_SIGNATURE);
    WritesFail = TRUE;
    CHECK(!DkMakeBootDiskUnique() && TestSignature(0) == LIBERNT_STANDARD_SIGNATURE, "a failed write is not reported");
    CHECK(TestOpen(LIBERNT_STANDARD_SIGNATURE, &Device) && Device.DiskIndex == 0, "a read-only boot disk does not boot");

    TestReset(LIBERNT_STANDARD_SIGNATURE, OTHER_SIGNATURE);
    TestDisk(0, LIBERNT_STANDARD_SIGNATURE, 0xEE);
    CHECK(!DkMakeBootDiskUnique() && Writes == 0, "a GPT disk is written");

    TestReset(OTHER_SIGNATURE, LIBERNT_STANDARD_SIGNATURE);
    CHECK(!DkMakeBootDiskUnique() && Writes == 0, "a disk with its own signature is written");

    TestReset(LIBERNT_STANDARD_SIGNATURE, OTHER_SIGNATURE);
    Disks[0][0x1FF] = 0;
    CHECK(!DkMakeBootDiskUnique() && Writes == 0, "a disk without an MBR is written");

    TestReset(LIBERNT_STANDARD_SIGNATURE, OTHER_SIGNATURE);
    BootDisk = MAXULONG;
    CHECK(!DkMakeBootDiskUnique() && Writes == 0, "an unknown boot disk is written");
}

int main(void)
{
    static const ULONG BlockSizes[] = {512, 4096};
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(BlockSizes); i++)
    {
        TestBlockSize = BlockSizes[i];
        TestResolve();
        TestUnique();
    }

    if (Failures == 0)
        printf("disk signature: all checks passed\n");
    return Failures != 0;
}
