/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for attaching ISO images through virtdisk.dll
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <apitest.h>
#include <winioctl.h>
#include <ntddstor.h>
#include <ntddcdrm.h>
#include <initguid.h>
#include <virtdisk.h>
#include <strsafe.h>
#include "IsoImage.h"

static WCHAR IsoPath[MAX_PATH];
static WCHAR JunkPath[MAX_PATH];
static WCHAR MissingPath[MAX_PATH];

UCHAR
FilePattern(
    _In_ ULONG Offset)
{
    return (UCHAR)(Offset * 7 + 3);
}

static
VOID
Put16Both(
    _Out_writes_(4) PUCHAR Buffer,
    _In_ USHORT Value)
{
    Buffer[0] = (UCHAR)Value;
    Buffer[1] = (UCHAR)(Value >> 8);
    Buffer[2] = (UCHAR)(Value >> 8);
    Buffer[3] = (UCHAR)Value;
}

static
VOID
Put32Le(
    _Out_writes_(4) PUCHAR Buffer,
    _In_ ULONG Value)
{
    Buffer[0] = (UCHAR)Value;
    Buffer[1] = (UCHAR)(Value >> 8);
    Buffer[2] = (UCHAR)(Value >> 16);
    Buffer[3] = (UCHAR)(Value >> 24);
}

static
VOID
Put32Be(
    _Out_writes_(4) PUCHAR Buffer,
    _In_ ULONG Value)
{
    Buffer[0] = (UCHAR)(Value >> 24);
    Buffer[1] = (UCHAR)(Value >> 16);
    Buffer[2] = (UCHAR)(Value >> 8);
    Buffer[3] = (UCHAR)Value;
}

static
VOID
Put32Both(
    _Out_writes_(8) PUCHAR Buffer,
    _In_ ULONG Value)
{
    Put32Le(Buffer, Value);
    Put32Be(Buffer + 4, Value);
}

static
VOID
PutString(
    _Out_writes_(Length) PUCHAR Buffer,
    _In_ ULONG Length,
    _In_z_ PCSTR String)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        Buffer[Index] = String[0] ? (UCHAR)*String++ : ' ';
}

static
ULONG
PutDirectoryRecord(
    _Out_writes_(64) PUCHAR Record,
    _In_ ULONG Extent,
    _In_ ULONG Size,
    _In_ UCHAR Flags,
    _In_reads_(NameLength) PCSTR Name,
    _In_ UCHAR NameLength)
{
    ULONG Length = 33 + NameLength + ((NameLength & 1) ? 0 : 1);

    ZeroMemory(Record, Length);
    Record[0] = (UCHAR)Length;
    Put32Both(Record + 2, Extent);
    Put32Both(Record + 10, Size);
    Record[18] = 126;
    Record[19] = 1;
    Record[20] = 1;
    Record[25] = Flags;
    Put16Both(Record + 28, 1);
    Record[32] = NameLength;
    CopyMemory(Record + 33, Name, NameLength);
    return Length;
}

static
VOID
PutDate(
    _Out_writes_(17) PUCHAR Buffer,
    _In_z_ PCSTR Digits)
{
    CopyMemory(Buffer, Digits, 16);
    Buffer[16] = 0;
}

BOOL
BuildIso(
    _In_z_ PCWSTR Path)
{
    PUCHAR Image;
    PUCHAR Sector;
    ULONG Offset;
    ULONG Index;
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    Image = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ISO_SECTORS * ISO_SECTOR);
    if (!Image)
        return FALSE;

    Sector = Image + 16 * ISO_SECTOR;
    Sector[0] = 1;
    CopyMemory(Sector + 1, "CD001", 5);
    Sector[6] = 1;
    PutString(Sector + 8, 32, "");
    PutString(Sector + 40, 32, "LNTTEST");
    Put32Both(Sector + 80, ISO_SECTORS);
    Put16Both(Sector + 120, 1);
    Put16Both(Sector + 124, 1);
    Put16Both(Sector + 128, ISO_SECTOR);
    Put32Both(Sector + 132, 10);
    Put32Le(Sector + 140, 18);
    Put32Be(Sector + 148, 19);
    PutDirectoryRecord(Sector + 156, 20, ISO_SECTOR, 2, "\0", 1);
    PutString(Sector + 190, 128, "");
    PutString(Sector + 318, 128, "");
    PutString(Sector + 446, 128, "");
    PutString(Sector + 574, 128, "");
    PutString(Sector + 702, 37, "");
    PutString(Sector + 739, 37, "");
    PutString(Sector + 776, 37, "");
    PutDate(Sector + 813, "2026010100000000");
    PutDate(Sector + 830, "2026010100000000");
    PutDate(Sector + 847, "0000000000000000");
    PutDate(Sector + 864, "0000000000000000");
    Sector[881] = 1;

    Sector = Image + 17 * ISO_SECTOR;
    Sector[0] = 255;
    CopyMemory(Sector + 1, "CD001", 5);
    Sector[6] = 1;

    Sector = Image + 18 * ISO_SECTOR;
    Sector[0] = 1;
    Put32Le(Sector + 2, 20);
    Sector[6] = 1;

    Sector = Image + 19 * ISO_SECTOR;
    Sector[0] = 1;
    Put32Be(Sector + 2, 20);
    Sector[7] = 1;

    Sector = Image + 20 * ISO_SECTOR;
    Offset = PutDirectoryRecord(Sector, 20, ISO_SECTOR, 2, "\0", 1);
    Offset += PutDirectoryRecord(Sector + Offset, 20, ISO_SECTOR, 2, "\1", 1);
    PutDirectoryRecord(Sector + Offset, ISO_FILE_SECTOR, ISO_FILE_SIZE, 0, "HELLO.TXT;1", 11);

    for (Index = 0; Index < ISO_FILE_SIZE; Index++)
        Image[ISO_FILE_SECTOR * ISO_SECTOR + Index] = FilePattern(Index);

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        HeapFree(GetProcessHeap(), 0, Image);
        return FALSE;
    }

    Result = WriteFile(File, Image, ISO_SECTORS * ISO_SECTOR, &Written, NULL) &&
             Written == ISO_SECTORS * ISO_SECTOR;
    CloseHandle(File);
    HeapFree(GetProcessHeap(), 0, Image);
    return Result;
}

static
BOOL
BuildJunk(
    _In_z_ PCWSTR Path)
{
    UCHAR Buffer[ISO_SECTOR];
    HANDLE File;
    DWORD Written;
    ULONG Index;
    BOOL Result = TRUE;

    ZeroMemory(Buffer, sizeof(Buffer));
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    for (Index = 0; Index < ISO_SECTORS && Result; Index++)
        Result = WriteFile(File, Buffer, sizeof(Buffer), &Written, NULL) && Written == sizeof(Buffer);
    CloseHandle(File);
    return Result;
}

static
BOOL
IsElevated(VOID)
{
    TOKEN_ELEVATION Elevation = { 0 };
    HANDLE Token;
    DWORD Size;
    BOOL Result = FALSE;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    if (GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size))
        Result = Elevation.TokenIsElevated != 0;
    CloseHandle(Token);
    return Result;
}

static
DWORD
OpenIso(
    _In_z_ PCWSTR Path,
    _In_ ULONG DeviceId,
    _In_ VIRTUAL_DISK_ACCESS_MASK Access,
    _Out_ PHANDLE Handle)
{
    VIRTUAL_STORAGE_TYPE StorageType;

    StorageType.DeviceId = DeviceId;
    StorageType.VendorId = DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN ?
                           VIRTUAL_STORAGE_TYPE_VENDOR_UNKNOWN :
                           VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    *Handle = NULL;
    return OpenVirtualDisk(&StorageType, Path, Access, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, Handle);
}

static
BOOL
GetDeviceNumber(
    _In_z_ PCWSTR Path,
    _Out_ PSTORAGE_DEVICE_NUMBER Number)
{
    HANDLE Device;
    DWORD Returned;
    BOOL Result;

    Device = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Device == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = DeviceIoControl(Device, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0,
                             Number, sizeof(*Number), &Returned, NULL);
    CloseHandle(Device);
    return Result;
}

static
WCHAR
FindDriveLetter(
    _In_ PSTORAGE_DEVICE_NUMBER Disk)
{
    STORAGE_DEVICE_NUMBER Number;
    WCHAR Root[] = L"A:\\";
    WCHAR Device[] = L"\\\\.\\A:";
    WCHAR Letter;

    for (Letter = L'A'; Letter <= L'Z'; Letter++)
    {
        Root[0] = Letter;
        Device[4] = Letter;
        if (GetDriveTypeW(Root) != DRIVE_CDROM)
            continue;
        if (!GetDeviceNumber(Device, &Number))
            continue;
        if (Number.DeviceType == Disk->DeviceType && Number.DeviceNumber == Disk->DeviceNumber)
            return Letter;
    }

    return 0;
}

static
WCHAR
WaitForDriveLetter(
    _In_ PSTORAGE_DEVICE_NUMBER Disk)
{
    ULONG Attempt;
    WCHAR Letter;

    for (Attempt = 0; Attempt < 150; Attempt++)
    {
        Letter = FindDriveLetter(Disk);
        if (Letter)
            return Letter;
        Sleep(100);
    }

    return 0;
}

static
BOOL
WaitForDeviceGone(
    _In_z_ PCWSTR Path)
{
    HANDLE Device;
    ULONG Attempt;

    for (Attempt = 0; Attempt < 150; Attempt++)
    {
        Device = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (Device == INVALID_HANDLE_VALUE)
            return TRUE;
        CloseHandle(Device);
        Sleep(100);
    }

    return FALSE;
}

static
VOID
TestReadFile(
    _In_ WCHAR Letter)
{
    WCHAR Path[] = L"A:\\HELLO.TXT";
    UCHAR Buffer[ISO_FILE_SIZE + 16];
    HANDLE File;
    DWORD Read = 0;
    ULONG Index;
    ULONG Mismatch = ~0UL;

    Path[0] = Letter;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %S failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    ok(ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL), "ReadFile failed with %lu\n", GetLastError());
    ok(Read == ISO_FILE_SIZE, "Read %lu bytes\n", Read);
    for (Index = 0; Index < Read && Index < ISO_FILE_SIZE; Index++)
    {
        if (Buffer[Index] != FilePattern(Index))
        {
            Mismatch = Index;
            break;
        }
    }
    ok(Mismatch == ~0UL, "File data differs at offset %lu\n", Mismatch);

    ok(!WriteFile(File, Buffer, 1, &Read, NULL), "WriteFile succeeded\n");
    CloseHandle(File);

    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File == INVALID_HANDLE_VALUE, "Opening %S for write succeeded\n", Path);
    ok(GetLastError() == ERROR_ACCESS_DENIED, "Opening the file for write gave %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static
VOID
TestRawDevice(
    _In_z_ PCWSTR Path)
{
    PUCHAR Buffer;
    HANDLE Device;
    DWORD Read;
    DWORD Returned;
    GET_LENGTH_INFORMATION Length;
    DISK_GEOMETRY Geometry;
    LARGE_INTEGER Position;
    BOOL Result;

    Buffer = VirtualAlloc(NULL, 4 * ISO_SECTOR, MEM_COMMIT, PAGE_READWRITE);
    ok(Buffer != NULL, "VirtualAlloc failed\n");
    if (!Buffer)
        return;

    Device = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         FILE_FLAG_NO_BUFFERING, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "Opening %S failed with %lu\n", Path, GetLastError());
    if (Device == INVALID_HANDLE_VALUE)
    {
        VirtualFree(Buffer, 0, MEM_RELEASE);
        return;
    }

    Result = DeviceIoControl(Device, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0, &Length, sizeof(Length), &Returned, NULL);
    ok(Result, "IOCTL_DISK_GET_LENGTH_INFO failed with %lu\n", GetLastError());
    if (Result)
        ok(Length.Length.QuadPart == ISO_SECTORS * ISO_SECTOR, "Length %I64d\n", Length.Length.QuadPart);

    Result = DeviceIoControl(Device, IOCTL_CDROM_GET_DRIVE_GEOMETRY, NULL, 0, &Geometry, sizeof(Geometry), &Returned, NULL);
    ok(Result, "IOCTL_CDROM_GET_DRIVE_GEOMETRY failed with %lu\n", GetLastError());
    if (Result)
    {
        ok(Geometry.BytesPerSector == ISO_SECTOR, "BytesPerSector %lu\n", Geometry.BytesPerSector);
        ok(Geometry.MediaType == RemovableMedia, "MediaType %d\n", Geometry.MediaType);
    }

    Position.QuadPart = 16 * ISO_SECTOR;
    ok(SetFilePointerEx(Device, Position, NULL, FILE_BEGIN), "SetFilePointerEx failed with %lu\n", GetLastError());
    Result = ReadFile(Device, Buffer, ISO_SECTOR, &Read, NULL);
    ok(Result && Read == ISO_SECTOR, "Reading sector 16 gave %d, %lu bytes, error %lu\n", Result, Read, GetLastError());
    ok(memcmp(Buffer + 1, "CD001", 5) == 0, "Sector 16 has no volume descriptor\n");

    Position.QuadPart = (ISO_SECTORS - 1) * ISO_SECTOR;
    SetFilePointerEx(Device, Position, NULL, FILE_BEGIN);
    Result = ReadFile(Device, Buffer, ISO_SECTOR, &Read, NULL);
    ok(Result && Read == ISO_SECTOR, "Reading the last sector gave %d, %lu bytes, error %lu\n", Result, Read, GetLastError());

    Position.QuadPart = (ISO_SECTORS - 1) * ISO_SECTOR;
    SetFilePointerEx(Device, Position, NULL, FILE_BEGIN);
    SetLastError(0xdeadbeef);
    Read = 0xdeadbeef;
    Result = ReadFile(Device, Buffer, 2 * ISO_SECTOR, &Read, NULL);
    ok(Result && Read == ISO_SECTOR, "Reading across the end gave %d, %lu bytes, error %lu\n", Result, Read, GetLastError());

    Position.QuadPart = ISO_SECTORS * ISO_SECTOR;
    SetFilePointerEx(Device, Position, NULL, FILE_BEGIN);
    SetLastError(0xdeadbeef);
    Read = 0xdeadbeef;
    Result = ReadFile(Device, Buffer, ISO_SECTOR, &Read, NULL);
    ok(Result && Read == 0, "Reading past the end gave %d, %lu bytes, error %lu\n", Result, Read, GetLastError());

    Position.QuadPart = 0;
    SetFilePointerEx(Device, Position, NULL, FILE_BEGIN);
    SetLastError(0xdeadbeef);
    Result = WriteFile(Device, Buffer, ISO_SECTOR, &Read, NULL);
    ok(!Result, "Writing the device succeeded\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "Writing the device gave error %lu\n", GetLastError());

    CloseHandle(Device);
    VirtualFree(Buffer, 0, MEM_RELEASE);
}

static
VOID
TestOpenErrors(VOID)
{
    VIRTUAL_STORAGE_TYPE StorageType;
    HANDLE Handle;
    HANDLE Locked;
    DWORD Error;

    Error = OpenIso(MissingPath, VIRTUAL_STORAGE_TYPE_DEVICE_ISO, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_FILE_NOT_FOUND, "Opening a missing file gave %lu\n", Error);
    ok(Handle == NULL, "Handle %p\n", Handle);

    Error = OpenIso(JunkPath, VIRTUAL_STORAGE_TYPE_DEVICE_ISO, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_FILE_CORRUPT, "Opening a file with no volume descriptor gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        CloseHandle(Handle);
    }

    Error = OpenIso(IsoPath, VIRTUAL_STORAGE_TYPE_DEVICE_ISO, VIRTUAL_DISK_ACCESS_ALL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "Opening an ISO with VIRTUAL_DISK_ACCESS_ALL gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = OpenIso(IsoPath, VIRTUAL_STORAGE_TYPE_DEVICE_ISO, VIRTUAL_DISK_ACCESS_ATTACH_RW, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "Opening an ISO with VIRTUAL_DISK_ACCESS_ATTACH_RW gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = OpenIso(IsoPath, VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_SUCCESS, "Opening an ISO with VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = OpenIso(IsoPath, VIRTUAL_STORAGE_TYPE_DEVICE_VHD, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_FILE_CORRUPT, "Opening an ISO as a VHD gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    StorageType.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
    StorageType.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_UNKNOWN;
    Error = OpenVirtualDisk(&StorageType, IsoPath, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_SUCCESS, "Opening an ISO with VIRTUAL_STORAGE_TYPE_VENDOR_UNKNOWN gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);

    Error = OpenVirtualDisk(NULL, IsoPath, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    ok(Error == ERROR_INVALID_PARAMETER, "Opening with no storage type gave %lu\n", Error);

    Locked = CreateFileW(IsoPath, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Locked != INVALID_HANDLE_VALUE, "Locking the ISO failed with %lu\n", GetLastError());
    Error = OpenIso(IsoPath, VIRTUAL_STORAGE_TYPE_DEVICE_ISO, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_SHARING_VIOLATION, "Opening a locked ISO gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        CloseHandle(Handle);
    if (Locked != INVALID_HANDLE_VALUE)
        CloseHandle(Locked);
}

static
VOID
TestUnattachedHandle(
    _In_ HANDLE Handle)
{
    GET_VIRTUAL_DISK_INFO Info;
    WCHAR Path[MAX_PATH];
    ULONG Size;
    ULONG Used;
    DWORD Error;

    Size = sizeof(Path);
    Error = GetVirtualDiskPhysicalPath(Handle, &Size, Path);
    ok(Error == ERROR_DEV_NOT_EXIST, "GetVirtualDiskPhysicalPath before attaching gave %lu\n", Error);

    Error = DetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_NOT_READY, "DetachVirtualDisk before attaching gave %lu\n", Error);

    ZeroMemory(&Info, sizeof(Info));
    Info.Version = GET_VIRTUAL_DISK_INFO_SIZE;
    Size = sizeof(Info);
    Used = 0;
    Error = GetVirtualDiskInformation(Handle, &Size, &Info, &Used);
    ok(Error == ERROR_SUCCESS, "GET_VIRTUAL_DISK_INFO_SIZE gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(Used == sizeof(Info), "SizeUsed %lu\n", Used);
        ok(Info.Size.BlockSize == 0, "BlockSize %lu\n", Info.Size.BlockSize);
        ok(Info.Size.VirtualSize == ISO_SECTORS * ISO_SECTOR, "VirtualSize %I64u\n", Info.Size.VirtualSize);
        ok(Info.Size.PhysicalSize == ISO_SECTORS * ISO_SECTOR, "PhysicalSize %I64u\n", Info.Size.PhysicalSize);
        ok(Info.Size.SectorSize == ISO_SECTOR, "SectorSize %lu\n", Info.Size.SectorSize);
    }

    ZeroMemory(&Info, sizeof(Info));
    Info.Version = GET_VIRTUAL_DISK_INFO_VIRTUAL_STORAGE_TYPE;
    Size = sizeof(Info);
    Used = 0;
    Error = GetVirtualDiskInformation(Handle, &Size, &Info, &Used);
    ok(Error == ERROR_SUCCESS, "GET_VIRTUAL_DISK_INFO_VIRTUAL_STORAGE_TYPE gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(Info.VirtualStorageType.DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO, "DeviceId %lu\n", Info.VirtualStorageType.DeviceId);
        ok(IsEqualGUID(&Info.VirtualStorageType.VendorId, &VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT), "Wrong vendor\n");
        ok(Used == sizeof(Info), "SizeUsed %lu\n", Used);
    }

    ZeroMemory(&Info, sizeof(Info));
    Info.Version = GET_VIRTUAL_DISK_INFO_IDENTIFIER;
    Size = sizeof(Info);
    Error = GetVirtualDiskInformation(Handle, &Size, &Info, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "GET_VIRTUAL_DISK_INFO_IDENTIFIER gave %lu\n", Error);

    ZeroMemory(&Info, sizeof(Info));
    Info.Version = GET_VIRTUAL_DISK_INFO_SIZE;
    Size = 4;
    Error = GetVirtualDiskInformation(Handle, &Size, &Info, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "GET_VIRTUAL_DISK_INFO_SIZE with 4 bytes gave %lu\n", Error);
    ok(Size == 4, "Size %lu\n", Size);
}

static
VOID
TestSecondHandle(
    _In_ HANDLE Second,
    _In_z_ PCWSTR FirstPath)
{
    HANDLE Device;
    WCHAR Path[MAX_PATH];
    ULONG Size;
    DWORD Error;

    Size = sizeof(Path);
    ZeroMemory(Path, sizeof(Path));
    Error = GetVirtualDiskPhysicalPath(Second, &Size, Path);
    ok(Error == ERROR_SUCCESS, "GetVirtualDiskPhysicalPath through a second unattached handle gave %lu\n", Error);
    ok(_wcsicmp(Path, FirstPath) == 0, "Second handle path %S, first %S\n", Path, FirstPath);

    Error = AttachVirtualDisk(Second, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "Attaching an attached ISO through a second handle gave %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    Size = sizeof(Path);
    ZeroMemory(Path, sizeof(Path));
    Error = GetVirtualDiskPhysicalPath(Second, &Size, Path);
    ok(Error == ERROR_SUCCESS, "GetVirtualDiskPhysicalPath through the second handle gave %lu\n", Error);
    ok(_wcsicmp(Path, FirstPath) != 0, "The second attachment reuses %S\n", Path);

    Error = DetachVirtualDisk(Second, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_SUCCESS, "Detaching through the second handle gave %lu\n", Error);
    ok(WaitForDeviceGone(Path), "%S is still present after detaching\n", Path);

    Device = CreateFileW(FirstPath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "%S is gone after detaching the second attachment: %lu\n", FirstPath, GetLastError());
    if (Device != INVALID_HANDLE_VALUE)
        CloseHandle(Device);
}

static
VOID
TestAttach(VOID)
{
    STORAGE_DEVICE_NUMBER Number;
    HANDLE Handle;
    HANDLE Second;
    WCHAR Path[MAX_PATH];
    WCHAR Letter;
    ULONG Size;
    ULONG RequiredSize;
    DWORD Error;

    Error = OpenIso(IsoPath, VIRTUAL_STORAGE_TYPE_DEVICE_ISO, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_SUCCESS, "Opening the ISO gave %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    ok(Handle != NULL && Handle != INVALID_HANDLE_VALUE, "Handle %p\n", Handle);

    TestUnattachedHandle(Handle);

    Error = AttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_NONE, 0, NULL, NULL);
    ok(Error == ERROR_ACCESS_DENIED, "Attaching without ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        DetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);

    Error = AttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "Attaching the ISO gave %lu\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return;
    }

    Error = AttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SHARING_VIOLATION, "Attaching the same handle twice gave %lu\n", Error);

    Size = 2;
    Error = GetVirtualDiskPhysicalPath(Handle, &Size, Path);
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "GetVirtualDiskPhysicalPath with 2 bytes gave %lu\n", Error);
    RequiredSize = Size;

    Size = sizeof(Path);
    ZeroMemory(Path, sizeof(Path));
    Error = GetVirtualDiskPhysicalPath(Handle, &Size, Path);
    ok(Error == ERROR_SUCCESS, "GetVirtualDiskPhysicalPath gave %lu\n", Error);
    trace("Physical path %S, size %lu\n", Path, Size);
    ok(Size == (wcslen(Path) + 1) * sizeof(WCHAR), "Size %lu for %S\n", Size, Path);
    ok(RequiredSize == Size, "Required size %lu, size %lu\n", RequiredSize, Size);
    ok(_wcsnicmp(Path, L"\\\\.\\CDROM", 9) == 0, "Physical path %S\n", Path);

    Error = OpenIso(IsoPath, VIRTUAL_STORAGE_TYPE_DEVICE_ISO, VIRTUAL_DISK_ACCESS_READ, &Second);
    ok(Error == ERROR_SUCCESS, "Opening an attached ISO gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        TestSecondHandle(Second, Path);
        CloseHandle(Second);
    }

    ok(!DeleteFileW(IsoPath), "Deleting an attached ISO succeeded\n");
    ok(GetLastError() == ERROR_SHARING_VIOLATION, "Deleting an attached ISO gave %lu\n", GetLastError());

    ok(GetDeviceNumber(Path, &Number), "IOCTL_STORAGE_GET_DEVICE_NUMBER failed with %lu\n", GetLastError());
    ok(Number.DeviceType == FILE_DEVICE_CD_ROM, "DeviceType 0x%lx\n", Number.DeviceType);

    TestRawDevice(Path);

    Letter = WaitForDriveLetter(&Number);
    ok(Letter != 0, "No drive letter for %S\n", Path);
    if (Letter)
    {
        trace("Drive letter %C\n", Letter);
        TestReadFile(Letter);
    }

    Error = DetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_SUCCESS, "DetachVirtualDisk gave %lu\n", Error);
    ok(WaitForDeviceGone(Path), "%S is still present after detaching\n", Path);
    if (Letter)
        ok(FindDriveLetter(&Number) == 0, "Drive %C is still present after detaching\n", Letter);

    Error = DetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_NOT_READY, "Detaching twice gave %lu\n", Error);

    Error = AttachVirtualDisk(Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "Attaching again after detaching gave %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Size = sizeof(Path);
        Error = GetVirtualDiskPhysicalPath(Handle, &Size, Path);
        ok(Error == ERROR_SUCCESS, "GetVirtualDiskPhysicalPath gave %lu\n", Error);
        CloseHandle(Handle);
        ok(WaitForDeviceGone(Path), "%S is still present after closing the handle\n", Path);
    }
    else
    {
        CloseHandle(Handle);
    }
}

static
VOID
TestPermanent(VOID)
{
    HANDLE Handle;
    HANDLE Device;
    WCHAR Path[MAX_PATH];
    ULONG Size;
    DWORD Error;

    Error = OpenIso(IsoPath, VIRTUAL_STORAGE_TYPE_DEVICE_ISO, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_SUCCESS, "Opening the ISO gave %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    Error = AttachVirtualDisk(Handle, NULL,
                              ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY | ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME,
                              0, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "Attaching with permanent lifetime gave %lu\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Handle);
        return;
    }

    Size = sizeof(Path);
    Error = GetVirtualDiskPhysicalPath(Handle, &Size, Path);
    ok(Error == ERROR_SUCCESS, "GetVirtualDiskPhysicalPath gave %lu\n", Error);
    CloseHandle(Handle);

    Sleep(2000);
    Device = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "%S is gone after closing the handle: %lu\n", Path, GetLastError());
    if (Device != INVALID_HANDLE_VALUE)
        CloseHandle(Device);

    Error = OpenIso(IsoPath, VIRTUAL_STORAGE_TYPE_DEVICE_ISO, VIRTUAL_DISK_ACCESS_READ, &Handle);
    ok(Error == ERROR_SUCCESS, "Opening the attached ISO gave %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    Size = sizeof(Path);
    Error = GetVirtualDiskPhysicalPath(Handle, &Size, Path);
    ok(Error == ERROR_SUCCESS, "GetVirtualDiskPhysicalPath through a new handle gave %lu\n", Error);

    Error = DetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    ok(Error == ERROR_SUCCESS, "DetachVirtualDisk through a new handle gave %lu\n", Error);
    ok(WaitForDeviceGone(Path), "%S is still present after detaching\n", Path);
    CloseHandle(Handle);
}

START_TEST(Iso)
{
    WCHAR Directory[MAX_PATH];

    ok(GetTempPathW(ARRAYSIZE(Directory), Directory) != 0, "GetTempPathW failed\n");
    StringCchPrintfW(IsoPath, ARRAYSIZE(IsoPath), L"%svirtdisk_apitest.iso", Directory);
    StringCchPrintfW(JunkPath, ARRAYSIZE(JunkPath), L"%svirtdisk_apitest_junk.iso", Directory);
    StringCchPrintfW(MissingPath, ARRAYSIZE(MissingPath), L"%svirtdisk_apitest_missing.iso", Directory);
    DeleteFileW(MissingPath);

    trace("Elevated: %d\n", IsElevated());

    if (!BuildIso(IsoPath) || !BuildJunk(JunkPath))
    {
        skip("Cannot write the test images to %S\n", Directory);
        return;
    }

    TestOpenErrors();
    TestAttach();
    TestPermanent();

    DeleteFileW(IsoPath);
    DeleteFileW(JunkPath);
}
