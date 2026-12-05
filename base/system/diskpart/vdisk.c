/*
 * PROJECT:     LiberNT DiskPart
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Virtual disk commands
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "diskpart.h"

#include <virtdisk.h>
#include "vdiskres.h"

#define VDISK_FAILURE ((EXIT_CODE)E_INVALIDARG)

static WCHAR VdiskPath[MAX_PATH];

static const GUID VdiskVendorMicrosoft =
    { 0xec984aec, 0xa0f9, 0x47e9, { 0x90, 0x1f, 0x71, 0x41, 0x5a, 0x66, 0x34, 0x5b } };

static
BOOL
VdiskHasOption(
    _In_ INT argc,
    _In_ PWSTR *argv,
    _In_ PCWSTR Name)
{
    INT Index;

    for (Index = 2; Index < argc; Index++)
    {
        if (!_wcsicmp(argv[Index], Name))
            return TRUE;
    }
    return FALSE;
}

static
BOOL
VdiskOption(
    _In_ INT argc,
    _In_ PWSTR *argv,
    _In_ PCWSTR Name,
    _Out_writes_(Count) PWSTR Value,
    _In_ ULONG Count)
{
    SIZE_T NameLength = wcslen(Name);
    PCWSTR Text;
    SIZE_T Length;
    INT Index;

    for (Index = 2; Index < argc; Index++)
    {
        if (_wcsnicmp(argv[Index], Name, NameLength) || argv[Index][NameLength] != L'=')
            continue;
        Text = argv[Index] + NameLength + 1;
        Length = wcslen(Text);
        if (Length >= 2 && Text[0] == L'"' && Text[Length - 1] == L'"')
        {
            Text++;
            Length -= 2;
        }
        if (!Length || Length >= Count)
            return FALSE;
        memcpy(Value, Text, Length * sizeof(WCHAR));
        Value[Length] = UNICODE_NULL;
        return TRUE;
    }
    return FALSE;
}

static
PCWSTR
VdiskString(
    _In_ UINT Id,
    _Out_writes_(Count) PWSTR Buffer,
    _In_ ULONG Count)
{
    if (!LoadStringW(GetModuleHandleW(NULL), Id, Buffer, Count))
        Buffer[0] = UNICODE_NULL;
    return Buffer;
}

static
EXIT_CODE
VdiskFail(
    _In_ INT argc,
    _In_ PWSTR *argv,
    _In_ UINT Message)
{
    ConResPuts(StdErr, Message);
    return VdiskHasOption(argc, argv, L"noerr") ? EXIT_SUCCESS : VDISK_FAILURE;
}

static
BOOL
VdiskStorageType(
    _In_ PCWSTR Path,
    _Out_ PVIRTUAL_STORAGE_TYPE Type)
{
    PCWSTR Extension = wcsrchr(Path, L'.');

    Type->VendorId = VdiskVendorMicrosoft;
    if (Extension && !_wcsicmp(Extension, L".vhd"))
        Type->DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
    else if (Extension && !_wcsicmp(Extension, L".vhdx"))
        Type->DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_VHDX;
    else
        return FALSE;
    return TRUE;
}

static
DWORD
VdiskOpen(
    _In_ VIRTUAL_DISK_ACCESS_MASK Mask,
    _Out_ PHANDLE Handle)
{
    VIRTUAL_STORAGE_TYPE Type;

    if (!VdiskStorageType(VdiskPath, &Type))
        return ERROR_INVALID_PARAMETER;
    return OpenVirtualDisk(&Type, VdiskPath, Mask, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, Handle);
}

static
VOID
VdiskFormatSize(
    _In_ ULONGLONG Bytes,
    _Out_writes_(Count) PWSTR Text,
    _In_ ULONG Count)
{
    static const UINT Units[] = { IDS_UNIT_B, IDS_UNIT_KB, IDS_UNIT_MB, IDS_UNIT_GB, IDS_UNIT_TB };
    WCHAR Name[16];
    ULONG Unit = 0;

    while (Unit + 1 < ARRAYSIZE(Units) && Bytes >= 10240)
    {
        Bytes /= 1024;
        Unit++;
    }
    StringCchPrintfW(Text, Count, L"%I64u %s", Bytes, VdiskString(Units[Unit], Name, ARRAYSIZE(Name)));
}

static
BOOL
VdiskDiskNumber(
    _In_ HANDLE Handle,
    _Out_ PULONG Number)
{
    WCHAR Path[MAX_PATH];
    ULONG Size = sizeof(Path);
    PCWSTR Digits;

    if (GetVirtualDiskPhysicalPath(Handle, &Size, Path) != ERROR_SUCCESS)
        return FALSE;
    Digits = Path + wcslen(Path);
    while (Digits > Path && iswdigit(Digits[-1]))
        Digits--;
    if (!*Digits || _wcsnicmp(Path, L"\\\\.\\PhysicalDrive", 17))
        return FALSE;
    *Number = wcstoul(Digits, NULL, 10);
    return TRUE;
}

EXIT_CODE
SelectVdisk(
    _In_ INT argc,
    _In_ PWSTR *argv)
{
    WCHAR Path[MAX_PATH];
    VIRTUAL_STORAGE_TYPE Type;
    HANDLE Handle;
    DWORD Attributes;

    if (!VdiskOption(argc, argv, L"file", Path, ARRAYSIZE(Path)))
        return VdiskFail(argc, argv, IDS_VDISK_INVALID_ARGS);
    Attributes = GetFileAttributesW(Path);
    if (Attributes == INVALID_FILE_ATTRIBUTES || (Attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        !VdiskStorageType(Path, &Type))
    {
        return VdiskFail(argc, argv, IDS_VDISK_NOT_FOUND);
    }
    if (OpenVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_GET_INFO, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL,
                        &Handle) != ERROR_SUCCESS)
    {
        return VdiskFail(argc, argv, IDS_VDISK_OPEN_FAILED);
    }
    CloseHandle(Handle);
    StringCchCopyW(VdiskPath, ARRAYSIZE(VdiskPath), Path);
    ConResPuts(StdOut, IDS_VDISK_SELECTED);
    return EXIT_SUCCESS;
}

EXIT_CODE
AttachVdisk(
    _In_ INT argc,
    _In_ PWSTR *argv)
{
    BOOL ReadOnly = VdiskHasOption(argc, argv, L"readonly");
    ATTACH_VIRTUAL_DISK_FLAG Flags = ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME;
    HANDLE Handle;
    DWORD Error;

    if (!VdiskPath[0])
        return VdiskFail(argc, argv, IDS_VDISK_NONE_SELECTED);
    if (ReadOnly)
        Flags |= ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY;
    Error = VdiskOpen(ReadOnly ? VIRTUAL_DISK_ACCESS_ATTACH_RO | VIRTUAL_DISK_ACCESS_GET_INFO
                               : VIRTUAL_DISK_ACCESS_ATTACH_RW | VIRTUAL_DISK_ACCESS_GET_INFO,
                      &Handle);
    if (Error != ERROR_SUCCESS)
        return VdiskFail(argc, argv, IDS_VDISK_OPEN_FAILED);
    Error = AttachVirtualDisk(Handle, NULL, Flags, 0, NULL, NULL);
    CloseHandle(Handle);
    if (Error != ERROR_SUCCESS)
        return VdiskFail(argc, argv, IDS_VDISK_ATTACH_FAILED);
    ConResPuts(StdOut, IDS_VDISK_ATTACHED);
    return EXIT_SUCCESS;
}

EXIT_CODE
DetachVdisk(
    _In_ INT argc,
    _In_ PWSTR *argv)
{
    HANDLE Handle;
    DWORD Error;

    if (!VdiskPath[0])
        return VdiskFail(argc, argv, IDS_VDISK_NONE_SELECTED);
    Error = VdiskOpen(VIRTUAL_DISK_ACCESS_DETACH | VIRTUAL_DISK_ACCESS_GET_INFO, &Handle);
    if (Error != ERROR_SUCCESS)
        return VdiskFail(argc, argv, IDS_VDISK_OPEN_FAILED);
    Error = DetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    CloseHandle(Handle);
    if (Error != ERROR_SUCCESS)
        return VdiskFail(argc, argv, IDS_VDISK_NOT_ATTACHED);
    ConResPuts(StdOut, IDS_VDISK_DETACHED);
    return EXIT_SUCCESS;
}

EXIT_CODE
DetailVdisk(
    _In_ INT argc,
    _In_ PWSTR *argv)
{
    GET_VIRTUAL_DISK_INFO Info;
    WCHAR Virtual[32], Physical[32], Guid[40], Parent[MAX_PATH], Word[64];
    VIRTUAL_STORAGE_TYPE Type;
    ULONG Size, DiskNumber;
    BOOL Attached, Child = FALSE;
    HANDLE Handle;

    if (!VdiskPath[0])
        return VdiskFail(argc, argv, IDS_VDISK_NONE_SELECTED);
    if (VdiskOpen(VIRTUAL_DISK_ACCESS_GET_INFO, &Handle) != ERROR_SUCCESS)
        return VdiskFail(argc, argv, IDS_VDISK_OPEN_FAILED);

    Attached = VdiskDiskNumber(Handle, &DiskNumber);
    RtlZeroMemory(&Type, sizeof(Type));
    Size = sizeof(Info);
    Info.Version = GET_VIRTUAL_DISK_INFO_VIRTUAL_STORAGE_TYPE;
    if (Attached && GetVirtualDiskInformation(Handle, &Size, &Info, NULL) == ERROR_SUCCESS)
        Type = Info.VirtualStorageType;

    Virtual[0] = Physical[0] = UNICODE_NULL;
    Size = sizeof(Info);
    Info.Version = GET_VIRTUAL_DISK_INFO_SIZE;
    if (GetVirtualDiskInformation(Handle, &Size, &Info, NULL) == ERROR_SUCCESS)
    {
        VdiskFormatSize(Info.Size.VirtualSize, Virtual, ARRAYSIZE(Virtual));
        VdiskFormatSize(Info.Size.PhysicalSize, Physical, ARRAYSIZE(Physical));
    }

    Parent[0] = UNICODE_NULL;
    Size = sizeof(Info);
    Info.Version = GET_VIRTUAL_DISK_INFO_PROVIDER_SUBTYPE;
    if (GetVirtualDiskInformation(Handle, &Size, &Info, NULL) == ERROR_SUCCESS && Info.ProviderSubtype == 4)
    {
        PGET_VIRTUAL_DISK_INFO Location;

        Child = TRUE;
        Size = sizeof(GET_VIRTUAL_DISK_INFO) + sizeof(Parent);
        Location = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
        if (Location)
        {
            Location->Version = GET_VIRTUAL_DISK_INFO_PARENT_LOCATION;
            if (GetVirtualDiskInformation(Handle, &Size, Location, NULL) == ERROR_SUCCESS)
                StringCchCopyW(Parent, ARRAYSIZE(Parent), Location->ParentLocation.ParentLocationBuffer);
            HeapFree(GetProcessHeap(), 0, Location);
        }
    }
    CloseHandle(Handle);

    StringCchPrintfW(Guid, ARRAYSIZE(Guid), L"{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
                     Type.VendorId.Data1, Type.VendorId.Data2, Type.VendorId.Data3,
                     Type.VendorId.Data4[0], Type.VendorId.Data4[1], Type.VendorId.Data4[2], Type.VendorId.Data4[3],
                     Type.VendorId.Data4[4], Type.VendorId.Data4[5], Type.VendorId.Data4[6], Type.VendorId.Data4[7]);
    ConResPrintf(StdOut, IDS_VDISK_DEVICE_TYPE, Type.DeviceId, VdiskString(IDS_VDISK_UNKNOWN, Word, ARRAYSIZE(Word)));
    ConResPrintf(StdOut, IDS_VDISK_VENDOR, Guid,
                 VdiskString(IsEqualGUID(&Type.VendorId, &VdiskVendorMicrosoft) ? IDS_VDISK_VENDOR_MICROSOFT : IDS_VDISK_UNKNOWN,
                             Word, ARRAYSIZE(Word)));
    ConResPrintf(StdOut, IDS_VDISK_STATE,
                 VdiskString(Attached ? IDS_VDISK_STATE_ATTACHED : IDS_VDISK_STATE_ADDED, Word, ARRAYSIZE(Word)));
    ConResPrintf(StdOut, IDS_VDISK_VIRTUAL_SIZE, Virtual);
    ConResPrintf(StdOut, IDS_VDISK_PHYSICAL_SIZE, Physical);
    ConResPrintf(StdOut, IDS_VDISK_FILENAME, VdiskPath);
    ConResPrintf(StdOut, IDS_VDISK_IS_CHILD, VdiskString(Child ? IDS_VDISK_YES : IDS_VDISK_NO, Word, ARRAYSIZE(Word)));
    ConResPrintf(StdOut, IDS_VDISK_PARENT, Parent);
    if (Attached)
        ConResPrintf(StdOut, IDS_VDISK_DISK, DiskNumber);
    else
        ConResPuts(StdOut, IDS_VDISK_NO_DISK);
    return EXIT_SUCCESS;
}

EXIT_CODE
CreateVdisk(
    _In_ INT argc,
    _In_ PWSTR *argv)
{
    CREATE_VIRTUAL_DISK_PARAMETERS Parameters;
    WCHAR Path[MAX_PATH], Text[64], Parent[MAX_PATH], Source[MAX_PATH];
    CREATE_VIRTUAL_DISK_FLAG Flags = CREATE_VIRTUAL_DISK_FLAG_NONE;
    VIRTUAL_STORAGE_TYPE Type;
    ULONGLONG Megabytes = 0;
    BOOL HasParent, HasSource;
    HANDLE Handle;
    DWORD Error;

    if (!VdiskOption(argc, argv, L"file", Path, ARRAYSIZE(Path)) || !VdiskStorageType(Path, &Type))
        return VdiskFail(argc, argv, IDS_VDISK_INVALID_ARGS);
    HasParent = VdiskOption(argc, argv, L"parent", Parent, ARRAYSIZE(Parent));
    HasSource = VdiskOption(argc, argv, L"source", Source, ARRAYSIZE(Source));
    if (VdiskOption(argc, argv, L"maximum", Text, ARRAYSIZE(Text)))
        Megabytes = _wcstoui64(Text, NULL, 10);
    if (!HasParent && !Megabytes)
        return VdiskFail(argc, argv, IDS_VDISK_INVALID_ARGS);
    if (VdiskOption(argc, argv, L"type", Text, ARRAYSIZE(Text)))
    {
        if (!_wcsicmp(Text, L"fixed"))
            Flags = CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION;
        else if (_wcsicmp(Text, L"expandable"))
            return VdiskFail(argc, argv, IDS_VDISK_INVALID_ARGS);
    }
    else if (!HasParent)
    {
        Flags = CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION;
    }

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Version = CREATE_VIRTUAL_DISK_VERSION_2;
    Parameters.Version2.MaximumSize = Megabytes * 1024 * 1024;
    Parameters.Version2.ParentPath = HasParent ? Parent : NULL;
    Parameters.Version2.SourcePath = HasSource ? Source : NULL;
    Error = CreateVirtualDisk(&Type, Path, VIRTUAL_DISK_ACCESS_NONE, NULL, Flags, 0, &Parameters, NULL, &Handle);
    if (Error != ERROR_SUCCESS)
        return VdiskFail(argc, argv, IDS_VDISK_CREATE_FAILED);
    CloseHandle(Handle);
    ConResPuts(StdOut, IDS_VDISK_CREATED);
    return EXIT_SUCCESS;
}
