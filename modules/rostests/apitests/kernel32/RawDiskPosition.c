/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reads of a whole disk or a volume move the file position by what they read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/iofuncs.h>

#define BLOCK 4096

static
BOOL
IsMounted(
    _In_ PCWSTR Path)
{
    FILE_FS_DEVICE_INFORMATION Device = { 0 };
    IO_STATUS_BLOCK IoStatus;
    HANDLE hDevice;
    NTSTATUS Status;

    hDevice = CreateFileW(Path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(hDevice != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    Status = NtQueryVolumeInformationFile(hDevice, &IoStatus, &Device, sizeof(Device), FileFsDeviceInformation);
    ok(Status == STATUS_SUCCESS, "%ls: the device query returned %lx\n", Path, Status);
    CloseHandle(hDevice);
    return (Device.Characteristics & FILE_DEVICE_IS_MOUNTED) != 0;
}

static
VOID
TestFileSystem(
    _In_ HANDLE hDevice,
    _In_ PCWSTR Path,
    _In_ DWORD Flags)
{
    union
    {
        FILE_FS_ATTRIBUTE_INFORMATION Info;
        BYTE Bytes[sizeof(FILE_FS_ATTRIBUTE_INFORMATION) + 32 * sizeof(WCHAR)];
    } Buffer;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    ZeroMemory(&Buffer, sizeof(Buffer));
    Status = NtQueryVolumeInformationFile(hDevice, &IoStatus, &Buffer, sizeof(Buffer), FileFsAttributeInformation);
    ok(Status == STATUS_SUCCESS, "%ls, flags %lx: the file system query returned %lx\n", Path, Flags, Status);
    ok(Buffer.Info.FileSystemNameLength == 3 * sizeof(WCHAR) && !memcmp(Buffer.Info.FileSystemName, L"RAW", 3 * sizeof(WCHAR)),
       "%ls, flags %lx: the file system is '%.*ls'\n", Path, Flags,
       (int)(Buffer.Info.FileSystemNameLength / sizeof(WCHAR)), Buffer.Info.FileSystemName);
}

static
VOID
TestDevice(
    _In_ PCWSTR Path,
    _In_ BOOL WholeDisk,
    _In_ DWORD Flags,
    _In_ DWORD Length)
{
    LARGE_INTEGER Start, Position, Zero = { 0 };
    PBYTE Buffer, Direct;
    OVERLAPPED Overlapped;
    HANDLE hDevice;
    LONGLONG Expected = BLOCK;
    DWORD Read, i;
    BOOL Ret;

    hDevice = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, Flags, NULL);
    if (hDevice == INVALID_HANDLE_VALUE)
    {
        skip("%ls: error %lu\n", Path, GetLastError());
        return;
    }

    if (WholeDisk)
    {
        ok(IsMounted(Path), "%ls, flags %lx: an open disk is not mounted\n", Path, Flags);
        TestFileSystem(hDevice, Path, Flags);
    }

    Buffer = VirtualAlloc(NULL, Length, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Direct = VirtualAlloc(NULL, Length, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (Buffer == NULL || Direct == NULL)
    {
        skip("Out of memory\n");
        if (Buffer != NULL)
            VirtualFree(Buffer, 0, MEM_RELEASE);
        if (Direct != NULL)
            VirtualFree(Direct, 0, MEM_RELEASE);
        CloseHandle(hDevice);
        return;
    }

    Start.QuadPart = BLOCK;
    Ret = SetFilePointerEx(hDevice, Start, &Position, FILE_BEGIN);
    ok(Ret && Position.QuadPart == BLOCK, "%ls: the position was set to %I64d\n", Path, Position.QuadPart);

    for (i = 0; i < 3; i++)
    {
        LONGLONG Offset = Expected;

        FillMemory(Buffer, Length, 0xcc);
        Read = 0;
        Ret = ReadFile(hDevice, Buffer, Length, &Read, NULL);
        ok(Ret && Read == Length, "%ls, flags %lx, read %lu: %d, %lu bytes, error %lu\n", Path, Flags, i, Ret, Read, GetLastError());

        Position.QuadPart = -1;
        Ret = SetFilePointerEx(hDevice, Zero, &Position, FILE_CURRENT);
        Expected = Offset + Length;
        ok(Ret && Position.QuadPart == Expected, "%ls, flags %lx, %lu bytes, read %lu: the position is %I64d, expected %I64d\n",
           Path, Flags, Length, i, Position.QuadPart, Expected);

        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.Offset = (DWORD)Offset;
        Overlapped.OffsetHigh = (DWORD)(Offset >> 32);
        Read = 0;
        Ret = ReadFile(hDevice, Direct, Length, &Read, &Overlapped);
        ok(Ret && Read == Length, "%ls, read at %I64d: %d, %lu bytes, error %lu\n", Path, Offset, Ret, Read, GetLastError());
        ok(!memcmp(Buffer, Direct, Length), "%ls, flags %lx, %lu bytes: read %lu did not come from %I64d\n", Path, Flags, Length, i, Offset);

        Position.QuadPart = -1;
        Ret = SetFilePointerEx(hDevice, Zero, &Position, FILE_CURRENT);
        if (WholeDisk)
            Expected += Length;
        ok(Ret && Position.QuadPart == Expected, "%ls, flags %lx: a read at %I64d left the position at %I64d, expected %I64d\n",
           Path, Flags, Offset, Position.QuadPart, Expected);
    }

    VirtualFree(Buffer, 0, MEM_RELEASE);
    VirtualFree(Direct, 0, MEM_RELEASE);
    CloseHandle(hDevice);
}

START_TEST(RawDiskPosition)
{
    WCHAR Module[MAX_PATH], Volume[] = L"\\\\.\\C:", Disk[] = L"\\\\.\\PhysicalDrive0";
    HANDLE hDevice;
    ULONG i;

    for (i = 0; i < 4; i++)
    {
        Disk[_countof(Disk) - 2] = (WCHAR)(L'0' + i);
        hDevice = CreateFileW(Disk, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (hDevice == INVALID_HANDLE_VALUE)
            continue;
        CloseHandle(hDevice);

        trace("%ls: mounted before the test: %d\n", Disk, IsMounted(Disk));
        TestDevice(Disk, TRUE, FILE_FLAG_NO_BUFFERING, BLOCK);
        trace("%ls: mounted after the first open: %d\n", Disk, IsMounted(Disk));
        TestDevice(Disk, TRUE, FILE_FLAG_NO_BUFFERING, 1 << 20);
        TestDevice(Disk, TRUE, 0, BLOCK);
    }

    if (GetModuleFileNameW(NULL, Module, _countof(Module)) && Module[1] == L':')
        Volume[4] = Module[0];
    TestDevice(Volume, FALSE, FILE_FLAG_NO_BUFFERING, BLOCK);
    TestDevice(Volume, FALSE, FILE_FLAG_NO_BUFFERING, 1 << 20);
    TestDevice(Volume, FALSE, 0, BLOCK);
}
