/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PC/AT BIOS disk access reads and writes a drive without the INT 13h extensions through CHS addressing
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "../../../bootloader/bios/disk.c"

#include <stdio.h>
#include <stdlib.h>

#define TEST_DRIVE      0x80
#define TEST_CYLINDERS  40
#define TEST_HEADS      16
#define TEST_SPT        63
#define TEST_SECTORS    (TEST_CYLINDERS * TEST_HEADS * TEST_SPT)

UCHAR BiosHostTransfer[BIOS_TRANSFER_SIZE];
PBIOS_STARTUP_INFO BiosStartup;
PBIOS_APPLICATION_PARAMETERS BiosParameters;

static UCHAR* TestDisk;
static BOOLEAN TestExtensions, TestSilentEnd;
static ULONG TestReported = TEST_SECTORS;
static ULONG TestExtendedCalls, TestChsCalls, TestFailNext;
static int Failures;

#define CHECK(Condition, ...) \
    do { if (!(Condition)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } } while (0)

static UCHAR* TestReal(USHORT Segment, ULONG Offset)
{
    ULONG Linear = ((ULONG)Segment << 4) + (Offset & 0xFFFF);

    assert(Linear >= BIOS_REAL_TRANSFER_BASE && Linear < BIOS_REAL_TRANSFER_BASE + BIOS_TRANSFER_SIZE);
    return BiosHostTransfer + (Linear - BIOS_REAL_TRANSFER_BASE);
}

USHORT BiosSegment(const VOID* Address)
{
    return (USHORT)((BIOS_REAL_TRANSFER_BASE + ((const UCHAR*)Address - BiosHostTransfer)) >> 4);
}

USHORT BiosOffset(const VOID* Address)
{
    return (USHORT)((BIOS_REAL_TRANSFER_BASE + ((const UCHAR*)Address - BiosHostTransfer)) & 0xF);
}

static VOID TestFail(PBIOS_REGISTERS Registers, UCHAR Status)
{
    Registers->Eax = (Registers->Eax & ~0xFF00U) | ((ULONG)Status << 8);
    Registers->Eflags |= BIOS_CARRY_FLAG;
}

VOID BiosCall(UCHAR Interrupt, PBIOS_REGISTERS Registers)
{
    UCHAR Function = (UCHAR)(Registers->Eax >> 8);
    ULONG Cylinder, Head, Sector, Count;
    ULONGLONG Block;
    UCHAR* Packet;
    UCHAR* Data;

    assert(Interrupt == 0x13);
    Registers->Eflags &= ~BIOS_CARRY_FLAG;

    if ((Registers->Edx & 0xFF) != TEST_DRIVE)
    {
        TestFail(Registers, 0x01);
        return;
    }

    switch (Function)
    {
        case 0x00:
            Registers->Eax &= ~0xFF00U;
            return;

        case 0x08:
            Registers->Eax &= ~0xFF00U;
            Registers->Ecx = (((TEST_CYLINDERS - 1) & 0xFF) << 8) | (((TEST_CYLINDERS - 1) >> 2) & 0xC0) | TEST_SPT;
            Registers->Edx = ((TEST_HEADS - 1) << 8) | 1;
            return;

        case 0x02:
        case 0x03:
            TestChsCalls++;
            Count = Registers->Eax & 0xFF;
            Sector = Registers->Ecx & 0x3F;
            Cylinder = ((Registers->Ecx >> 8) & 0xFF) | ((Registers->Ecx & 0xC0) << 2);
            Head = (Registers->Edx >> 8) & 0xFF;
            if (TestFailNext != 0)
            {
                TestFailNext--;
                TestFail(Registers, 0x10);
                return;
            }
            if (Count == 0 || Sector == 0 || Sector + Count - 1 > TEST_SPT || Head >= TEST_HEADS || Cylinder >= TEST_CYLINDERS)
            {
                TestFail(Registers, 0x04);
                return;
            }
            Block = ((ULONGLONG)Cylinder * TEST_HEADS + Head) * TEST_SPT + Sector - 1;
            Data = TestReal(Registers->Es, Registers->Ebx);
            assert(Data + Count * BIOS_SECTOR <= BiosHostTransfer + BIOS_TRANSFER_SIZE);
            if (Function == 0x02)
                memcpy(Data, TestDisk + Block * BIOS_SECTOR, Count * BIOS_SECTOR);
            else
                memcpy(TestDisk + Block * BIOS_SECTOR, Data, Count * BIOS_SECTOR);
            Registers->Eax = Count;
            return;

        case 0x41:
            if (!TestExtensions)
                break;
            Registers->Eax = 0x3000;
            Registers->Ebx = 0xAA55;
            Registers->Ecx = 0x0001;
            return;

        case 0x48:
            if (!TestExtensions)
                break;
            Packet = TestReal(Registers->Ds, Registers->Esi);
            *(PULONGLONG)(Packet + 0x10) = TestReported;
            *(PUSHORT)(Packet + 0x18) = BIOS_SECTOR;
            Registers->Eax &= ~0xFF00U;
            return;

        case 0x42:
        case 0x43:
            if (!TestExtensions)
                break;
            TestExtendedCalls++;
            Packet = TestReal(Registers->Ds, Registers->Esi);
            Count = *(PUSHORT)(Packet + 2);
            Block = *(PULONGLONG)(Packet + 8);
            if (Block >= TEST_SECTORS || Count > TEST_SECTORS - Block)
            {
                if (TestSilentEnd)
                    Registers->Eax &= ~0xFF00U;
                else
                    TestFail(Registers, 0x04);
                return;
            }
            Data = TestReal(*(PUSHORT)(Packet + 6), *(PUSHORT)(Packet + 4));
            if (Function == 0x42)
                memcpy(Data, TestDisk + Block * BIOS_SECTOR, Count * BIOS_SECTOR);
            else
                memcpy(TestDisk + Block * BIOS_SECTOR, Data, Count * BIOS_SECTOR);
            Registers->Eax &= ~0xFF00U;
            return;
    }

    TestFail(Registers, 0x01);
}

BOOLEAN DkRead(PDK_DEVICE Device, ULONGLONG Offset, ULONG Length, PVOID Buffer)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Offset);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(Buffer);
    return FALSE;
}

PVOID FsReadFile(PDK_DEVICE Device, PCWSTR Path, PULONG Size)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Path);
    *Size = 0;
    return NULL;
}

BOOLEAN FsRewriteFile(PDK_DEVICE Device, PCWSTR Path, const VOID* Data, ULONG Size)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Path);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Size);
    return FALSE;
}

int _wcsicmp(const WCHAR* First, const WCHAR* Second)
{
    UNREFERENCED_PARAMETER(First);
    UNREFERENCED_PARAMETER(Second);
    return 1;
}

VOID FwFreePages(PVOID Memory, SIZE_T Size)
{
    UNREFERENCED_PARAMETER(Memory);
    UNREFERENCED_PARAMETER(Size);
}

static UCHAR TestByte(ULONG Block, ULONG Offset)
{
    return (UCHAR)(Block * 31 + (Block >> 8) * 7 + Offset * 3 + 1);
}

static VOID TestFill(VOID)
{
    ULONG Block, Offset;

    for (Block = 0; Block < TEST_SECTORS; Block++)
    {
        for (Offset = 0; Offset < BIOS_SECTOR; Offset++)
            TestDisk[Block * BIOS_SECTOR + Offset] = TestByte(Block, Offset);
    }
}

static VOID TestRead(PDK_DEVICE Disk, ULONG Block, ULONG Count, const char* What)
{
    UCHAR* Buffer = malloc((SIZE_T)Count * BIOS_SECTOR + 1);
    ULONG Index, Bad = 0;

    if (!Buffer)
    {
        CHECK(FALSE, "%s: no memory for %u sectors", What, Count);
        return;
    }

    Buffer[(SIZE_T)Count * BIOS_SECTOR] = 0xA5;
    CHECK(FwReadBlocks(Disk->Firmware, Block, Count, Buffer), "%s: read of %u sectors at %u failed", What, Count, Block);
    for (Index = 0; Index < Count * BIOS_SECTOR; Index++)
        Bad += Buffer[Index] != TestByte(Block + Index / BIOS_SECTOR, Index % BIOS_SECTOR);
    CHECK(Bad == 0, "%s: %u wrong bytes in %u sectors at %u", What, Bad, Count, Block);
    CHECK(Buffer[(SIZE_T)Count * BIOS_SECTOR] == 0xA5, "%s: read past the buffer", What);
    free(Buffer);
}

static VOID TestDrive(BOOLEAN Extensions)
{
    const char* What = Extensions ? "extensions" : "chs";
    UCHAR Sectors[3 * BIOS_SECTOR], Back[3 * BIOS_SECTOR];
    DK_DEVICE Disk;
    ULONG Index, Calls;

    BiosDiskCount = 0;
    TestExtensions = Extensions;
    TestExtendedCalls = TestChsCalls = TestFailNext = 0;
    TestFill();

    CHECK(BiosProbeDisk(TEST_DRIVE, FALSE), "%s: the drive was not accepted", What);
    CHECK(BiosProbeDisk(TEST_DRIVE, FALSE) && BiosDiskCount == 1, "%s: the drive was listed %u times", What, BiosDiskCount);
    if (!FwGetDisk(0, &Disk))
    {
        CHECK(FALSE, "%s: no disk 0", What);
        return;
    }
    CHECK(Disk.BlockSize == BIOS_SECTOR, "%s: block size %u", What, Disk.BlockSize);
    CHECK(Disk.Length == (Extensions ? (ULONGLONG)TEST_SECTORS * BIOS_SECTOR : MAXULONGLONG),
          "%s: length %llu", What, (unsigned long long)Disk.Length);

    TestRead(&Disk, 0, 1, What);
    TestRead(&Disk, TEST_SPT - 1, 1, What);
    TestRead(&Disk, TEST_SPT - 1, 2, What);
    TestRead(&Disk, TEST_SPT * TEST_HEADS - 3, 7, What);
    TestRead(&Disk, 5, 120, What);
    TestRead(&Disk, 1000, 700, What);
    TestRead(&Disk, TEST_SECTORS - 1, 1, What);
    TestRead(&Disk, TEST_SECTORS - 200, 200, What);

    Calls = TestChsCalls;
    CHECK(!FwReadBlocks(Disk.Firmware, TEST_SECTORS, 1, Sectors), "%s: read past the last sector", What);
    CHECK(!FwReadBlocks(Disk.Firmware, TEST_SECTORS - 1, 2, Sectors), "%s: read across the last sector", What);
    CHECK(!FwReadBlocks(Disk.Firmware, 0x100000000ULL, 1, Sectors), "%s: read at 4 GiB sectors", What);
    CHECK(Extensions || TestChsCalls == Calls, "%s: %u BIOS reads for sectors past the end", What, TestChsCalls - Calls);

    for (Index = 0; Index < sizeof(Sectors); Index++)
        Sectors[Index] = (UCHAR)(Index * 5 + 9);
    CHECK(FwWriteBlocks(Disk.Firmware, 2 * TEST_SPT - 1, 3, Sectors), "%s: write across a track failed", What);
    CHECK(FwReadBlocks(Disk.Firmware, 2 * TEST_SPT - 1, 3, Back) && memcmp(Sectors, Back, sizeof(Sectors)) == 0,
          "%s: the sectors written do not read back", What);
    CHECK(TestDisk[(2 * TEST_SPT - 2) * BIOS_SECTOR + BIOS_SECTOR - 1] == TestByte(2 * TEST_SPT - 2, BIOS_SECTOR - 1) &&
          TestDisk[(2 * TEST_SPT + 2) * BIOS_SECTOR] == TestByte(2 * TEST_SPT + 2, 0),
          "%s: the write changed a neighbouring sector", What);

    if (!Extensions)
    {
        CHECK(TestExtendedCalls == 0, "chs: %u extended transfers", TestExtendedCalls);

        TestFill();
        TestFailNext = BIOS_DISK_RETRIES - 1;
        TestRead(&Disk, 10, 4, "chs retry");
        CHECK(TestFailNext == 0, "chs: %u failures left", TestFailNext);

        TestFailNext = BIOS_DISK_RETRIES;
        CHECK(!FwReadBlocks(Disk.Firmware, 10, 4, Sectors), "chs: a read that fails every time succeeded");
        CHECK(TestFailNext == 0, "chs: %u failures left after the failed read", TestFailNext);
    }
    else
    {
        CHECK(TestChsCalls == 0, "extensions: %u CHS transfers", TestChsCalls);
    }
}

/* The Hyper-V BIOS reports whole cylinders only, and success for a read past the last sector that transfers nothing */
static VOID TestShortSize(VOID)
{
    static const UCHAR Fills[] = {0x00, 0x55, 0xAA, 0xFF};
    UCHAR Sectors[3 * BIOS_SECTOR];
    DK_DEVICE Disk;
    ULONG Index;

    BiosDiskCount = 0;
    TestExtensions = TestSilentEnd = TRUE;
    TestReported = TEST_SECTORS - 200;
    TestFailNext = 0;
    TestFill();

    if (!BiosProbeDisk(TEST_DRIVE, FALSE) || !FwGetDisk(0, &Disk))
    {
        CHECK(FALSE, "short size: no disk 0");
        return;
    }
    CHECK(Disk.Length == (ULONGLONG)TestReported * BIOS_SECTOR, "short size: length %llu", (unsigned long long)Disk.Length);

    TestRead(&Disk, TestReported - 1, 1, "short size");
    TestRead(&Disk, TestReported - 1, 2, "short size");
    TestRead(&Disk, TestReported, 1, "short size");
    TestRead(&Disk, TestReported - 100, 300, "short size");
    TestRead(&Disk, TEST_SECTORS - 1, 1, "short size");

    CHECK(!FwReadBlocks(Disk.Firmware, TEST_SECTORS, 1, Sectors), "short size: read past the last sector");
    CHECK(!FwReadBlocks(Disk.Firmware, TEST_SECTORS - 1, 2, Sectors), "short size: read across the last sector");
    CHECK(!FwReadBlocks(Disk.Firmware, 0x100000000ULL, 1, Sectors), "short size: read at 4 GiB sectors");

    for (Index = 0; Index < sizeof(Fills); Index++)
    {
        memset(TestDisk + (TEST_SECTORS - 1) * BIOS_SECTOR, Fills[Index], BIOS_SECTOR);
        memset(Sectors, 0x11, sizeof(Sectors));
        CHECK(FwReadBlocks(Disk.Firmware, TEST_SECTORS - 1, 1, Sectors) &&
              memcmp(Sectors, TestDisk + (TEST_SECTORS - 1) * BIOS_SECTOR, BIOS_SECTOR) == 0,
              "short size: a last sector of 0x%02X bytes does not read back", Fills[Index]);
    }

    TestSilentEnd = FALSE;
    TestReported = TEST_SECTORS;
}

int main(void)
{
    TestDisk = malloc((SIZE_T)TEST_SECTORS * BIOS_SECTOR);
    if (!TestDisk)
        return 2;

    TestDrive(TRUE);
    TestDrive(FALSE);
    TestShortSize();

    BiosDiskCount = 0;
    TestExtensions = FALSE;
    CHECK(!BiosProbeDisk(TEST_DRIVE, TRUE), "a CD-ROM drive without the extensions was accepted");
    CHECK(!BiosProbeDisk(TEST_DRIVE + 1, FALSE) && BiosDiskCount == 0, "a drive that is not there was accepted");

    free(TestDisk);
    if (Failures)
    {
        printf("%d check(s) failed\n", Failures);
        return 1;
    }
    printf("BIOS disk CHS: all checks passed\n");
    return 0;
}
