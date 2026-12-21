/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for IOCTL_DISK_PERFORMANCE on disks and volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>
#include <ntddstor.h>

#define WRITE_SIZE (1024 * 1024)

static HANDLE
OpenDevice(
    _In_ PCWSTR Path)
{
    return CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

static BOOL
ReadDevice(
    _In_ PCWSTR Path,
    _Out_ DISK_PERFORMANCE *Data)
{
    HANDLE Device = OpenDevice(Path);
    DWORD Bytes = 0;
    BOOL Success;

    ok(Device != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    if (Device == INVALID_HANDLE_VALUE)
        return FALSE;
    ZeroMemory(Data, sizeof(*Data));
    Success = DeviceIoControl(Device, IOCTL_DISK_PERFORMANCE, NULL, 0, Data, sizeof(*Data), &Bytes, NULL);
    ok(Success, "%ls: error %lu\n", Path, GetLastError());
    ok(Bytes == sizeof(*Data), "%ls: %lu bytes\n", Path, Bytes);
    CloseHandle(Device);
    return Success;
}

static VOID
TestDevice(
    _In_ PCWSTR Path,
    _In_ PCWSTR Manager,
    _In_ DWORD Number,
    _In_ DWORD SmallError)
{
    HANDLE Device = OpenDevice(Path);
    BYTE Buffer[sizeof(DISK_PERFORMANCE)];
    DISK_PERFORMANCE Data;
    DWORD Bytes;
    BOOL Success;

    ok(Device != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    if (Device == INVALID_HANDLE_VALUE)
        return;
    SetLastError(ERROR_SUCCESS);
    Success = DeviceIoControl(Device, IOCTL_DISK_PERFORMANCE, NULL, 0, Buffer, sizeof(Buffer) - 1, &Bytes, NULL);
    ok(!Success, "%ls: accepted a small buffer\n", Path);
    ok(GetLastError() == SmallError, "%ls: error %lu\n", Path, GetLastError());
    CloseHandle(Device);
    if (!ReadDevice(Path, &Data))
        return;
    ok(memcmp(Data.StorageManagerName, Manager, sizeof(Data.StorageManagerName)) == 0, "%ls: manager '%.8ls'\n", Path,
       Data.StorageManagerName);
    ok(Data.StorageDeviceNumber == Number, "%ls: device %lu, expected %lu\n", Path, Data.StorageDeviceNumber, Number);
    ok(Data.QueryTime.QuadPart != 0, "%ls: no query time\n", Path);
}

static BOOL
WriteThrough(
    _In_ PCWSTR Path)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                              FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    PVOID Buffer = VirtualAlloc(NULL, WRITE_SIZE, MEM_COMMIT, PAGE_READWRITE);
    DWORD Written = 0;
    BOOL Success;

    ok(File != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    ok(Buffer != NULL, "error %lu\n", GetLastError());
    Success = File != INVALID_HANDLE_VALUE && Buffer != NULL && WriteFile(File, Buffer, WRITE_SIZE, &Written, NULL);
    ok(Success, "error %lu\n", GetLastError());
    ok(Written == WRITE_SIZE, "%lu bytes\n", Written);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    if (Buffer != NULL)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    return Success;
}

static VOID
TestAccounting(
    _In_ PCWSTR Volume,
    _In_ PCWSTR Disk)
{
    DISK_PERFORMANCE VolumeBefore, VolumeAfter, DiskBefore, DiskAfter;
    WCHAR Path[MAX_PATH], Folder[MAX_PATH];

    GetWindowsDirectoryW(Folder, ARRAYSIZE(Folder));
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\Temp\\lntdisk.tmp", Folder);
    if (!ReadDevice(Volume, &VolumeBefore) || !ReadDevice(Disk, &DiskBefore) || !WriteThrough(Path) ||
        !ReadDevice(Volume, &VolumeAfter) || !ReadDevice(Disk, &DiskAfter))
    {
        return;
    }
    ok(VolumeAfter.BytesWritten.QuadPart - VolumeBefore.BytesWritten.QuadPart >= WRITE_SIZE,
       "volume: %I64d bytes\n", VolumeAfter.BytesWritten.QuadPart - VolumeBefore.BytesWritten.QuadPart);
    ok(VolumeAfter.WriteCount > VolumeBefore.WriteCount, "volume: %lu writes, then %lu\n", VolumeBefore.WriteCount,
       VolumeAfter.WriteCount);
    ok(VolumeAfter.WriteTime.QuadPart > VolumeBefore.WriteTime.QuadPart, "volume: write time %I64d, then %I64d\n",
       VolumeBefore.WriteTime.QuadPart, VolumeAfter.WriteTime.QuadPart);
    ok(VolumeAfter.ReadCount >= VolumeBefore.ReadCount, "volume: %lu reads, then %lu\n", VolumeBefore.ReadCount,
       VolumeAfter.ReadCount);
    ok(VolumeAfter.IdleTime.QuadPart >= VolumeBefore.IdleTime.QuadPart, "volume: idle %I64d, then %I64d\n",
       VolumeBefore.IdleTime.QuadPart, VolumeAfter.IdleTime.QuadPart);
    ok(DiskAfter.BytesWritten.QuadPart - DiskBefore.BytesWritten.QuadPart >= WRITE_SIZE, "disk: %I64d bytes\n",
       DiskAfter.BytesWritten.QuadPart - DiskBefore.BytesWritten.QuadPart);
    ok(DiskAfter.WriteCount > DiskBefore.WriteCount, "disk: %lu writes, then %lu\n", DiskBefore.WriteCount,
       DiskAfter.WriteCount);
}

START_TEST(DiskStatistics)
{
    WCHAR Windows[MAX_PATH], Drive[3], Volume[16], Disk[32], Target[MAX_PATH];
    STORAGE_DEVICE_NUMBER Number = { 0 };
    DWORD VolumeNumber = 0, Bytes;
    HANDLE Device;

    GetWindowsDirectoryW(Windows, ARRAYSIZE(Windows));
    swprintf(Drive, ARRAYSIZE(Drive), L"%lc:", Windows[0]);
    swprintf(Volume, ARRAYSIZE(Volume), L"\\\\.\\%ls", Drive);
    ok(QueryDosDeviceW(Drive, Target, ARRAYSIZE(Target)) != 0, "error %lu\n", GetLastError());
    ok(swscanf(Target, L"\\Device\\HarddiskVolume%lu", &VolumeNumber) == 1, "%ls is '%ls'\n", Drive, Target);
    Device = OpenDevice(Volume);
    ok(Device != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(DeviceIoControl(Device, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Bytes, NULL),
       "error %lu\n", GetLastError());
    CloseHandle(Device);
    swprintf(Disk, ARRAYSIZE(Disk), L"\\\\.\\PhysicalDrive%lu", Number.DeviceNumber);

    TestDevice(Disk, L"Partmgr ", Number.DeviceNumber, ERROR_INSUFFICIENT_BUFFER);
    TestDevice(Volume, L"VOLMGR  ", VolumeNumber, ERROR_INVALID_PARAMETER);
    TestAccounting(Volume, Disk);
}
