/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the drive layout of an MBR disk that has logical drives
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winioctl.h>
#include <virtdisk.h>
#include <strsafe.h>

#define DISK_SIZE           (16 * 1024 * 1024)
#define SECTOR              512
#define DISK_SIGNATURE      0x4C4F4731
#define PRIMARY_START       2048
#define PRIMARY_SECTORS     4096
#define EXTENDED_START      8192
#define EXTENDED_SECTORS    16384
#define FIRST_RECORD        EXTENDED_START
#define SECOND_RECORD       14336
#define LOGICAL_GAP         2048
#define LOGICAL_SECTORS     2048
#define LINK_SECTORS        (LOGICAL_GAP + LOGICAL_SECTORS)
#define LAYOUT_ENTRIES      32
#define LAYOUT_SIZE         FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry[LAYOUT_ENTRIES])

typedef struct _TABLE_ENTRY
{
    UCHAR Type;
    ULONG Start;
    ULONG Sectors;
} TABLE_ENTRY;

typedef struct _LAYOUT_ENTRY
{
    ULONG Start;
    ULONG Sectors;
    ULONG Number;
    UCHAR Type;
    ULONG Hidden;
    BOOLEAN Recognized;
} LAYOUT_ENTRY;

static const GUID VendorMicrosoft = { 0xEC984AEC, 0xA0F9, 0x47E9, { 0x90, 0x1F, 0x71, 0x41, 0x5A, 0x66, 0x34, 0x5B } };

static DWORD (WINAPI *pCreateVirtualDisk)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, PSECURITY_DESCRIPTOR,
                                          CREATE_VIRTUAL_DISK_FLAG, ULONG, PCREATE_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED,
                                          PHANDLE);
static DWORD (WINAPI *pAttachVirtualDisk)(HANDLE, PSECURITY_DESCRIPTOR, ATTACH_VIRTUAL_DISK_FLAG, ULONG,
                                          PATTACH_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED);
static DWORD (WINAPI *pDetachVirtualDisk)(HANDLE, DETACH_VIRTUAL_DISK_FLAG, ULONG);
static DWORD (WINAPI *pGetVirtualDiskPhysicalPath)(HANDLE, PULONG, PWSTR);

static const LAYOUT_ENTRY TwoLogicalDrives[] =
{
    { PRIMARY_START, PRIMARY_SECTORS, 1, PARTITION_IFS, PRIMARY_START, TRUE },
    { EXTENDED_START, EXTENDED_SECTORS, 0, PARTITION_EXTENDED, EXTENDED_START, FALSE },
    { 0 },
    { 0 },
    { FIRST_RECORD + LOGICAL_GAP, LOGICAL_SECTORS, 2, PARTITION_IFS, LOGICAL_GAP, TRUE },
    { SECOND_RECORD, LINK_SECTORS, 0, PARTITION_EXTENDED, SECOND_RECORD - EXTENDED_START, FALSE },
    { 0 },
    { 0 },
    { SECOND_RECORD + LOGICAL_GAP, LOGICAL_SECTORS, 3, PARTITION_FAT32, LOGICAL_GAP, TRUE },
    { 0 },
    { 0 },
    { 0 },
};

static void
PutEntry(
    _Inout_updates_bytes_(SECTOR) PBYTE Record,
    _In_ ULONG Index,
    _In_ UCHAR Type,
    _In_ ULONG Start,
    _In_ ULONG Sectors)
{
    PBYTE Entry = Record + 0x1BE + Index * 16;

    Entry[4] = Type;
    *(ULONG UNALIGNED *)(Entry + 8) = Start;
    *(ULONG UNALIGNED *)(Entry + 12) = Sectors;
    Record[0x1FE] = 0x55;
    Record[0x1FF] = 0xAA;
}

static BOOL
ReadRecord(
    _In_ HANDLE Disk,
    _In_ ULONG Lba,
    _Out_writes_bytes_(SECTOR) PBYTE Record)
{
    LARGE_INTEGER Offset;
    DWORD Done = 0;

    Offset.QuadPart = (LONGLONG)Lba * SECTOR;
    return SetFilePointerEx(Disk, Offset, NULL, FILE_BEGIN) && ReadFile(Disk, Record, SECTOR, &Done, NULL) &&
           Done == SECTOR;
}

static BOOL
WriteRecord(
    _In_ HANDLE Disk,
    _In_ ULONG Lba,
    _In_reads_bytes_(SECTOR) const BYTE *Record)
{
    LARGE_INTEGER Offset;
    DWORD Done = 0;

    Offset.QuadPart = (LONGLONG)Lba * SECTOR;
    return SetFilePointerEx(Disk, Offset, NULL, FILE_BEGIN) && WriteFile(Disk, Record, SECTOR, &Done, NULL) &&
           Done == SECTOR;
}

static void
CheckRecord(
    _In_ HANDLE Disk,
    _In_ PCSTR Step,
    _In_ ULONG Lba,
    _In_reads_(4) const TABLE_ENTRY *Expected)
{
    PBYTE Record = VirtualAlloc(NULL, SECTOR, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ULONG Index;

    if (!Record || !ReadRecord(Disk, Lba, Record))
    {
        ok(0, "%s: reading sector %lu failed with %lu\n", Step, Lba, GetLastError());
    }
    else
    {
        ok(Record[0x1FE] == 0x55 && Record[0x1FF] == 0xAA, "%s: sector %lu has no boot signature\n", Step, Lba);
        for (Index = 0; Index < 4; Index++)
        {
            const BYTE *Entry = Record + 0x1BE + Index * 16;

            ok(Entry[4] == Expected[Index].Type, "%s: sector %lu entry %lu type 0x%02x, expected 0x%02x\n", Step, Lba,
               Index, Entry[4], Expected[Index].Type);
            ok(*(ULONG UNALIGNED *)(Entry + 8) == Expected[Index].Start,
               "%s: sector %lu entry %lu starts at %lu, expected %lu\n", Step, Lba, Index,
               *(ULONG UNALIGNED *)(Entry + 8), Expected[Index].Start);
            ok(*(ULONG UNALIGNED *)(Entry + 12) == Expected[Index].Sectors,
               "%s: sector %lu entry %lu has %lu sectors, expected %lu\n", Step, Lba, Index,
               *(ULONG UNALIGNED *)(Entry + 12), Expected[Index].Sectors);
        }
    }

    if (Record)
        VirtualFree(Record, 0, MEM_RELEASE);
}

static BOOL
GetLayout(
    _In_ HANDLE Disk,
    _In_ PCSTR Step,
    _Out_writes_bytes_(LAYOUT_SIZE) PDRIVE_LAYOUT_INFORMATION_EX Layout)
{
    DWORD Returned = 0, Error;
    BOOL Ok;

    RtlZeroMemory(Layout, LAYOUT_SIZE);
    Ok = DeviceIoControl(Disk, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0, Layout, LAYOUT_SIZE, &Returned, NULL);
    Error = GetLastError();
    ok(Ok, "%s: IOCTL_DISK_GET_DRIVE_LAYOUT_EX failed with %lu\n", Step, Error);
    return Ok;
}

static void
CheckLayout(
    _In_ PCSTR Step,
    _In_ const DRIVE_LAYOUT_INFORMATION_EX *Layout,
    _In_reads_(Count) const LAYOUT_ENTRY *Expected,
    _In_ ULONG Count)
{
    ULONG Index;

    ok(Layout->PartitionStyle == PARTITION_STYLE_MBR, "%s: style %lu\n", Step, Layout->PartitionStyle);
    ok(Layout->Mbr.Signature == DISK_SIGNATURE, "%s: signature 0x%08lx\n", Step, Layout->Mbr.Signature);
    ok(Layout->PartitionCount == Count, "%s: %lu entries, expected %lu\n", Step, Layout->PartitionCount, Count);

    for (Index = 0; Index < Count && Index < Layout->PartitionCount && Index < LAYOUT_ENTRIES; Index++)
    {
        const PARTITION_INFORMATION_EX *Entry = &Layout->PartitionEntry[Index];

        ok(Entry->PartitionStyle == PARTITION_STYLE_MBR, "%s: entry %lu style %lu\n", Step, Index,
           (ULONG)Entry->PartitionStyle);
        ok(Entry->StartingOffset.QuadPart == (LONGLONG)Expected[Index].Start * SECTOR,
           "%s: entry %lu starts at sector %I64d, expected %lu\n", Step, Index,
           Entry->StartingOffset.QuadPart / SECTOR, Expected[Index].Start);
        ok(Entry->PartitionLength.QuadPart == (LONGLONG)Expected[Index].Sectors * SECTOR,
           "%s: entry %lu has %I64d sectors, expected %lu\n", Step, Index,
           Entry->PartitionLength.QuadPart / SECTOR, Expected[Index].Sectors);
        ok(Entry->PartitionNumber == Expected[Index].Number, "%s: entry %lu number %lu, expected %lu\n", Step, Index,
           Entry->PartitionNumber, Expected[Index].Number);
        ok(Entry->Mbr.PartitionType == Expected[Index].Type, "%s: entry %lu type 0x%02x, expected 0x%02x\n", Step,
           Index, Entry->Mbr.PartitionType, Expected[Index].Type);
        ok(Entry->Mbr.HiddenSectors == Expected[Index].Hidden, "%s: entry %lu hidden sectors %lu, expected %lu\n",
           Step, Index, Entry->Mbr.HiddenSectors, Expected[Index].Hidden);
        ok(Entry->Mbr.RecognizedPartition == Expected[Index].Recognized, "%s: entry %lu recognized %u, expected %u\n",
           Step, Index, Entry->Mbr.RecognizedPartition, Expected[Index].Recognized);
        ok(!Entry->Mbr.BootIndicator, "%s: entry %lu is marked active\n", Step, Index);
    }
}

static void
CheckLegacyLayout(
    _In_ HANDLE Disk,
    _In_ PCSTR Step,
    _In_reads_(Count) const LAYOUT_ENTRY *Expected,
    _In_ ULONG Count)
{
    DWORD Size = FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION, PartitionEntry[LAYOUT_ENTRIES]);
    PDRIVE_LAYOUT_INFORMATION Layout = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    DWORD Returned = 0, Error;
    ULONG Index;
    BOOL Ok;

    if (!Layout)
    {
        skip("Out of memory\n");
        return;
    }

    Ok = DeviceIoControl(Disk, IOCTL_DISK_GET_DRIVE_LAYOUT, NULL, 0, Layout, Size, &Returned, NULL);
    Error = GetLastError();
    ok(Ok, "%s: IOCTL_DISK_GET_DRIVE_LAYOUT failed with %lu\n", Step, Error);
    if (Ok)
    {
        ok(Layout->PartitionCount == Count, "%s: %lu legacy entries, expected %lu\n", Step, Layout->PartitionCount,
           Count);
        ok(Layout->Signature == DISK_SIGNATURE, "%s: legacy signature 0x%08lx\n", Step, Layout->Signature);
        for (Index = 0; Index < Count && Index < Layout->PartitionCount && Index < LAYOUT_ENTRIES; Index++)
        {
            const PARTITION_INFORMATION *Entry = &Layout->PartitionEntry[Index];

            ok(Entry->StartingOffset.QuadPart == (LONGLONG)Expected[Index].Start * SECTOR,
               "%s: legacy entry %lu starts at sector %I64d, expected %lu\n", Step, Index,
               Entry->StartingOffset.QuadPart / SECTOR, Expected[Index].Start);
            ok(Entry->PartitionLength.QuadPart == (LONGLONG)Expected[Index].Sectors * SECTOR,
               "%s: legacy entry %lu has %I64d sectors, expected %lu\n", Step, Index,
               Entry->PartitionLength.QuadPart / SECTOR, Expected[Index].Sectors);
            ok(Entry->PartitionType == Expected[Index].Type, "%s: legacy entry %lu type 0x%02x, expected 0x%02x\n",
               Step, Index, Entry->PartitionType, Expected[Index].Type);
            ok(Entry->PartitionNumber == Expected[Index].Number, "%s: legacy entry %lu number %lu, expected %lu\n",
               Step, Index, Entry->PartitionNumber, Expected[Index].Number);
        }
    }

    HeapFree(GetProcessHeap(), 0, Layout);
}

static BOOL
SetLayout(
    _In_ HANDLE Disk,
    _In_ PCSTR Step,
    _In_ PDRIVE_LAYOUT_INFORMATION_EX Layout)
{
    DWORD Returned = 0, Error;
    BOOL Ok;

    Ok = DeviceIoControl(Disk, IOCTL_DISK_SET_DRIVE_LAYOUT_EX, Layout,
                         FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry[Layout->PartitionCount]), NULL, 0,
                         &Returned, NULL);
    Error = GetLastError();
    ok(Ok, "%s: IOCTL_DISK_SET_DRIVE_LAYOUT_EX failed with %lu\n", Step, Error);
    return Ok;
}

static void
TestDisk(
    _In_ HANDLE Disk)
{
    static const TABLE_ENTRY Master[4] =
    {
        { PARTITION_IFS, PRIMARY_START, PRIMARY_SECTORS },
        { PARTITION_EXTENDED, EXTENDED_START, EXTENDED_SECTORS },
    };
    static const TABLE_ENTRY First[4] =
    {
        { PARTITION_IFS, LOGICAL_GAP, LOGICAL_SECTORS },
        { PARTITION_EXTENDED, SECOND_RECORD - EXTENDED_START, LINK_SECTORS },
    };
    static const TABLE_ENTRY FirstAlone[4] =
    {
        { PARTITION_FAT32, LOGICAL_GAP, LOGICAL_SECTORS },
    };
    static const TABLE_ENTRY FirstRetyped[4] =
    {
        { PARTITION_FAT32, LOGICAL_GAP, LOGICAL_SECTORS },
        { PARTITION_EXTENDED, SECOND_RECORD - EXTENDED_START, LINK_SECTORS },
    };
    static const TABLE_ENTRY SecondRetyped[4] =
    {
        { PARTITION_IFS, LOGICAL_GAP, LOGICAL_SECTORS },
    };
    LAYOUT_ENTRY Expected[RTL_NUMBER_OF(TwoLogicalDrives)];
    PDRIVE_LAYOUT_INFORMATION_EX Layout = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, LAYOUT_SIZE);
    PBYTE Record = VirtualAlloc(NULL, SECTOR, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD Returned;
    ULONG Index;
    BOOL Ok;

    if (!Layout || !Record)
    {
        skip("Out of memory\n");
        goto Done;
    }

    RtlZeroMemory(Record, SECTOR);
    PutEntry(Record, 0, PARTITION_IFS, LOGICAL_GAP, LOGICAL_SECTORS);
    PutEntry(Record, 1, PARTITION_EXTENDED, SECOND_RECORD - EXTENDED_START, LINK_SECTORS);
    Ok = WriteRecord(Disk, FIRST_RECORD, Record);
    RtlZeroMemory(Record, SECTOR);
    PutEntry(Record, 0, PARTITION_FAT32, LOGICAL_GAP, LOGICAL_SECTORS);
    Ok = Ok && WriteRecord(Disk, SECOND_RECORD, Record);
    RtlZeroMemory(Record, SECTOR);
    *(ULONG UNALIGNED *)(Record + 0x1B8) = DISK_SIGNATURE;
    PutEntry(Record, 0, PARTITION_IFS, PRIMARY_START, PRIMARY_SECTORS);
    PutEntry(Record, 1, PARTITION_EXTENDED, EXTENDED_START, EXTENDED_SECTORS);
    Ok = Ok && WriteRecord(Disk, 0, Record);
    ok(Ok, "Writing the partition tables failed with %lu\n", GetLastError());
    if (!Ok)
        goto Done;

    Ok = DeviceIoControl(Disk, IOCTL_DISK_UPDATE_PROPERTIES, NULL, 0, NULL, 0, &Returned, NULL);
    ok(Ok, "IOCTL_DISK_UPDATE_PROPERTIES failed with %lu\n", GetLastError());

    if (!GetLayout(Disk, "read", Layout))
        goto Done;
    CheckLayout("read", Layout, TwoLogicalDrives, RTL_NUMBER_OF(TwoLogicalDrives));
    CheckLegacyLayout(Disk, "read", TwoLogicalDrives, RTL_NUMBER_OF(TwoLogicalDrives));
    if (Layout->PartitionCount != RTL_NUMBER_OF(TwoLogicalDrives))
    {
        RtlZeroMemory(Layout, LAYOUT_SIZE);
        Layout->PartitionStyle = PARTITION_STYLE_MBR;
        Layout->PartitionCount = RTL_NUMBER_OF(TwoLogicalDrives);
        Layout->Mbr.Signature = DISK_SIGNATURE;
        for (Index = 0; Index < RTL_NUMBER_OF(TwoLogicalDrives); Index++)
        {
            PPARTITION_INFORMATION_EX Entry = &Layout->PartitionEntry[Index];

            Entry->PartitionStyle = PARTITION_STYLE_MBR;
            Entry->StartingOffset.QuadPart = (LONGLONG)TwoLogicalDrives[Index].Start * SECTOR;
            Entry->PartitionLength.QuadPart = (LONGLONG)TwoLogicalDrives[Index].Sectors * SECTOR;
            Entry->PartitionNumber = TwoLogicalDrives[Index].Number;
            Entry->Mbr.PartitionType = TwoLogicalDrives[Index].Type;
            Entry->Mbr.HiddenSectors = TwoLogicalDrives[Index].Hidden;
            Entry->Mbr.RecognizedPartition = TwoLogicalDrives[Index].Recognized;
        }
    }

    Layout->PartitionEntry[8].Mbr.PartitionType = PARTITION_IFS;
    Layout->PartitionEntry[8].RewritePartition = TRUE;
    if (SetLayout(Disk, "retype the second logical drive", Layout))
    {
        CheckRecord(Disk, "retype the second logical drive", 0, Master);
        CheckRecord(Disk, "retype the second logical drive", FIRST_RECORD, First);
        CheckRecord(Disk, "retype the second logical drive", SECOND_RECORD, SecondRetyped);
        RtlCopyMemory(Expected, TwoLogicalDrives, sizeof(Expected));
        Expected[8].Type = PARTITION_IFS;
        if (GetLayout(Disk, "retype the second logical drive", Layout))
            CheckLayout("retype the second logical drive", Layout, Expected, RTL_NUMBER_OF(Expected));
    }

    Layout->PartitionEntry[4].Mbr.PartitionType = PARTITION_FAT32;
    Layout->PartitionEntry[4].RewritePartition = TRUE;
    if (SetLayout(Disk, "retype the first logical drive", Layout))
    {
        CheckRecord(Disk, "retype the first logical drive", 0, Master);
        CheckRecord(Disk, "retype the first logical drive", FIRST_RECORD, FirstRetyped);
        CheckRecord(Disk, "retype the first logical drive", SECOND_RECORD, SecondRetyped);
    }

    Layout->PartitionCount = 8;
    RtlZeroMemory(&Layout->PartitionEntry[5], sizeof(Layout->PartitionEntry[5]));
    Layout->PartitionEntry[5].PartitionStyle = PARTITION_STYLE_MBR;
    Layout->PartitionEntry[5].RewritePartition = TRUE;
    if (SetLayout(Disk, "drop the second logical drive", Layout))
    {
        CheckRecord(Disk, "drop the second logical drive", 0, Master);
        CheckRecord(Disk, "drop the second logical drive", FIRST_RECORD, FirstAlone);
        RtlCopyMemory(Expected, TwoLogicalDrives, sizeof(Expected));
        Expected[4].Type = PARTITION_FAT32;
        RtlZeroMemory(&Expected[5], sizeof(Expected[5]));
        if (GetLayout(Disk, "drop the second logical drive", Layout))
            CheckLayout("drop the second logical drive", Layout, Expected, 8);
        CheckLegacyLayout(Disk, "drop the second logical drive", Expected, 8);
    }

Done:
    if (Record)
        VirtualFree(Record, 0, MEM_RELEASE);
    if (Layout)
        HeapFree(GetProcessHeap(), 0, Layout);
}

START_TEST(LogicalDrives)
{
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters;
    VIRTUAL_STORAGE_TYPE Type;
    WCHAR Path[MAX_PATH], Device[MAX_PATH];
    HMODULE VirtDisk = LoadLibraryW(L"virtdisk.dll");
    HANDLE Image = NULL, Disk;
    ULONG Size = sizeof(Device);
    DWORD Error;

    if (VirtDisk)
    {
        pCreateVirtualDisk = (void *)GetProcAddress(VirtDisk, "CreateVirtualDisk");
        pAttachVirtualDisk = (void *)GetProcAddress(VirtDisk, "AttachVirtualDisk");
        pDetachVirtualDisk = (void *)GetProcAddress(VirtDisk, "DetachVirtualDisk");
        pGetVirtualDiskPhysicalPath = (void *)GetProcAddress(VirtDisk, "GetVirtualDiskPhysicalPath");
    }
    if (!pCreateVirtualDisk || !pAttachVirtualDisk || !pDetachVirtualDisk || !pGetVirtualDiskPhysicalPath)
    {
        skip("No virtual disk API\n");
        return;
    }

    GetTempPathW(RTL_NUMBER_OF(Path), Path);
    StringCchPrintfW(Path + wcslen(Path), RTL_NUMBER_OF(Path) - wcslen(Path), L"lntlogical%lu.vhd",
                     GetCurrentProcessId());
    DeleteFileW(Path);

    Type.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
    Type.VendorId = VendorMicrosoft;
    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Version = CREATE_VIRTUAL_DISK_VERSION_2;
    Parameters.Version2.MaximumSize = DISK_SIZE;
    Error = pCreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL,
                               CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION, 0, &Parameters, NULL, &Image);
    if (Error == ERROR_SUCCESS)
        Error = pAttachVirtualDisk(Image, NULL, ATTACH_VIRTUAL_DISK_FLAG_NO_DRIVE_LETTER, 0, NULL, NULL);
    if (Error == ERROR_PRIVILEGE_NOT_HELD || Error == ERROR_ACCESS_DENIED)
    {
        skip("Attaching a virtual disk needs an administrator\n");
        goto Done;
    }
    ok(Error == ERROR_SUCCESS, "Creating and attaching the virtual disk failed with %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        goto Done;

    Error = pGetVirtualDiskPhysicalPath(Image, &Size, Device);
    ok(Error == ERROR_SUCCESS, "GetVirtualDiskPhysicalPath failed with %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Disk = CreateFileW(Device, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
        ok(Disk != INVALID_HANDLE_VALUE, "Opening %ls failed with %lu\n", Device, GetLastError());
        if (Disk != INVALID_HANDLE_VALUE)
        {
            TestDisk(Disk);
            CloseHandle(Disk);
        }
    }
    pDetachVirtualDisk(Image, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);

Done:
    if (Image)
        CloseHandle(Image);
    DeleteFileW(Path);
}
