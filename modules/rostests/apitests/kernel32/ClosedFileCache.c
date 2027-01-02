/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that closed files stay in the file cache while memory is free
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winioctl.h>
#include <ntddstor.h>

#define FILE_BYTES (16 * 1024)

static DECLSPEC_ALIGN(4096) UCHAR Buffer[FILE_BYTES];

static
VOID
FilePath(
    _Out_writes_(MAX_PATH) PWSTR Path,
    _In_ PCWSTR Directory,
    _In_ ULONG Index)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%lu.bin", Directory, Index);
}

static
HANDLE
OpenDisk(
    _In_ PCWSTR Directory)
{
    WCHAR Root[MAX_PATH], Device[64];
    STORAGE_DEVICE_NUMBER Number;
    HANDLE Volume;
    DWORD Bytes;
    BOOL Success;

    if (!GetVolumePathNameW(Directory, Root, _countof(Root)))
        return INVALID_HANDLE_VALUE;
    StringCchPrintfW(Device, _countof(Device), L"\\\\.\\%c:", Root[0]);
    Volume = CreateFileW(Device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Volume == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;
    Success = DeviceIoControl(Volume, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Bytes, NULL);
    CloseHandle(Volume);
    if (!Success)
        return INVALID_HANDLE_VALUE;
    StringCchPrintfW(Device, _countof(Device), L"\\\\.\\PhysicalDrive%lu", Number.DeviceNumber);
    return CreateFileW(Device, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

static
LONGLONG
DiskBytesRead(
    _In_ HANDLE Disk)
{
    DISK_PERFORMANCE Performance;
    DWORD Bytes;

    ZeroMemory(&Performance, sizeof(Performance));
    ok(DeviceIoControl(Disk, IOCTL_DISK_PERFORMANCE, NULL, 0, &Performance, sizeof(Performance), &Bytes, NULL),
       "IOCTL_DISK_PERFORMANCE: error %lu\n", GetLastError());
    return Performance.BytesRead.QuadPart;
}

static
ULONG
ReadFiles(
    _In_ PCWSTR Directory,
    _In_ ULONG Count,
    _In_ DWORD Flags)
{
    WCHAR Path[MAX_PATH];
    ULONG Index, Good = 0;
    HANDLE File;
    DWORD Bytes;

    for (Index = 0; Index < Count; Index++)
    {
        FilePath(Path, Directory, Index);
        File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, Flags, NULL);
        if (File == INVALID_HANDLE_VALUE)
            continue;
        if (ReadFile(File, Buffer, FILE_BYTES, &Bytes, NULL) && Bytes == FILE_BYTES &&
            *(PULONG)Buffer == Index && Buffer[FILE_BYTES - 1] == (UCHAR)Index)
            Good++;
        CloseHandle(File);
    }

    return Good;
}

static
VOID
TestFiles(
    _In_ PCWSTR Directory,
    _In_ HANDLE Disk,
    _In_ ULONG Count)
{
    LONGLONG Total = (LONGLONG)Count * FILE_BYTES;
    WCHAR Path[MAX_PATH];
    ULONG Index, Created = 0;
    LONGLONG Read;
    HANDLE File;
    DWORD Bytes;

    for (Index = 0; Index < Count; Index++)
    {
        FilePath(Path, Directory, Index);
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File == INVALID_HANDLE_VALUE)
            continue;
        FillMemory(Buffer, FILE_BYTES, (UCHAR)Index);
        *(PULONG)Buffer = Index;
        if (WriteFile(File, Buffer, FILE_BYTES, &Bytes, NULL) && Bytes == FILE_BYTES && FlushFileBuffers(File))
            Created++;
        CloseHandle(File);
    }
    ok(Created == Count, "%lu files: wrote %lu\n", Count, Created);

    Index = ReadFiles(Directory, Count, 0);
    ok(Index == Count, "%lu files: the first pass read %lu\n", Count, Index);

    Read = DiskBytesRead(Disk);
    Index = ReadFiles(Directory, 1, FILE_FLAG_NO_BUFFERING);
    Read = DiskBytesRead(Disk) - Read;
    ok(Index == 1, "the uncached read failed\n");
    ok(Read >= FILE_BYTES, "the uncached read of %u bytes counted %I64d bytes\n", FILE_BYTES, Read);

    Read = DiskBytesRead(Disk);
    Index = ReadFiles(Directory, Count, 0);
    Read = DiskBytesRead(Disk) - Read;
    ok(Index == Count, "%lu files: the second pass read %lu\n", Count, Index);
    ok(Read < Total / 4, "%lu files: the second pass read %I64d KB of %I64d KB from the disk\n", Count, Read / 1024,
       Total / 1024);
    trace("%lu files: the second pass read %I64d KB of %I64d KB from the disk\n", Count, Read / 1024, Total / 1024);

    for (Index = 0; Index < Count; Index++)
    {
        FilePath(Path, Directory, Index);
        DeleteFileW(Path);
    }
}

START_TEST(ClosedFileCache)
{
    WCHAR Temp[MAX_PATH], Directory[MAX_PATH];
    DISK_PERFORMANCE Performance;
    HANDLE Disk;
    DWORD Bytes;

    GetTempPathW(_countof(Temp), Temp);
    StringCchPrintfW(Directory, _countof(Directory), L"%sclosedcache%lu", Temp, GetCurrentProcessId());
    if (!CreateDirectoryW(Directory, NULL))
    {
        skip("%ls: error %lu\n", Directory, GetLastError());
        return;
    }

    Disk = OpenDisk(Directory);
    if (Disk == INVALID_HANDLE_VALUE ||
        !DeviceIoControl(Disk, IOCTL_DISK_PERFORMANCE, NULL, 0, &Performance, sizeof(Performance), &Bytes, NULL))
    {
        skip("No disk counters for %ls: error %lu\n", Directory, GetLastError());
    }
    else
    {
        TestFiles(Directory, Disk, 500);
        TestFiles(Directory, Disk, 1500);
    }

    if (Disk != INVALID_HANDLE_VALUE)
        CloseHandle(Disk);

    RemoveDirectoryW(Directory);
}
