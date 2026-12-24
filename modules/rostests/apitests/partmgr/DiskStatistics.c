/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for IOCTL_DISK_PERFORMANCE on disks and volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>
#include <ntddstor.h>

#define TRANSFER_SIZE (1024 * 1024)
#define MAX_VOLUMES 64

typedef struct _COUNTED_DEVICE
{
    PCWSTR Path;
    HANDLE Handle;
    ULONG Enabled;
} COUNTED_DEVICE, *PCOUNTED_DEVICE;

static HANDLE
OpenDevice(
    _In_ PCWSTR Path)
{
    return CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

static BOOL
OpenCounters(
    _Out_ PCOUNTED_DEVICE Device,
    _In_ PCWSTR Path)
{
    Device->Path = Path;
    Device->Enabled = 0;
    Device->Handle = OpenDevice(Path);
    ok(Device->Handle != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    return Device->Handle != INVALID_HANDLE_VALUE;
}

static VOID
CloseCounters(
    _Inout_ PCOUNTED_DEVICE Device)
{
    DWORD Bytes;

    if (Device->Handle == INVALID_HANDLE_VALUE)
        return;
    for (; Device->Enabled != 0; Device->Enabled--)
    {
        ok(DeviceIoControl(Device->Handle, IOCTL_DISK_PERFORMANCE_OFF, NULL, 0, NULL, 0, &Bytes, NULL),
           "%ls: error %lu\n", Device->Path, GetLastError());
    }
    CloseHandle(Device->Handle);
    Device->Handle = INVALID_HANDLE_VALUE;
}

static BOOL
ReadCounters(
    _Inout_ PCOUNTED_DEVICE Device,
    _Out_ DISK_PERFORMANCE *Data)
{
    DWORD Bytes = 0;
    BOOL Success;

    ZeroMemory(Data, sizeof(*Data));
    Success = DeviceIoControl(Device->Handle, IOCTL_DISK_PERFORMANCE, NULL, 0, Data, sizeof(*Data), &Bytes, NULL);
    ok(Success, "%ls: error %lu\n", Device->Path, GetLastError());
    ok(Bytes == sizeof(*Data), "%ls: %lu bytes\n", Device->Path, Bytes);
    if (Success)
        Device->Enabled++;
    return Success;
}

static VOID
TestDevice(
    _In_ PCWSTR Path,
    _In_ PCWSTR Manager,
    _In_ DWORD Number,
    _In_ DWORD SmallError)
{
    BYTE Buffer[sizeof(DISK_PERFORMANCE)];
    COUNTED_DEVICE Device;
    DISK_PERFORMANCE Data;
    DWORD Bytes;
    BOOL Success;

    if (!OpenCounters(&Device, Path))
        return;
    SetLastError(ERROR_SUCCESS);
    Success = DeviceIoControl(Device.Handle, IOCTL_DISK_PERFORMANCE, NULL, 0, Buffer, sizeof(Buffer) - 1, &Bytes, NULL);
    ok(!Success, "%ls: accepted a small buffer\n", Path);
    ok(GetLastError() == SmallError, "%ls: error %lu\n", Path, GetLastError());
    if (Success)
        Device.Enabled++;
    if (ReadCounters(&Device, &Data))
    {
        ok(memcmp(Data.StorageManagerName, Manager, sizeof(Data.StorageManagerName)) == 0, "%ls: manager '%.8ls'\n",
           Path, Data.StorageManagerName);
        ok(Data.StorageDeviceNumber == Number, "%ls: device %lu, expected %lu\n", Path, Data.StorageDeviceNumber,
           Number);
        ok(Data.QueryTime.QuadPart != 0, "%ls: no query time\n", Path);
    }
    CloseCounters(&Device);
}

static HANDLE
CreateUniqueFile(
    _In_ PCWSTR Folder)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;

    if (!GetTempFileNameW(Folder, L"lnt", 0, Path))
    {
        ok(FALSE, "%ls: error %lu\n", Folder, GetLastError());
        return INVALID_HANDLE_VALUE;
    }
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                       FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        DeleteFileW(Path);
    return File;
}

static BOOL
FindSibling(
    _In_ const STORAGE_DEVICE_NUMBER *Tested,
    _Out_writes_(Count) PWSTR Path,
    _In_ SIZE_T Count)
{
    STORAGE_DEVICE_NUMBER Number;
    HANDLE Device;
    DWORD Bytes;
    ULONG i;
    BOOL Success;

    for (i = 1; i <= MAX_VOLUMES; i++)
    {
        swprintf(Path, Count, L"\\\\?\\GLOBALROOT\\Device\\HarddiskVolume%lu", i);
        Device = OpenDevice(Path);
        if (Device == INVALID_HANDLE_VALUE)
            continue;
        Success = DeviceIoControl(Device, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Bytes,
                                  NULL);
        CloseHandle(Device);
        if (Success && Number.DeviceType == Tested->DeviceType && Number.DeviceNumber == Tested->DeviceNumber &&
            Number.PartitionNumber != Tested->PartitionNumber)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static VOID
CheckTransfer(
    _In_ PCSTR Name,
    _In_ const DISK_PERFORMANCE *Before,
    _In_ const DISK_PERFORMANCE *After,
    _In_ BOOL Write,
    _In_ BOOL Counted)
{
    PCSTR Kind = Write ? "write" : "read";
    LONGLONG Bytes = Write ? After->BytesWritten.QuadPart - Before->BytesWritten.QuadPart
                           : After->BytesRead.QuadPart - Before->BytesRead.QuadPart;
    DWORD Count = Write ? After->WriteCount - Before->WriteCount : After->ReadCount - Before->ReadCount;

    if (Counted)
    {
        ok(Bytes >= TRANSFER_SIZE, "%s, %s: %I64d bytes\n", Name, Kind, Bytes);
        ok(Count != 0, "%s, %s: no request\n", Name, Kind);
    }
    else
    {
        ok(Bytes >= 0 && Bytes < TRANSFER_SIZE, "%s, %s: %I64d bytes\n", Name, Kind, Bytes);
    }
}

static VOID
TestAccounting(
    _In_ PCWSTR Volume,
    _In_ PCWSTR Disk,
    _In_opt_ PCWSTR Sibling,
    _In_ PCWSTR Folder)
{
    COUNTED_DEVICE Devices[3];
    DISK_PERFORMANCE Data[3][3];
    PCWSTR Paths[3] = { Volume, Disk, Sibling };
    static const PCSTR Names[3] = { "volume", "disk", "sibling" };
    const ULONG Count = Sibling != NULL ? 3 : 2;
    HANDLE File = CreateUniqueFile(Folder);
    PVOID Buffer = VirtualAlloc(NULL, TRANSFER_SIZE, MEM_COMMIT, PAGE_READWRITE);
    BOOL Success = File != INVALID_HANDLE_VALUE && Buffer != NULL;
    DWORD Moved;
    ULONG i, Step;

    ok(Buffer != NULL, "error %lu\n", GetLastError());
    for (i = 0; i < Count; i++)
        Success = OpenCounters(&Devices[i], Paths[i]) && Success;
    for (Step = 0; Step < 3 && Success; Step++)
    {
        Moved = 0;
        if (Step == 1)
            Success = WriteFile(File, Buffer, TRANSFER_SIZE, &Moved, NULL);
        else if (Step == 2)
            Success = SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 &&
                      ReadFile(File, Buffer, TRANSFER_SIZE, &Moved, NULL);
        ok(Success, "step %lu: error %lu\n", Step, GetLastError());
        ok(Moved == (Step != 0 ? TRANSFER_SIZE : 0), "step %lu: %lu bytes\n", Step, Moved);
        for (i = 0; i < Count && Success; i++)
            Success = ReadCounters(&Devices[i], &Data[Step][i]);
    }
    if (Success)
    {
        for (i = 0; i < Count; i++)
        {
            CheckTransfer(Names[i], &Data[0][i], &Data[1][i], TRUE, i != 2);
            CheckTransfer(Names[i], &Data[1][i], &Data[2][i], FALSE, i != 2);
        }
        ok(Data[1][0].WriteTime.QuadPart > Data[0][0].WriteTime.QuadPart, "volume: write time %I64d, then %I64d\n",
           Data[0][0].WriteTime.QuadPart, Data[1][0].WriteTime.QuadPart);
        ok(Data[2][0].IdleTime.QuadPart >= Data[0][0].IdleTime.QuadPart, "volume: idle %I64d, then %I64d\n",
           Data[0][0].IdleTime.QuadPart, Data[2][0].IdleTime.QuadPart);
    }
    for (i = 0; i < Count; i++)
        CloseCounters(&Devices[i]);
    if (Buffer != NULL)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static BOOL
GetDeviceNumber(
    _In_ PCWSTR Path,
    _Out_ STORAGE_DEVICE_NUMBER *Number)
{
    HANDLE Device = OpenDevice(Path);
    DWORD Bytes;
    BOOL Success;

    ok(Device != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    if (Device == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = DeviceIoControl(Device, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, Number, sizeof(*Number), &Bytes, NULL);
    ok(Success, "%ls: error %lu\n", Path, GetLastError());
    CloseHandle(Device);
    return Success;
}

START_TEST(DiskStatistics)
{
    WCHAR Windows[MAX_PATH], Drive[3], Volume[16], Disk[32], Target[MAX_PATH], Sibling[64], Folder[MAX_PATH];
    STORAGE_DEVICE_NUMBER Number, SiblingNumber;
    DWORD VolumeNumber;
    UINT Length;
    BOOL Success, HasSibling;

    Length = GetWindowsDirectoryW(Windows, ARRAYSIZE(Windows));
    ok(Length != 0 && Length < ARRAYSIZE(Windows), "length %u, error %lu\n", Length, GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(Windows))
        return;
    swprintf(Drive, ARRAYSIZE(Drive), L"%lc:", Windows[0]);
    swprintf(Volume, ARRAYSIZE(Volume), L"\\\\.\\%ls", Drive);
    Success = QueryDosDeviceW(Drive, Target, ARRAYSIZE(Target)) != 0;
    ok(Success, "%ls: error %lu\n", Drive, GetLastError());
    if (!Success)
        return;
    Success = swscanf(Target, L"\\Device\\HarddiskVolume%lu", &VolumeNumber) == 1;
    ok(Success, "%ls is '%ls'\n", Drive, Target);
    if (!Success || !GetDeviceNumber(Volume, &Number))
        return;
    swprintf(Disk, ARRAYSIZE(Disk), L"\\\\.\\PhysicalDrive%lu", Number.DeviceNumber);
    trace("Tested volume: %ls, %ls, disk %lu, partition %lu\n", Drive, Target, Number.DeviceNumber,
          Number.PartitionNumber);

    TestDevice(Disk, L"Partmgr ", Number.DeviceNumber, ERROR_INSUFFICIENT_BUFFER);
    TestDevice(Volume, L"VOLMGR  ", VolumeNumber, ERROR_INVALID_PARAMETER);
    HasSibling = FindSibling(&Number, Sibling, ARRAYSIZE(Sibling));
    if (!HasSibling)
    {
        skip("No other volume on disk %lu\n", Number.DeviceNumber);
    }
    else
    {
        if (!GetDeviceNumber(Sibling, &SiblingNumber))
            return;
        trace("Other volume: %ls, disk %lu, partition %lu\n", Sibling, SiblingNumber.DeviceNumber,
              SiblingNumber.PartitionNumber);
        ok(SiblingNumber.DeviceNumber == Number.DeviceNumber, "disk %lu, expected %lu\n", SiblingNumber.DeviceNumber,
           Number.DeviceNumber);
        ok(SiblingNumber.PartitionNumber != Number.PartitionNumber, "both are partition %lu\n",
           Number.PartitionNumber);
    }
    swprintf(Folder, ARRAYSIZE(Folder), L"%ls\\Temp", Windows);
    TestAccounting(Volume, Disk, HasSibling ? Sibling : NULL, Folder);
}
