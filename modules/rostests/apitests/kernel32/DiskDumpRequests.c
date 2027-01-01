/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Disks and storage adapters give no crash dump data to a program and check the length of short replies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <winioctl.h>
#include <ntddstor.h>
#include <ntddscsi.h>

#define IOCTL_LNT_STORAGE_GET_DUMP_INTERFACE CTL_CODE(FILE_DEVICE_MASS_STORAGE, 0x900, METHOD_BUFFERED, FILE_ANY_ACCESS)

static
BOOL
Send(
    _In_ HANDLE hDevice,
    _In_ DWORD Code,
    _Inout_updates_bytes_(Size) PDWORD Buffer,
    _In_ DWORD Size,
    _In_ DWORD InputLength,
    _In_ DWORD OutputLength,
    _Out_ PDWORD Changed)
{
    DWORD Copy[64], Returned = 0, i;
    BOOL Ret;

    CopyMemory(Copy, Buffer, Size);
    SetLastError(ERROR_SUCCESS);
    Ret = DeviceIoControl(hDevice, Code, Buffer, InputLength, Buffer, OutputLength, &Returned, NULL);
    for (*Changed = 0, i = 0; i < Size / sizeof(DWORD); i++)
        *Changed += Copy[i] != Buffer[i];
    return Ret;
}

static
VOID
TestDevice(
    _In_ PCWSTR Path,
    _In_ BOOL Disk)
{
    DWORD Buffer[64], Changed, Error, Length, i;
    HANDLE hDevice;
    BOOL Ret;

    hDevice = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hDevice == INVALID_HANDLE_VALUE)
        return;
    trace("%ls\n", Path);

    ZeroMemory(Buffer, sizeof(Buffer));
    Buffer[3] = Buffer[4] = 512;
    Ret = Send(hDevice, IOCTL_LNT_STORAGE_GET_DUMP_INTERFACE, Buffer, sizeof(Buffer), sizeof(Buffer), sizeof(Buffer), &Changed);
    trace("dump interface: %d, error %lu\n", Ret, GetLastError());
    ok(!Ret, "%ls gave its dump interface\n", Path);
    ok(Changed == 0, "%ls: %lu words of the dump interface were written\n", Path, Changed);

    FillMemory(Buffer, sizeof(Buffer), 0xcc);
    Ret = Send(hDevice, IOCTL_SCSI_GET_DUMP_POINTERS, Buffer, sizeof(Buffer), 0, sizeof(Buffer), &Changed);
    trace("dump pointers: %d, error %lu\n", Ret, GetLastError());
    ok(!Ret, "%ls gave its dump pointers\n", Path);
    ok(Changed == 0, "%ls: %lu words of the dump pointers were written\n", Path, Changed);

    for (Length = 0; Disk && Length < sizeof(SCSI_ADDRESS); Length++)
    {
        FillMemory(Buffer, sizeof(Buffer), 0xcc);
        Ret = Send(hDevice, IOCTL_SCSI_GET_ADDRESS, Buffer, sizeof(Buffer), 0, Length, &Changed);
        Error = GetLastError();
        ok(!Ret, "%ls: an address fits in %lu bytes\n", Path, Length);
        ok(Error == ERROR_INSUFFICIENT_BUFFER, "%ls, %lu bytes: error %lu\n", Path, Length, Error);
        ok(Changed == 0, "%ls, %lu bytes: %lu words were written\n", Path, Length, Changed);
    }

    for (i = 0; Disk && i <= sizeof(STORAGE_DESCRIPTOR_HEADER); i++)
    {
        PSTORAGE_PROPERTY_QUERY Query = (PSTORAGE_PROPERTY_QUERY)Buffer;

        ZeroMemory(Buffer, sizeof(Buffer));
        Query->PropertyId = StorageAdapterProperty;
        Query->QueryType = PropertyStandardQuery;
        Ret = Send(hDevice, IOCTL_STORAGE_QUERY_PROPERTY, Buffer, sizeof(Buffer), sizeof(*Query), i, &Changed);
        trace("adapter property, %lu bytes: %d, error %lu\n", i, Ret, GetLastError());
        ok(Ret == (i >= sizeof(STORAGE_DESCRIPTOR_HEADER)), "%ls: adapter property in %lu bytes returned %d\n", Path, i, Ret);
    }
    CloseHandle(hDevice);
}

START_TEST(DiskDumpRequests)
{
    WCHAR Path[32];
    ULONG i;

    for (i = 0; i < 8; i++)
    {
        StringCchPrintfW(Path, _countof(Path), L"\\\\.\\PhysicalDrive%lu", i);
        TestDevice(Path, TRUE);
        StringCchPrintfW(Path, _countof(Path), L"\\\\.\\Scsi%lu:", i);
        TestDevice(Path, FALSE);
    }
}
