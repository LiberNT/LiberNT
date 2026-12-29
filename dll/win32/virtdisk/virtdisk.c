/*
 * PROJECT:     LiberNT Virtual Disk API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Creates, opens, attaches and describes ISO, VHD and VHDX image files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winioctl.h>
#include <ntddstor.h>
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/kefuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <initguid.h>
#define VIRTDISKAPI
#include <virtdisk.h>
#include <strsafe.h>
#include <libernt/drivers/vhdmpio.h>

#define ISO_SECTOR 2048
#define ISO_MINIMUM_SECTORS 17
#define ISO_DESCRIPTOR_SECTOR 16
#define ATTACH_FLAGS_VALID 0x0000007F

static const GUID NullGuid;
#define DEPENDENCY_ISO_FLAGS (DEPENDENT_DISK_FLAG_FULLY_ALLOCATED | DEPENDENT_DISK_FLAG_READ_ONLY | DEPENDENT_DISK_FLAG_REMOVABLE)
#define OPEN_FLAGS_VALID (OPEN_VIRTUAL_DISK_FLAG_NO_PARENTS | OPEN_VIRTUAL_DISK_FLAG_BLANK_FILE | OPEN_VIRTUAL_DISK_FLAG_CACHED_IO | \
                          OPEN_VIRTUAL_DISK_FLAG_PARENT_CACHED_IO | OPEN_VIRTUAL_DISK_FLAG_IGNORE_RELATIVE_PARENT_LOCATOR | \
                          OPEN_VIRTUAL_DISK_FLAG_SUPPORT_COMPRESSED_VOLUMES | OPEN_VIRTUAL_DISK_FLAG_SUPPORT_SPARSE_FILES_ANY_FS | \
                          OPEN_VIRTUAL_DISK_FLAG_SUPPORT_ENCRYPTED_FILES)
#define CREATE_FLAGS_VALID (CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION | CREATE_VIRTUAL_DISK_FLAG_DO_NOT_COPY_METADATA_FROM_PARENT)
#define VHD_MINIMUM_SIZE (3ULL * 1024 * 1024)
#define VHD_MAXIMUM_SIZE (2040ULL * 1024 * 1024 * 1024)
#define VHDX_MAXIMUM_SIZE (64ULL * 1024 * 1024 * 1024 * 1024)
#define MAX_CHAIN_DEPTH 64

typedef enum _IMAGE_MODE
{
    ImageModeInformation,
    ImageModeReadOnly,
    ImageModeReadWrite
} IMAGE_MODE;

typedef struct _IMAGE_NAMES
{
    WCHAR DosPath[MAX_PATH * 4];
    WCHAR HostVolume[MAX_PATH];
    WCHAR RelativePath[MAX_PATH * 4];
} IMAGE_NAMES, *PIMAGE_NAMES;

typedef struct _QUERY_BUFFER
{
    VHDMP_QUERY_OUTPUT Query;
    WCHAR Strings[MAX_PATH * 8];
} QUERY_BUFFER, *PQUERY_BUFFER;

static
DWORD
OpenControl(
    _Out_ PHANDLE Handle)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(VHDMP_CONTROL_DEVICE_NAME);
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(Handle,
                          FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE,
                          &Attributes,
                          &Iosb,
                          NULL,
                          0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE,
                          FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    if (!NT_SUCCESS(Status))
    {
        *Handle = NULL;
        return ERROR_VIRTDISK_PROVIDER_NOT_FOUND;
    }
    return ERROR_SUCCESS;
}

static
DWORD
Control(
    _In_ HANDLE Handle,
    _In_ ULONG Code,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_opt_ PULONG Returned)
{
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    Iosb.Status = STATUS_SUCCESS;
    Iosb.Information = 0;
    Status = NtDeviceIoControlFile(Handle, NULL, NULL, NULL, &Iosb, Code, Input, InputLength, Output, OutputLength);
    if (Status == STATUS_PENDING)
    {
        NtWaitForSingleObject(Handle, FALSE, NULL);
        Status = Iosb.Status;
    }
    if (Returned)
        *Returned = (ULONG)Iosb.Information;
    if (NT_SUCCESS(Status))
        return ERROR_SUCCESS;
    if (((ULONG)Status & 0xFFFF0000) == 0xC03A0000)
        return (DWORD)Status;
    return RtlNtStatusToDosError(Status);
}

static
DWORD
QueryHandle(
    _In_ HANDLE Handle,
    _Out_ PVHDMP_QUERY_OUTPUT Query)
{
    if (!Handle || Handle == INVALID_HANDLE_VALUE)
        return ERROR_INVALID_PARAMETER;
    if (Control(Handle, IOCTL_VHDMP_QUERY, NULL, 0, Query, sizeof(*Query), NULL) != ERROR_SUCCESS)
        return ERROR_INVALID_PARAMETER;
    return ERROR_SUCCESS;
}

static
PQUERY_BUFFER
QueryHandleStrings(
    _In_ HANDLE Handle)
{
    PQUERY_BUFFER Buffer;

    Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Buffer));
    if (!Buffer)
        return NULL;
    if (Control(Handle, IOCTL_VHDMP_QUERY, NULL, 0, Buffer, sizeof(*Buffer), NULL) != ERROR_SUCCESS ||
        (Buffer->Query.ParentPath.Length && !Buffer->Query.ParentPath.Offset) ||
        (Buffer->Query.DosPath.Length && !Buffer->Query.DosPath.Offset))
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        return NULL;
    }
    return Buffer;
}

static
VOID
CopyQueryString(
    _In_ PQUERY_BUFFER Buffer,
    _In_ PVHDMP_STRING String,
    _Out_writes_(Count) PWSTR Text,
    _In_ SIZE_T Count)
{
    SIZE_T Length = min(String->Length / sizeof(WCHAR), Count - 1);

    RtlCopyMemory(Text, (PUCHAR)Buffer + String->Offset, Length * sizeof(WCHAR));
    Text[Length] = 0;
}

static
PVHDMP_ENUMERATE_OUTPUT
EnumerateImages(VOID)
{
    PVHDMP_ENUMERATE_OUTPUT Output = NULL, Larger;
    ULONG Size = sizeof(VHDMP_ENUMERATE_OUTPUT) + 1024;
    HANDLE Handle;
    DWORD Error;

    if (OpenControl(&Handle) != ERROR_SUCCESS)
        return NULL;
    for (;;)
    {
        Larger = Output ? HeapReAlloc(GetProcessHeap(), 0, Output, Size) : HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Larger)
        {
            HeapFree(GetProcessHeap(), 0, Output);
            Output = NULL;
            break;
        }
        Output = Larger;
        Error = Control(Handle, IOCTL_VHDMP_ENUMERATE, NULL, 0, Output, Size, NULL);
        if (Error == ERROR_SUCCESS)
            break;
        if (Error != ERROR_MORE_DATA || Output->Size <= Size)
        {
            HeapFree(GetProcessHeap(), 0, Output);
            Output = NULL;
            break;
        }
        Size = Output->Size;
    }
    CloseHandle(Handle);
    return Output;
}

static
PCWSTR
EntryString(
    _In_ PVHDMP_ENUMERATE_OUTPUT Output,
    _In_ PVHDMP_STRING String,
    _Out_ PULONG Characters)
{
    *Characters = String->Length / sizeof(WCHAR);
    return (PCWSTR)((PUCHAR)Output + String->Offset);
}

static
BOOL
HasExtension(
    _In_ PCWSTR Path,
    _In_ PCWSTR Extension)
{
    SIZE_T Length = wcslen(Path), ExtensionLength = wcslen(Extension);

    return Length > ExtensionLength && !_wcsicmp(Path + Length - ExtensionLength, Extension);
}

static
ULONG
DeviceIdFromPath(
    _In_ PCWSTR Path)
{
    if (HasExtension(Path, L".iso"))
        return VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
    if (HasExtension(Path, L".vhd"))
        return VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
    if (HasExtension(Path, L".vhdx"))
        return VIRTUAL_STORAGE_TYPE_DEVICE_VHDX;
    return VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN;
}

static
DWORD
CheckIsoImage(
    _In_ HANDLE File)
{
    static const CHAR Identifiers[][5] = { "CD001", "BEA01", "NSR02", "NSR03", "TEA01", "BOOT2", "CDW02" };
    UCHAR Descriptor[ISO_SECTOR];
    LARGE_INTEGER Size, Offset;
    DWORD Read = 0;
    ULONG Index;

    if (!GetFileSizeEx(File, &Size))
        return GetLastError();
    if (Size.QuadPart % ISO_SECTOR || Size.QuadPart < ISO_MINIMUM_SECTORS * ISO_SECTOR)
        return ERROR_FILE_CORRUPT;
    Offset.QuadPart = ISO_DESCRIPTOR_SECTOR * ISO_SECTOR;
    if (!SetFilePointerEx(File, Offset, NULL, FILE_BEGIN) ||
        !ReadFile(File, Descriptor, sizeof(Descriptor), &Read, NULL) || Read != sizeof(Descriptor))
    {
        return ERROR_FILE_CORRUPT;
    }
    for (Index = 0; Index < ARRAYSIZE(Identifiers); Index++)
    {
        if (!memcmp(&Descriptor[1], Identifiers[Index], 5))
            return ERROR_SUCCESS;
    }
    return ERROR_FILE_CORRUPT;
}

static
VOID
GetImageNames(
    _In_ HANDLE File,
    _Out_ PIMAGE_NAMES Names)
{
    WCHAR Path[MAX_PATH * 4];
    PWSTR Separator;
    DWORD Length;

    RtlZeroMemory(Names, sizeof(*Names));

    Length = GetFinalPathNameByHandleW(File, Path, ARRAYSIZE(Path), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (Length && Length < ARRAYSIZE(Path))
    {
        if (!_wcsnicmp(Path, L"\\\\?\\UNC\\", 8))
        {
            StringCchCopyW(Names->DosPath, ARRAYSIZE(Names->DosPath), L"\\");
            StringCchCatW(Names->DosPath, ARRAYSIZE(Names->DosPath), Path + 7);
        }
        else if (!wcsncmp(Path, L"\\\\?\\", 4))
        {
            StringCchCopyW(Names->DosPath, ARRAYSIZE(Names->DosPath), Path + 4);
        }
        else
        {
            StringCchCopyW(Names->DosPath, ARRAYSIZE(Names->DosPath), Path);
        }
    }

    Length = GetFinalPathNameByHandleW(File, Path, ARRAYSIZE(Path), FILE_NAME_NORMALIZED | VOLUME_NAME_GUID);
    if (Length && Length < ARRAYSIZE(Path) && !_wcsnicmp(Path, L"\\\\?\\Volume{", 11))
    {
        Separator = wcschr(Path + 11, L'\\');
        if (Separator)
        {
            StringCchCopyW(Names->RelativePath, ARRAYSIZE(Names->RelativePath), Separator);
            *Separator = 0;
            StringCchCopyW(Names->HostVolume, ARRAYSIZE(Names->HostVolume), Path);
        }
    }
    if (!*Names->RelativePath && Names->DosPath[0] && Names->DosPath[1] == L':')
        StringCchCopyW(Names->RelativePath, ARRAYSIZE(Names->RelativePath), Names->DosPath + 2);
}

static
VOID
PutString(
    _Inout_ PUCHAR Buffer,
    _Inout_ PULONG Offset,
    _Out_ PVHDMP_STRING String,
    _In_ PCWSTR Text)
{
    ULONG Length = (ULONG)(wcslen(Text) * sizeof(WCHAR));

    String->Offset = *Offset;
    String->Length = Length;
    RtlCopyMemory(Buffer + *Offset, Text, Length);
    *Offset += Length;
}

static
BOOL
MakeRelativePath(
    _In_ PCWSTR From,
    _In_ PCWSTR To,
    _Out_writes_(Count) PWSTR Relative,
    _In_ SIZE_T Count)
{
    SIZE_T Common = 0, Index;
    ULONG Up = 0;

    *Relative = 0;
    if (From[0] == 0 || From[1] != L':' || To[0] == 0 || To[1] != L':' || towupper(From[0]) != towupper(To[0]))
        return FALSE;
    for (Index = 0; From[Index] && To[Index] && towupper(From[Index]) == towupper(To[Index]); Index++)
    {
        if (From[Index] == L'\\')
            Common = Index + 1;
    }
    for (Index = Common; From[Index]; Index++)
    {
        if (From[Index] == L'\\')
            Up++;
    }
    if (!Up)
        StringCchCopyW(Relative, Count, L".\\");
    while (Up--)
        StringCchCatW(Relative, Count, L"..\\");
    return SUCCEEDED(StringCchCatW(Relative, Count, To + Common));
}

static
DWORD
AddParent(
    _In_ HANDLE ControlHandle,
    _In_ PCWSTR Path,
    _Out_ PBOOL Opened)
{
    PVHDMP_ADD_PARENT_INPUT Input;
    PIMAGE_NAMES Names;
    HANDLE File;
    ULONG Size, Offset;
    DWORD Error;

    *Opened = FALSE;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    *Opened = TRUE;

    Names = HeapAlloc(GetProcessHeap(), 0, sizeof(*Names));
    if (!Names)
    {
        CloseHandle(File);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    GetImageNames(File, Names);
    Size = sizeof(*Input) + (ULONG)(wcslen(Names->DosPath) * sizeof(WCHAR));
    Input = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Input)
    {
        HeapFree(GetProcessHeap(), 0, Names);
        CloseHandle(File);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    Input->FileHandle = (ULONG64)(ULONG_PTR)File;
    Offset = sizeof(*Input);
    PutString((PUCHAR)Input, &Offset, &Input->DosPath, Names->DosPath);
    Error = Control(ControlHandle, IOCTL_VHDMP_ADD_PARENT, Input, Size, NULL, 0, NULL);
    HeapFree(GetProcessHeap(), 0, Input);
    HeapFree(GetProcessHeap(), 0, Names);
    CloseHandle(File);
    return Error;
}

static
PVHDMP_GET_PARENT_OUTPUT
GetParentLocators(
    _In_ HANDLE ControlHandle)
{
    PVHDMP_GET_PARENT_OUTPUT Output = NULL, Larger;
    ULONG Size = sizeof(VHDMP_GET_PARENT_OUTPUT) + 4096;
    DWORD Error;

    for (;;)
    {
        Larger = Output ? HeapReAlloc(GetProcessHeap(), 0, Output, Size) : HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Larger)
            break;
        Output = Larger;
        Error = Control(ControlHandle, IOCTL_VHDMP_GET_PARENT, NULL, 0, Output, Size, NULL);
        if (Error == ERROR_SUCCESS)
            return Output;
        if (Error != ERROR_MORE_DATA || Output->Size <= Size)
            break;
        Size = Output->Size;
    }
    HeapFree(GetProcessHeap(), 0, Output);
    return NULL;
}

static
DWORD
ResolveParents(
    _In_ HANDLE ControlHandle,
    _In_ BOOL IgnoreRelative)
{
    static const ULONG Order[] = { VHDMP_LOCATOR_RELATIVE, VHDMP_LOCATOR_VOLUME, VHDMP_LOCATOR_ABSOLUTE };
    PVHDMP_GET_PARENT_OUTPUT Output;
    WCHAR Child[MAX_PATH * 4], Locator[MAX_PATH * 4], Candidate[MAX_PATH * 4];
    PWSTR Name;
    ULONG Depth, Pass, Index, Length;
    DWORD Error, Failure;
    BOOL Found, Opened;

    for (Depth = 0; Depth < MAX_CHAIN_DEPTH; Depth++)
    {
        Output = GetParentLocators(ControlHandle);
        if (!Output)
            return ERROR_NOT_ENOUGH_MEMORY;
        if (!Output->NeedsParent)
        {
            HeapFree(GetProcessHeap(), 0, Output);
            return ERROR_SUCCESS;
        }

        Length = min(Output->ChildPath.Length / sizeof(WCHAR), ARRAYSIZE(Child) - 1);
        RtlCopyMemory(Child, (PUCHAR)Output + Output->ChildPath.Offset, Length * sizeof(WCHAR));
        Child[Length] = 0;
        Name = wcsrchr(Child, L'\\');
        if (Name)
            Name[1] = 0;

        Found = FALSE;
        Failure = ERROR_VHD_PARENT_VHD_NOT_FOUND;
        for (Pass = 0; Pass < ARRAYSIZE(Order) && !Found; Pass++)
        {
            for (Index = 0; Index < Output->LocatorCount && Index < VHDMP_MAX_LOCATORS && !Found; Index++)
            {
                if (Output->Locators[Index].Kind != Order[Pass] ||
                    (IgnoreRelative && Order[Pass] == VHDMP_LOCATOR_RELATIVE))
                {
                    continue;
                }
                Length = min(Output->Locators[Index].Path.Length / sizeof(WCHAR), ARRAYSIZE(Locator) - 1);
                RtlCopyMemory(Locator, (PUCHAR)Output + Output->Locators[Index].Path.Offset, Length * sizeof(WCHAR));
                Locator[Length] = 0;
                if (Order[Pass] == VHDMP_LOCATOR_RELATIVE)
                {
                    if (!Name || FAILED(StringCchCopyW(Candidate, ARRAYSIZE(Candidate), Child)) ||
                        FAILED(StringCchCatW(Candidate, ARRAYSIZE(Candidate), Locator)) ||
                        !GetFullPathNameW(Candidate, ARRAYSIZE(Locator), Locator, NULL))
                    {
                        continue;
                    }
                }
                Error = AddParent(ControlHandle, Locator, &Opened);
                if (Error == ERROR_SUCCESS)
                    Found = TRUE;
                else if (!Opened && (Error == ERROR_ACCESS_DENIED || Error == ERROR_SHARING_VIOLATION))
                    Failure = ERROR_VHD_PARENT_VHD_ACCESS_DENIED;
                else if (Opened)
                    Failure = Error;
            }
        }
        HeapFree(GetProcessHeap(), 0, Output);
        if (!Found)
            return Failure;
    }
    return ERROR_VHD_DIFFERENCING_CHAIN_CYCLE_DETECTED;
}

static
DWORD
OpenImage(
    _In_ PCWSTR Path,
    _In_ ULONG DeviceId,
    _In_ ULONG AccessMask,
    _In_ IMAGE_MODE Mode,
    _In_ ULONG OpenFlags,
    _In_ BOOL InfoOnly,
    _Out_ PHANDLE Handle)
{
    BOOL NoParents = DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO || (OpenFlags & (OPEN_VIRTUAL_DISK_FLAG_NO_PARENTS | OPEN_VIRTUAL_DISK_FLAG_BLANK_FILE));
    BY_HANDLE_FILE_INFORMATION Information;
    PVHDMP_OPEN_INPUT Input;
    PIMAGE_NAMES Names;
    HANDLE File, ControlHandle = NULL;
    ULONG Offset, Size;
    DWORD Error, Access, Share;

    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO || Mode == ImageModeReadOnly)
    {
        Access = GENERIC_READ;
        Share = FILE_SHARE_READ;
    }
    else if (Mode == ImageModeReadWrite)
    {
        Access = GENERIC_READ | GENERIC_WRITE;
        Share = FILE_SHARE_READ;
    }
    else
    {
        Access = GENERIC_READ;
        Share = FILE_SHARE_READ | FILE_SHARE_WRITE;
    }

    if (OpenFlags & OPEN_VIRTUAL_DISK_FLAG_BLANK_FILE)
        Access |= DELETE;
    File = CreateFileW(Path, Access, Share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (!InfoOnly && GetFileInformationByHandle(File, &Information))
    {
        Error = ERROR_SUCCESS;
        if ((Information.dwFileAttributes & FILE_ATTRIBUTE_ENCRYPTED) && !(OpenFlags & OPEN_VIRTUAL_DISK_FLAG_SUPPORT_ENCRYPTED_FILES))
            Error = ERROR_FILE_ENCRYPTED;
        else if (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_ISO &&
                 (((Information.dwFileAttributes & FILE_ATTRIBUTE_SPARSE_FILE) &&
                   !(OpenFlags & OPEN_VIRTUAL_DISK_FLAG_SUPPORT_SPARSE_FILES_ANY_FS)) ||
                  ((Information.dwFileAttributes & FILE_ATTRIBUTE_COMPRESSED) &&
                   !(OpenFlags & OPEN_VIRTUAL_DISK_FLAG_SUPPORT_COMPRESSED_VOLUMES))))
        {
            Error = ERROR_VIRTUAL_DISK_LIMITATION;
        }
        if (Error != ERROR_SUCCESS)
        {
            CloseHandle(File);
            return Error;
        }
    }
    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
    {
        Error = CheckIsoImage(File);
        if (Error != ERROR_SUCCESS)
        {
            CloseHandle(File);
            return Error;
        }
    }

    Names = HeapAlloc(GetProcessHeap(), 0, sizeof(*Names));
    if (!Names)
    {
        CloseHandle(File);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    GetImageNames(File, Names);

    Size = sizeof(VHDMP_OPEN_INPUT) +
           (ULONG)(wcslen(Names->DosPath) + wcslen(Names->HostVolume) + wcslen(Names->RelativePath)) * sizeof(WCHAR);
    Input = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Input)
    {
        HeapFree(GetProcessHeap(), 0, Names);
        CloseHandle(File);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    Input->FileHandle = (ULONG64)(ULONG_PTR)File;
    Input->AccessMask = AccessMask;
    Input->DeviceId = DeviceId;
    Input->Flags = (Mode == ImageModeReadWrite && DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_ISO) ? VHDMP_OPEN_WRITABLE : 0;
    if (NoParents)
        Input->Flags |= VHDMP_OPEN_NO_PARENTS;
    if (OpenFlags & OPEN_VIRTUAL_DISK_FLAG_BLANK_FILE)
        Input->Flags |= VHDMP_OPEN_BLANK;
    Offset = sizeof(VHDMP_OPEN_INPUT);
    PutString((PUCHAR)Input, &Offset, &Input->DosPath, Names->DosPath);
    PutString((PUCHAR)Input, &Offset, &Input->HostVolume, Names->HostVolume);
    PutString((PUCHAR)Input, &Offset, &Input->RelativePath, Names->RelativePath);
    HeapFree(GetProcessHeap(), 0, Names);

    Error = OpenControl(&ControlHandle);
    if (Error == ERROR_SUCCESS)
        Error = Control(ControlHandle, IOCTL_VHDMP_OPEN, Input, Size, NULL, 0, NULL);
    HeapFree(GetProcessHeap(), 0, Input);
    CloseHandle(File);
    if (Error == ERROR_SUCCESS && !NoParents)
        Error = ResolveParents(ControlHandle, (OpenFlags & OPEN_VIRTUAL_DISK_FLAG_IGNORE_RELATIVE_PARENT_LOCATOR) != 0);
    if (Error != ERROR_SUCCESS)
    {
        if (ControlHandle)
            CloseHandle(ControlHandle);
        return Error;
    }

    *Handle = ControlHandle;
    return ERROR_SUCCESS;
}

DWORD
WINAPI
OpenVirtualDisk(
    _In_ PVIRTUAL_STORAGE_TYPE VirtualStorageType,
    _In_ PCWSTR Path,
    _In_ VIRTUAL_DISK_ACCESS_MASK VirtualDiskAccessMask,
    _In_ OPEN_VIRTUAL_DISK_FLAG Flags,
    _In_opt_ POPEN_VIRTUAL_DISK_PARAMETERS Parameters,
    _Out_ PHANDLE Handle)
{
    ULONG DeviceId, AccessMask;
    BOOL ReadOnly = FALSE, InfoOnly = FALSE;
    IMAGE_MODE Mode;

    if (!VirtualStorageType || !Path || !Handle)
        return ERROR_INVALID_PARAMETER;
    if (VirtualDiskAccessMask & ~VIRTUAL_DISK_ACCESS_ALL)
        return ERROR_INVALID_PARAMETER;
    if (Parameters)
    {
        switch (Parameters->Version)
        {
            case OPEN_VIRTUAL_DISK_VERSION_1:
                break;
            case OPEN_VIRTUAL_DISK_VERSION_3:
                if (!IsEqualGUID(&Parameters->Version3.SnapshotId, &NullGuid))
                    return ERROR_INVALID_PARAMETER;
            case OPEN_VIRTUAL_DISK_VERSION_2:
                if (VirtualDiskAccessMask != VIRTUAL_DISK_ACCESS_NONE)
                    return ERROR_INVALID_PARAMETER;
                InfoOnly = Parameters->Version2.GetInfoOnly;
                ReadOnly = Parameters->Version2.ReadOnly;
                break;
            default:
                return ERROR_INVALID_PARAMETER;
        }
    }
    if (!IsEqualGUID(&VirtualStorageType->VendorId, &VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT) &&
        !IsEqualGUID(&VirtualStorageType->VendorId, &VIRTUAL_STORAGE_TYPE_VENDOR_UNKNOWN))
    {
        return ERROR_VIRTDISK_PROVIDER_NOT_FOUND;
    }

    DeviceId = VirtualStorageType->DeviceId;
    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN)
    {
        DeviceId = DeviceIdFromPath(Path);
        if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN)
            return ERROR_NOT_SUPPORTED;
    }

    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
    {
        if (Flags != OPEN_VIRTUAL_DISK_FLAG_NONE)
            return ERROR_INVALID_PARAMETER;
        if (VirtualDiskAccessMask & (VIRTUAL_DISK_ACCESS_ATTACH_RW | VIRTUAL_DISK_ACCESS_CREATE))
            return ERROR_INVALID_PARAMETER;
        AccessMask = VirtualDiskAccessMask;
        if (Parameters && Parameters->Version != OPEN_VIRTUAL_DISK_VERSION_1)
        {
            if (!ReadOnly || InfoOnly)
                return ERROR_INVALID_PARAMETER;
            AccessMask = VIRTUAL_DISK_ACCESS_READ;
        }
        return OpenImage(Path, DeviceId, AccessMask, ImageModeReadOnly, OPEN_VIRTUAL_DISK_FLAG_NONE, FALSE, Handle);
    }
    if (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_VHD && DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_VHDX)
        return ERROR_NOT_SUPPORTED;

    if (Flags & ~OPEN_FLAGS_VALID)
        return ERROR_INVALID_PARAMETER;
    if (Parameters && Parameters->Version != OPEN_VIRTUAL_DISK_VERSION_1)
    {
        if (InfoOnly)
        {
            AccessMask = VIRTUAL_DISK_ACCESS_GET_INFO;
            Mode = ImageModeInformation;
        }
        else if (ReadOnly)
        {
            AccessMask = VIRTUAL_DISK_ACCESS_READ;
            Mode = ImageModeReadOnly;
        }
        else
        {
            AccessMask = VIRTUAL_DISK_ACCESS_ALL;
            Mode = ImageModeReadWrite;
        }
    }
    else
    {
        AccessMask = VirtualDiskAccessMask;
        if (AccessMask & VIRTUAL_DISK_ACCESS_WRITABLE)
            Mode = ImageModeReadWrite;
        else if (AccessMask & VIRTUAL_DISK_ACCESS_ATTACH_RO)
            Mode = ImageModeReadOnly;
        else
            Mode = ImageModeInformation;
    }
    return OpenImage(Path, DeviceId, AccessMask, Mode, Flags, InfoOnly, Handle);
}

DWORD
WINAPI
AttachVirtualDisk(
    _In_ HANDLE VirtualDiskHandle,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ ATTACH_VIRTUAL_DISK_FLAG Flags,
    _In_ ULONG ProviderSpecificFlags,
    _In_opt_ PATTACH_VIRTUAL_DISK_PARAMETERS Parameters,
    _In_opt_ LPOVERLAPPED Overlapped)
{
    PVHDMP_ATTACH_INPUT Input;
    VHDMP_QUERY_OUTPUT Query;
    ULONG SdLength = 0;
    NTSTATUS Status;
    DWORD Error;

    if (Flags & ~ATTACH_FLAGS_VALID)
        return ERROR_INVALID_PARAMETER;
    if (Parameters && Parameters->Version != ATTACH_VIRTUAL_DISK_VERSION_1 && Parameters->Version != ATTACH_VIRTUAL_DISK_VERSION_2)
        return ERROR_INVALID_PARAMETER;
    Error = QueryHandle(VirtualDiskHandle, &Query);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Query.Blank)
        return ERROR_HANDLE_EOF;
    if (Query.DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
    {
        if (!(Query.AccessMask & VIRTUAL_DISK_ACCESS_ATTACH_RO) || !(Flags & ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY))
            return ERROR_ACCESS_DENIED;
    }
    else if (Flags & ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY)
    {
        if (!(Query.AccessMask & (VIRTUAL_DISK_ACCESS_ATTACH_RO | VIRTUAL_DISK_ACCESS_ATTACH_RW)))
            return ERROR_ACCESS_DENIED;
    }
    else if (!(Query.AccessMask & VIRTUAL_DISK_ACCESS_ATTACH_RW))
    {
        return ERROR_ACCESS_DENIED;
    }
    if (Query.HasParent && !Query.ParentResolved)
        return ERROR_VHD_PARENT_VHD_NOT_FOUND;

    if (SecurityDescriptor)
    {
        if (!RtlValidSecurityDescriptor(SecurityDescriptor))
            return ERROR_INVALID_PARAMETER;
        Status = RtlAbsoluteToSelfRelativeSD(SecurityDescriptor, NULL, &SdLength);
        if (Status == STATUS_BAD_DESCRIPTOR_FORMAT)
            SdLength = RtlLengthSecurityDescriptor(SecurityDescriptor);
        else if (Status != STATUS_BUFFER_TOO_SMALL)
            return RtlNtStatusToDosError(Status);
    }
    Input = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Input) + SdLength);
    if (!Input)
        return ERROR_NOT_ENOUGH_MEMORY;
    Input->Flags = Flags & (VHDMP_ATTACH_READ_ONLY | VHDMP_ATTACH_NO_DRIVE_LETTER | VHDMP_ATTACH_PERMANENT_LIFETIME |
                            VHDMP_ATTACH_NO_SECURITY_DESCRIPTOR | VHDMP_ATTACH_NON_PNP);
    Input->ProviderSpecificFlags = ProviderSpecificFlags;
    if (SdLength)
    {
        Input->SecurityDescriptorOffset = sizeof(*Input);
        Input->SecurityDescriptorLength = SdLength;
        Status = RtlAbsoluteToSelfRelativeSD(SecurityDescriptor, Input + 1, &SdLength);
        if (Status == STATUS_BAD_DESCRIPTOR_FORMAT)
            RtlCopyMemory(Input + 1, SecurityDescriptor, SdLength);
        else if (!NT_SUCCESS(Status))
        {
            HeapFree(GetProcessHeap(), 0, Input);
            return RtlNtStatusToDosError(Status);
        }
    }
    Error = Control(VirtualDiskHandle, IOCTL_VHDMP_ATTACH, Input, sizeof(*Input) + Input->SecurityDescriptorLength, NULL, 0, NULL);
    HeapFree(GetProcessHeap(), 0, Input);
    if (Error != ERROR_SUCCESS || !Overlapped)
        return Error;

    Overlapped->Internal = STATUS_SUCCESS;
    Overlapped->InternalHigh = 0;
    if (Overlapped->hEvent)
        SetEvent(Overlapped->hEvent);
    return ERROR_IO_PENDING;
}

DWORD
WINAPI
DetachVirtualDisk(
    _In_ HANDLE VirtualDiskHandle,
    _In_ DETACH_VIRTUAL_DISK_FLAG Flags,
    _In_ ULONG ProviderSpecificFlags)
{
    VHDMP_QUERY_OUTPUT Query;
    DWORD Error;

    UNREFERENCED_PARAMETER(ProviderSpecificFlags);

    if (Flags != DETACH_VIRTUAL_DISK_FLAG_NONE)
        return ERROR_INVALID_PARAMETER;
    Error = QueryHandle(VirtualDiskHandle, &Query);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!(Query.AccessMask & VIRTUAL_DISK_ACCESS_DETACH))
        return ERROR_ACCESS_DENIED;
    return Control(VirtualDiskHandle, IOCTL_VHDMP_DETACH, NULL, 0, NULL, 0, NULL);
}

static
VOID
FormatDevicePath(
    _In_ ULONG DeviceId,
    _In_ ULONG DeviceNumber,
    _In_ BOOL Upper,
    _Out_writes_(Count) PWSTR Path,
    _In_ SIZE_T Count)
{
    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
        StringCchPrintfW(Path, Count, L"\\\\.\\CDROM%lu", DeviceNumber);
    else
        StringCchPrintfW(Path, Count, Upper ? L"\\\\.\\PHYSICALDRIVE%lu" : L"\\\\.\\PhysicalDrive%lu", DeviceNumber);
}

DWORD
WINAPI
GetVirtualDiskPhysicalPath(
    _In_ HANDLE VirtualDiskHandle,
    _Inout_ PULONG DiskPathSizeInBytes,
    _Out_writes_bytes_opt_(*DiskPathSizeInBytes) PWSTR DiskPath)
{
    VHDMP_QUERY_OUTPUT Query;
    WCHAR Path[64];
    ULONG Needed;
    DWORD Error;

    if (!DiskPathSizeInBytes)
        return ERROR_INVALID_PARAMETER;
    Error = QueryHandle(VirtualDiskHandle, &Query);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!(Query.AccessMask & VIRTUAL_DISK_ACCESS_GET_INFO))
        return ERROR_ACCESS_DENIED;
    if (!Query.Attached)
        return ERROR_DEV_NOT_EXIST;

    if (Query.NonPnp)
    {
        const GUID *Id = &Query.SurfaceId;

        StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\.\\VhdHardDisk{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
                         Id->Data1, Id->Data2, Id->Data3, Id->Data4[0], Id->Data4[1], Id->Data4[2], Id->Data4[3],
                         Id->Data4[4], Id->Data4[5], Id->Data4[6], Id->Data4[7]);
    }
    else
    {
        FormatDevicePath(Query.DeviceId, Query.DeviceNumber, FALSE, Path, ARRAYSIZE(Path));
    }
    Needed = (ULONG)(wcslen(Path) + 1) * sizeof(WCHAR);
    if (!DiskPath || *DiskPathSizeInBytes < Needed)
    {
        *DiskPathSizeInBytes = Needed;
        return ERROR_INSUFFICIENT_BUFFER;
    }
    RtlCopyMemory(DiskPath, Path, Needed);
    *DiskPathSizeInBytes = Needed;
    return ERROR_SUCCESS;
}

static
VOID
GetHostSectorSizes(
    _In_ PCWSTR DosPath,
    _Out_ PULONG Logical,
    _Out_ PULONG Physical)
{
    WCHAR Volume[] = L"\\\\.\\A:";
    STORAGE_ACCESS_ALIGNMENT_DESCRIPTOR Alignment;
    STORAGE_PROPERTY_QUERY Query;
    DISK_GEOMETRY Geometry;
    HANDLE Handle;
    DWORD Returned;

    *Logical = *Physical = 0;
    if (!DosPath[0] || DosPath[1] != L':')
        return;
    Volume[4] = DosPath[0];
    Handle = CreateFileW(Volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    if (DeviceIoControl(Handle, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0, &Geometry, sizeof(Geometry), &Returned, NULL))
        *Logical = *Physical = Geometry.BytesPerSector;
    RtlZeroMemory(&Query, sizeof(Query));
    Query.PropertyId = StorageAccessAlignmentProperty;
    Query.QueryType = PropertyStandardQuery;
    RtlZeroMemory(&Alignment, sizeof(Alignment));
    if (DeviceIoControl(Handle, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), &Alignment, sizeof(Alignment), &Returned, NULL) &&
        Alignment.BytesPerPhysicalSector)
    {
        *Logical = Alignment.BytesPerLogicalSector;
        *Physical = Alignment.BytesPerPhysicalSector;
    }
    CloseHandle(Handle);
}

static
DWORD
GetParentLocation(
    _In_ HANDLE VirtualDiskHandle,
    _In_ PVHDMP_QUERY_OUTPUT Query,
    _Inout_ PULONG VirtualDiskInfoSize,
    _Inout_ PGET_VIRTUAL_DISK_INFO VirtualDiskInfo,
    _Out_ PULONG Used)
{
    PVHDMP_GET_PARENT_OUTPUT Output = NULL;
    PQUERY_BUFFER Buffer = NULL;
    ULONG Index, Characters = 0, Needed;
    PWSTR Next;

    if (Query->ParentResolved)
    {
        Buffer = QueryHandleStrings(VirtualDiskHandle);
        if (!Buffer)
            return ERROR_NOT_ENOUGH_MEMORY;
        Characters = Buffer->Query.ParentPath.Length / sizeof(WCHAR) + 1;
    }
    else
    {
        Output = GetParentLocators(VirtualDiskHandle);
        if (!Output)
            return ERROR_NOT_ENOUGH_MEMORY;
        for (Index = 0; Index < Output->LocatorCount && Index < VHDMP_MAX_LOCATORS; Index++)
            Characters += Output->Locators[Index].Path.Length / sizeof(WCHAR) + 1;
        Characters++;
    }

    Needed = FIELD_OFFSET(GET_VIRTUAL_DISK_INFO, ParentLocation.ParentLocationBuffer) + Characters * sizeof(WCHAR);
    *Used = Needed;
    if (*VirtualDiskInfoSize < Needed)
    {
        *VirtualDiskInfoSize = Needed;
        HeapFree(GetProcessHeap(), 0, Buffer);
        HeapFree(GetProcessHeap(), 0, Output);
        return ERROR_INSUFFICIENT_BUFFER;
    }

    VirtualDiskInfo->ParentLocation.ParentResolved = Query->ParentResolved ? TRUE : FALSE;
    Next = VirtualDiskInfo->ParentLocation.ParentLocationBuffer;
    if (Buffer)
    {
        CopyQueryString(Buffer, &Buffer->Query.ParentPath, Next, Characters);
    }
    else
    {
        for (Index = 0; Index < Output->LocatorCount && Index < VHDMP_MAX_LOCATORS; Index++)
        {
            RtlCopyMemory(Next, (PUCHAR)Output + Output->Locators[Index].Path.Offset, Output->Locators[Index].Path.Length);
            Next += Output->Locators[Index].Path.Length / sizeof(WCHAR);
            *Next++ = 0;
        }
        *Next = 0;
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    HeapFree(GetProcessHeap(), 0, Output);
    return ERROR_SUCCESS;
}

static
DWORD
GetVhdInformation(
    _In_ HANDLE VirtualDiskHandle,
    _In_ PVHDMP_QUERY_OUTPUT Query,
    _Inout_ PULONG VirtualDiskInfoSize,
    _Inout_ PGET_VIRTUAL_DISK_INFO VirtualDiskInfo,
    _Out_ PULONG Used)
{
    WCHAR DosPath[MAX_PATH * 4];
    PQUERY_BUFFER Buffer;

    *Used = sizeof(GET_VIRTUAL_DISK_INFO);
    switch (VirtualDiskInfo->Version)
    {
        case GET_VIRTUAL_DISK_INFO_SIZE:
            VirtualDiskInfo->Size.VirtualSize = Query->VirtualSize;
            VirtualDiskInfo->Size.PhysicalSize = Query->FileSize;
            VirtualDiskInfo->Size.BlockSize = Query->BlockSize;
            VirtualDiskInfo->Size.SectorSize = Query->LogicalSectorSize;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_IDENTIFIER:
            VirtualDiskInfo->Identifier = Query->Identifier;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_PARENT_LOCATION:
            if (!Query->HasParent)
                return ERROR_VHD_INVALID_TYPE;
            return GetParentLocation(VirtualDiskHandle, Query, VirtualDiskInfoSize, VirtualDiskInfo, Used);

        case GET_VIRTUAL_DISK_INFO_PARENT_IDENTIFIER:
            if (!Query->HasParent)
                return ERROR_VHD_INVALID_TYPE;
            VirtualDiskInfo->ParentIdentifier = Query->ParentIdentifier;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_PARENT_TIMESTAMP:
            if (!Query->HasParent)
                return ERROR_VHD_INVALID_TYPE;
            if (Query->DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_VHD)
                return ERROR_NOT_SUPPORTED;
            VirtualDiskInfo->ParentTimestamp = Query->ParentTimestamp;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_VIRTUAL_STORAGE_TYPE:
            VirtualDiskInfo->VirtualStorageType.DeviceId = Query->DeviceId;
            VirtualDiskInfo->VirtualStorageType.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_PROVIDER_SUBTYPE:
            VirtualDiskInfo->ProviderSubtype = Query->Subtype;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_IS_4K_ALIGNED:
            VirtualDiskInfo->Is4kAligned = Query->Is4kAligned ? TRUE : FALSE;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_IS_LOADED:
            VirtualDiskInfo->IsLoaded = Query->Attached ? TRUE : FALSE;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_PHYSICAL_DISK:
            Buffer = QueryHandleStrings(VirtualDiskHandle);
            if (!Buffer)
                return ERROR_NOT_ENOUGH_MEMORY;
            CopyQueryString(Buffer, &Buffer->Query.DosPath, DosPath, ARRAYSIZE(DosPath));
            HeapFree(GetProcessHeap(), 0, Buffer);
            /* TODO: sector sizes of a host share */
            GetHostSectorSizes(DosPath, &VirtualDiskInfo->PhysicalDisk.LogicalSectorSize,
                               &VirtualDiskInfo->PhysicalDisk.PhysicalSectorSize);
            VirtualDiskInfo->PhysicalDisk.IsRemote = (DosPath[0] == L'\\' && DosPath[1] == L'\\');
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_VHD_PHYSICAL_SECTOR_SIZE:
            VirtualDiskInfo->VhdPhysicalSectorSize = Query->PhysicalSectorSize;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_SMALLEST_SAFE_VIRTUAL_SIZE:
            /* TODO: compute the smallest safe size from the partitions of the disk */
            return ERROR_VHD_COULD_NOT_COMPUTE_MINIMUM_VIRTUAL_SIZE;

        case GET_VIRTUAL_DISK_INFO_FRAGMENTATION:
            /* FIXME: the fragmentation of the image file on its host volume is not measured */
            VirtualDiskInfo->FragmentationPercentage = 0;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_VIRTUAL_DISK_ID:
            VirtualDiskInfo->VirtualDiskId = Query->VirtualDiskId;
            return ERROR_SUCCESS;

        case GET_VIRTUAL_DISK_INFO_CHANGE_TRACKING_STATE:
            /* TODO: resilient change tracking */
            return ERROR_NOT_SUPPORTED;

        default:
            return ERROR_INVALID_PARAMETER;
    }
}

DWORD
WINAPI
GetVirtualDiskInformation(
    _In_ HANDLE VirtualDiskHandle,
    _Inout_ PULONG VirtualDiskInfoSize,
    _Inout_updates_bytes_to_(*VirtualDiskInfoSize, *SizeUsed) PGET_VIRTUAL_DISK_INFO VirtualDiskInfo,
    _Out_opt_ PULONG SizeUsed)
{
    VHDMP_QUERY_OUTPUT Query;
    ULONG Used = sizeof(GET_VIRTUAL_DISK_INFO);
    DWORD Error;

    if (!VirtualDiskInfoSize || !VirtualDiskInfo)
        return ERROR_INVALID_PARAMETER;
    Error = QueryHandle(VirtualDiskHandle, &Query);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Query.Blank)
        return ERROR_INVALID_FUNCTION;
    if (*VirtualDiskInfoSize < sizeof(GET_VIRTUAL_DISK_INFO))
        return ERROR_INVALID_PARAMETER;
    if (!(Query.AccessMask & VIRTUAL_DISK_ACCESS_GET_INFO))
        return ERROR_ACCESS_DENIED;

    if (Query.DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
    {
        Error = GetVhdInformation(VirtualDiskHandle, &Query, VirtualDiskInfoSize, VirtualDiskInfo, &Used);
        if (Error == ERROR_SUCCESS && SizeUsed)
            *SizeUsed = Used;
        return Error;
    }

    switch (VirtualDiskInfo->Version)
    {
        case GET_VIRTUAL_DISK_INFO_VIRTUAL_STORAGE_TYPE:
            VirtualDiskInfo->VirtualStorageType.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
            VirtualDiskInfo->VirtualStorageType.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
            break;

        case GET_VIRTUAL_DISK_INFO_SIZE:
            VirtualDiskInfo->Size.VirtualSize = Query.FileSize;
            VirtualDiskInfo->Size.PhysicalSize = Query.FileSize;
            VirtualDiskInfo->Size.BlockSize = 0;
            VirtualDiskInfo->Size.SectorSize = ISO_SECTOR;
            break;

        default:
            return ERROR_INVALID_PARAMETER;
    }
    if (SizeUsed)
        *SizeUsed = Used;
    return ERROR_SUCCESS;
}

DWORD
WINAPI
GetAllAttachedVirtualDiskPhysicalPaths(
    _Inout_ PULONG PathsBufferSizeInBytes,
    _Out_writes_bytes_(*PathsBufferSizeInBytes) PWSTR PathsBuffer)
{
    PVHDMP_ENUMERATE_OUTPUT Output;
    ULONG Index, Characters = 0, Length, Needed;
    PCWSTR Text;
    PWSTR Next;

    if (!PathsBufferSizeInBytes)
        return ERROR_INVALID_PARAMETER;
    Output = EnumerateImages();
    if (Output)
    {
        for (Index = 0; Index < Output->Count; Index++)
        {
            EntryString(Output, &Output->Entries[Index].DosPath, &Length);
            Characters += Length + 1;
        }
    }

    Needed = (Characters + 1) * sizeof(WCHAR);
    if (!PathsBuffer && *PathsBufferSizeInBytes)
    {
        *PathsBufferSizeInBytes = 5 * sizeof(WCHAR);
        HeapFree(GetProcessHeap(), 0, Output);
        return ERROR_INVALID_PARAMETER;
    }
    if (!PathsBuffer || *PathsBufferSizeInBytes < Needed)
    {
        *PathsBufferSizeInBytes = (*PathsBufferSizeInBytes < sizeof(WCHAR)) ? 5 * sizeof(WCHAR) : (Characters + 5) * sizeof(WCHAR);
        HeapFree(GetProcessHeap(), 0, Output);
        return ERROR_INSUFFICIENT_BUFFER;
    }

    Next = PathsBuffer;
    for (Index = 0; Output && Index < Output->Count; Index++)
    {
        Text = EntryString(Output, &Output->Entries[Index].DosPath, &Length);
        RtlCopyMemory(Next, Text, Length * sizeof(WCHAR));
        Next[Length] = 0;
        Next += Length + 1;
    }
    *Next = 0;
    *PathsBufferSizeInBytes = (Characters + 5) * sizeof(WCHAR);
    HeapFree(GetProcessHeap(), 0, Output);
    return ERROR_SUCCESS;
}

static
PWSTR
CopyDependencyString(
    _Inout_ PWSTR *Next,
    _In_reads_(Length) PCWSTR Text,
    _In_ ULONG Length)
{
    PWSTR String = *Next;

    RtlCopyMemory(String, Text, Length * sizeof(WCHAR));
    String[Length] = 0;
    *Next += Length + 1;
    return String;
}

DWORD
WINAPI
GetStorageDependencyInformation(
    _In_ HANDLE ObjectHandle,
    _In_ GET_STORAGE_DEPENDENCY_FLAG Flags,
    _In_ ULONG StorageDependencyInfoSize,
    _Inout_ PSTORAGE_DEPENDENCY_INFO StorageDependencyInfo,
    _Out_opt_ PULONG SizeUsed)
{
    PVHDMP_ENUMERATE_ENTRY Found = NULL;
    PVHDMP_ENUMERATE_OUTPUT Output = NULL;
    STORAGE_DEVICE_NUMBER Number;
    STORAGE_DEPENDENCY_INFO_TYPE_2 *Entry;
    WCHAR Device[32];
    PCWSTR Host, Relative;
    ULONG HostLength, RelativeLength, Index, Needed, TypeFlags;
    STORAGE_DEPENDENCY_INFO_VERSION Version;
    DWORD Returned, Error;
    PWSTR Next;

    if (!StorageDependencyInfo || StorageDependencyInfoSize < sizeof(STORAGE_DEPENDENCY_INFO))
        return ERROR_INVALID_PARAMETER;
    if (StorageDependencyInfo->Version != STORAGE_DEPENDENCY_INFO_VERSION_1 &&
        StorageDependencyInfo->Version != STORAGE_DEPENDENCY_INFO_VERSION_2)
    {
        return ERROR_INVALID_LEVEL;
    }
    if (Flags & ~(GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES | GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE))
        return ERROR_INVALID_PARAMETER;
    if ((Flags & (GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES | GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE)) == GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE)
        return ERROR_INVALID_PARAMETER;

    if (Flags == GET_STORAGE_DEPENDENCY_FLAG_NONE)
    {
        if (!ObjectHandle || ObjectHandle == INVALID_HANDLE_VALUE)
            return ERROR_INVALID_HANDLE;
        Version = StorageDependencyInfo->Version;
        RtlZeroMemory(StorageDependencyInfo, StorageDependencyInfoSize);
        StorageDependencyInfo->Version = Version;
        if (SizeUsed)
            *SizeUsed = sizeof(STORAGE_DEPENDENCY_INFO);
        return ERROR_SUCCESS;
    }

    if (!DeviceIoControl(ObjectHandle, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &Returned, NULL))
    {
        Error = GetLastError();
        if (Error == ERROR_INVALID_PARAMETER && !(Flags & GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE))
            return ERROR_VIRTDISK_NOT_VIRTUAL_DISK;
        if (Error != ERROR_INVALID_HANDLE && StorageDependencyInfo->Version == STORAGE_DEPENDENCY_INFO_VERSION_1)
            Error = ERROR_VIRTDISK_NOT_VIRTUAL_DISK;
        RtlZeroMemory(StorageDependencyInfo, StorageDependencyInfoSize);
        return Error;
    }

    if (Number.DeviceType == FILE_DEVICE_CD_ROM || Number.DeviceType == FILE_DEVICE_DISK)
    {
        Output = EnumerateImages();
        for (Index = 0; Output && Index < Output->Count; Index++)
        {
            if (Output->Entries[Index].DeviceType == Number.DeviceType &&
                Output->Entries[Index].DeviceNumber == Number.DeviceNumber)
            {
                Found = &Output->Entries[Index];
                break;
            }
        }
    }

    if (!Found)
    {
        RtlZeroMemory(StorageDependencyInfo, StorageDependencyInfoSize);
        HeapFree(GetProcessHeap(), 0, Output);
        return ERROR_VIRTDISK_NOT_VIRTUAL_DISK;
    }

    if (Found->DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
    {
        TypeFlags = DEPENDENCY_ISO_FLAGS;
    }
    else
    {
        TypeFlags = DEPENDENT_DISK_FLAG_REMOVABLE;
        if (Found->Subtype == VHDMP_SUBTYPE_FIXED)
            TypeFlags |= DEPENDENT_DISK_FLAG_FULLY_ALLOCATED;
        if (Found->Subtype == VHDMP_SUBTYPE_DIFFERENCING)
            TypeFlags |= DEPENDENT_DISK_FLAG_MULT_BACKING_FILES;
        if (Found->Flags & VHDMP_ATTACH_READ_ONLY)
            TypeFlags |= DEPENDENT_DISK_FLAG_READ_ONLY;
    }
    if (Found->Flags & VHDMP_ATTACH_PERMANENT_LIFETIME)
        TypeFlags |= DEPENDENT_DISK_FLAG_PERMANENT_LIFETIME;
    if (Found->Flags & VHDMP_ATTACH_NO_DRIVE_LETTER)
        TypeFlags |= DEPENDENT_DISK_FLAG_NO_DRIVE_LETTER;

    if (StorageDependencyInfo->Version == STORAGE_DEPENDENCY_INFO_VERSION_1)
    {
        Needed = sizeof(STORAGE_DEPENDENCY_INFO) + sizeof(STORAGE_DEPENDENCY_INFO_TYPE_1);
        if (SizeUsed)
            *SizeUsed = Needed;
        StorageDependencyInfo->NumberEntries = 1;
        StorageDependencyInfo->Version1Entries[0].DependencyTypeFlags = TypeFlags;
        StorageDependencyInfo->Version1Entries[0].ProviderSpecificFlags = 0;
        StorageDependencyInfo->Version1Entries[0].VirtualStorageType.DeviceId = Found->DeviceId;
        StorageDependencyInfo->Version1Entries[0].VirtualStorageType.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
        HeapFree(GetProcessHeap(), 0, Output);
        return ERROR_SUCCESS;
    }

    FormatDevicePath(Found->DeviceId, Found->DeviceNumber, TRUE, Device, ARRAYSIZE(Device));
    Host = EntryString(Output, &Found->HostVolume, &HostLength);
    Relative = EntryString(Output, &Found->RelativePath, &RelativeLength);
    Needed = sizeof(STORAGE_DEPENDENCY_INFO) +
             (ULONG)(wcslen(Device) + 1 + HostLength + 1 + RelativeLength + 1) * sizeof(WCHAR);
    if (SizeUsed)
        *SizeUsed = Needed;
    if (StorageDependencyInfoSize < Needed)
    {
        HeapFree(GetProcessHeap(), 0, Output);
        return ERROR_INSUFFICIENT_BUFFER;
    }

    StorageDependencyInfo->NumberEntries = 1;
    Entry = &StorageDependencyInfo->Version2Entries[0];
    Entry->DependencyTypeFlags = TypeFlags;
    Entry->ProviderSpecificFlags = 0;
    Entry->VirtualStorageType.DeviceId = Found->DeviceId;
    Entry->VirtualStorageType.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    Entry->AncestorLevel = 0;
    Next = (PWSTR)((PUCHAR)StorageDependencyInfo + sizeof(STORAGE_DEPENDENCY_INFO));
    Entry->DependencyDeviceName = CopyDependencyString(&Next, Device, (ULONG)wcslen(Device));
    Entry->HostVolumeName = CopyDependencyString(&Next, Host, HostLength);
    Entry->DependentVolumeName = NULL;
    Entry->DependentVolumeRelativePath = CopyDependencyString(&Next, Relative, RelativeLength);
    HeapFree(GetProcessHeap(), 0, Output);
    return ERROR_SUCCESS;
}

static
DWORD
CreateImage(
    _In_ ULONG DeviceId,
    _In_ PCWSTR Path,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ BOOL Fixed,
    _In_ ULONG64 VirtualSize,
    _In_ ULONG BlockSize,
    _In_ ULONG LogicalSectorSize,
    _In_ ULONG PhysicalSectorSize,
    _In_ const GUID *UniqueId,
    _In_opt_ PCWSTR ParentPath)
{
    SECURITY_ATTRIBUTES Security;
    PVHDMP_CREATE_INPUT Input = NULL;
    PIMAGE_NAMES ParentNames = NULL, ChildNames = NULL;
    WCHAR Relative[MAX_PATH * 4], Volume[MAX_PATH * 5];
    HANDLE File, Parent = INVALID_HANDLE_VALUE, ControlHandle;
    ULONG Size, Offset;
    DWORD Error;

    ParentNames = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*ParentNames));
    ChildNames = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*ChildNames));
    if (!ParentNames || !ChildNames)
    {
        Error = ERROR_NOT_ENOUGH_MEMORY;
        goto Done;
    }
    Relative[0] = Volume[0] = 0;
    if (ParentPath)
    {
        Parent = CreateFileW(ParentPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (Parent == INVALID_HANDLE_VALUE)
        {
            Error = GetLastError();
            goto Done;
        }
        GetImageNames(Parent, ParentNames);
        if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHDX && ParentNames->HostVolume[0])
        {
            StringCchCopyW(Volume, ARRAYSIZE(Volume), ParentNames->HostVolume);
            StringCchCatW(Volume, ARRAYSIZE(Volume), ParentNames->RelativePath);
        }
    }

    Security.nLength = sizeof(Security);
    Security.lpSecurityDescriptor = SecurityDescriptor;
    Security.bInheritHandle = FALSE;
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, SecurityDescriptor ? &Security : NULL, CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        Error = GetLastError();
        goto Done;
    }
    if (ParentPath)
    {
        GetImageNames(File, ChildNames);
        MakeRelativePath(ChildNames->DosPath, ParentNames->DosPath, Relative, ARRAYSIZE(Relative));
    }

    Size = sizeof(*Input) + (ULONG)(wcslen(ParentNames->DosPath) + wcslen(Relative) + wcslen(Volume)) * sizeof(WCHAR);
    Input = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Input)
    {
        Error = ERROR_NOT_ENOUGH_MEMORY;
    }
    else
    {
        Input->FileHandle = (ULONG64)(ULONG_PTR)File;
        Input->ParentHandle = ParentPath ? (ULONG64)(ULONG_PTR)Parent : 0;
        Input->DeviceId = DeviceId;
        Input->Subtype = ParentPath ? VHDMP_SUBTYPE_DIFFERENCING : (Fixed ? VHDMP_SUBTYPE_FIXED : VHDMP_SUBTYPE_DYNAMIC);
        Input->VirtualSize = VirtualSize;
        Input->BlockSize = BlockSize;
        Input->LogicalSectorSize = LogicalSectorSize;
        Input->PhysicalSectorSize = PhysicalSectorSize;
        Input->UniqueId = *UniqueId;
        Offset = sizeof(*Input);
        PutString((PUCHAR)Input, &Offset, &Input->ParentAbsolutePath, ParentNames->DosPath);
        PutString((PUCHAR)Input, &Offset, &Input->ParentRelativePath, Relative);
        PutString((PUCHAR)Input, &Offset, &Input->ParentVolumePath, Volume);
        Error = OpenControl(&ControlHandle);
        if (Error == ERROR_SUCCESS)
        {
            Error = Control(ControlHandle, IOCTL_VHDMP_CREATE, Input, Size, NULL, 0, NULL);
            CloseHandle(ControlHandle);
        }
    }
    CloseHandle(File);
    if (Error != ERROR_SUCCESS)
        DeleteFileW(Path);

Done:
    if (Parent != INVALID_HANDLE_VALUE)
        CloseHandle(Parent);
    HeapFree(GetProcessHeap(), 0, Input);
    HeapFree(GetProcessHeap(), 0, ChildNames);
    HeapFree(GetProcessHeap(), 0, ParentNames);
    return Error;
}

DWORD
WINAPI
CreateVirtualDisk(
    _In_ PVIRTUAL_STORAGE_TYPE VirtualStorageType,
    _In_ PCWSTR Path,
    _In_ VIRTUAL_DISK_ACCESS_MASK VirtualDiskAccessMask,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ CREATE_VIRTUAL_DISK_FLAG Flags,
    _In_ ULONG ProviderSpecificFlags,
    _In_ PCREATE_VIRTUAL_DISK_PARAMETERS Parameters,
    _In_opt_ LPOVERLAPPED Overlapped,
    _Out_ PHANDLE Handle)
{
    WCHAR FullParent[MAX_PATH * 4];
    PCWSTR ParentPath, SourcePath;
    ULONG64 MaximumSize;
    ULONG DeviceId, BlockSize, SectorSize, PhysicalSectorSize = 0, AccessMask, Sector;
    GUID UniqueId;
    IMAGE_MODE Mode;
    DWORD Error;

    UNREFERENCED_PARAMETER(ProviderSpecificFlags);

    if (!VirtualStorageType || !Path || !Parameters || !Handle)
        return ERROR_INVALID_PARAMETER;
    if (!IsEqualGUID(&VirtualStorageType->VendorId, &VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT) &&
        !IsEqualGUID(&VirtualStorageType->VendorId, &VIRTUAL_STORAGE_TYPE_VENDOR_UNKNOWN))
    {
        return ERROR_VIRTDISK_PROVIDER_NOT_FOUND;
    }
    if (VirtualDiskAccessMask & ~VIRTUAL_DISK_ACCESS_ALL)
        return ERROR_INVALID_PARAMETER;
    if (Parameters->Version == CREATE_VIRTUAL_DISK_VERSION_3 && Parameters->Version3.SourceLimitPath &&
        *Parameters->Version3.SourceLimitPath && GetFileAttributesW(Parameters->Version3.SourceLimitPath) == INVALID_FILE_ATTRIBUTES)
    {
        return GetLastError();
    }
    if (Parameters->Version == CREATE_VIRTUAL_DISK_VERSION_1)
    {
        if (VirtualDiskAccessMask == VIRTUAL_DISK_ACCESS_NONE &&
            (VirtualStorageType->DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD || VirtualStorageType->DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHDX))
        {
            return ERROR_ACCESS_DENIED;
        }
        UniqueId = Parameters->Version1.UniqueId;
        MaximumSize = Parameters->Version1.MaximumSize;
        BlockSize = Parameters->Version1.BlockSizeInBytes;
        SectorSize = Parameters->Version1.SectorSizeInBytes;
        ParentPath = Parameters->Version1.ParentPath;
        SourcePath = Parameters->Version1.SourcePath;
        AccessMask = VirtualDiskAccessMask ? VirtualDiskAccessMask : VIRTUAL_DISK_ACCESS_ALL;
    }
    else if (Parameters->Version >= CREATE_VIRTUAL_DISK_VERSION_2 && Parameters->Version <= CREATE_VIRTUAL_DISK_VERSION_4)
    {
        if (VirtualDiskAccessMask != VIRTUAL_DISK_ACCESS_NONE)
            return ERROR_INVALID_PARAMETER;
        if (Parameters->Version == CREATE_VIRTUAL_DISK_VERSION_4 && Parameters->Version4.DataAlignment)
        {
            return VirtualStorageType->DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD ? ERROR_NOT_SUPPORTED : ERROR_INVALID_PARAMETER;
        }
        UniqueId = Parameters->Version2.UniqueId;
        MaximumSize = Parameters->Version2.MaximumSize;
        BlockSize = Parameters->Version2.BlockSizeInBytes;
        SectorSize = Parameters->Version2.SectorSizeInBytes;
        PhysicalSectorSize = Parameters->Version2.PhysicalSectorSizeInBytes;
        ParentPath = Parameters->Version2.ParentPath;
        SourcePath = Parameters->Version2.SourcePath;
        AccessMask = VIRTUAL_DISK_ACCESS_ALL;
    }
    else
    {
        return ERROR_INVALID_PARAMETER;
    }
    if (ParentPath && !*ParentPath)
        ParentPath = NULL;
    if (SourcePath && !*SourcePath)
        SourcePath = NULL;

    DeviceId = VirtualStorageType->DeviceId;
    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN)
        DeviceId = DeviceIdFromPath(Path);
    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
        return ERROR_INVALID_PARAMETER;
    if (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_VHD && DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_VHDX)
        return ERROR_NOT_SUPPORTED;
    if (Flags & ~CREATE_FLAGS_VALID)
        return ERROR_INVALID_PARAMETER;
    /* TODO: create from SourcePath */
    if (SourcePath)
        return ERROR_NOT_SUPPORTED;
    if (ParentPath && (Flags & CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION))
        return ERROR_INVALID_PARAMETER;

    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD)
    {
        if ((SectorSize && SectorSize != 512) || (PhysicalSectorSize && PhysicalSectorSize != 512))
            return ERROR_INVALID_PARAMETER;
        if (BlockSize && BlockSize != 512 * 1024 && BlockSize != 2 * 1024 * 1024)
            return ERROR_INVALID_PARAMETER;
        if (!ParentPath && MaximumSize > VHD_MAXIMUM_SIZE)
            return ERROR_INVALID_PARAMETER;
    }
    else
    {
        if ((SectorSize && SectorSize != 512 && SectorSize != 4096) ||
            (PhysicalSectorSize && PhysicalSectorSize != 512 && PhysicalSectorSize != 4096))
        {
            return ERROR_INVALID_PARAMETER;
        }
        if (BlockSize && (BlockSize < 1024 * 1024 || BlockSize > 256 * 1024 * 1024 || (BlockSize & (BlockSize - 1))))
            return ERROR_INVALID_PARAMETER;
        if (!ParentPath && MaximumSize > VHDX_MAXIMUM_SIZE)
            return ERROR_INVALID_PARAMETER;
    }
    Sector = SectorSize ? SectorSize : 512;
    if (!ParentPath && (MaximumSize < VHD_MINIMUM_SIZE || MaximumSize % Sector))
        return ERROR_INVALID_PARAMETER;
    if (ParentPath)
    {
        if (!GetFullPathNameW(ParentPath, ARRAYSIZE(FullParent), FullParent, NULL))
            return GetLastError();
        ParentPath = FullParent;
    }

    Error = CreateImage(DeviceId, Path, SecurityDescriptor, (Flags & CREATE_VIRTUAL_DISK_FLAG_FULL_PHYSICAL_ALLOCATION) != 0,
                        MaximumSize, BlockSize, SectorSize, PhysicalSectorSize, &UniqueId, ParentPath);
    if (Error != ERROR_SUCCESS)
        return Error;

    if (AccessMask & VIRTUAL_DISK_ACCESS_WRITABLE)
        Mode = ImageModeReadWrite;
    else if (AccessMask & VIRTUAL_DISK_ACCESS_ATTACH_RO)
        Mode = ImageModeReadOnly;
    else
        Mode = ImageModeInformation;
    Error = OpenImage(Path, DeviceId, AccessMask, Mode, OPEN_VIRTUAL_DISK_FLAG_NONE, FALSE, Handle);
    if (Error != ERROR_SUCCESS)
    {
        DeleteFileW(Path);
        return Error;
    }
    if (!Overlapped)
        return ERROR_SUCCESS;

    Overlapped->Internal = STATUS_SUCCESS;
    Overlapped->InternalHigh = 0;
    if (Overlapped->hEvent)
        SetEvent(Overlapped->hEvent);
    return ERROR_IO_PENDING;
}

/* TODO: differencing chains, merges, resizes and metadata of VHD and VHDX images */

DWORD
WINAPI
AddVirtualDiskParent(
    _In_ HANDLE VirtualDiskHandle,
    _In_ PCWSTR ParentPath)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(ParentPath);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
ApplySnapshotVhdSet(
    _In_ HANDLE VirtualDiskHandle,
    _In_ const PAPPLY_SNAPSHOT_VHDSET_PARAMETERS Parameters,
    _In_ APPLY_SNAPSHOT_VHDSET_FLAG Flags)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Flags);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
BreakMirrorVirtualDisk(
    _In_ HANDLE VirtualDiskHandle)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
CompactVirtualDisk(
    _In_ HANDLE VirtualDiskHandle,
    _In_ COMPACT_VIRTUAL_DISK_FLAG Flags,
    _In_opt_ PCOMPACT_VIRTUAL_DISK_PARAMETERS Parameters,
    _In_opt_ LPOVERLAPPED Overlapped)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Overlapped);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
DeleteSnapshotVhdSet(
    _In_ HANDLE VirtualDiskHandle,
    _In_ const PDELETE_SNAPSHOT_VHDSET_PARAMETERS Parameters,
    _In_ DELETE_SNAPSHOT_VHDSET_FLAG Flags)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Flags);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
DeleteVirtualDiskMetadata(
    _In_ HANDLE VirtualDiskHandle,
    _In_ LPGUID Item)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Item);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
EnumerateVirtualDiskMetadata(
    _In_ HANDLE VirtualDiskHandle,
    _Inout_ PULONG NumberOfItems,
    _Out_writes_to_(*NumberOfItems, *NumberOfItems) GUID *Items)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(NumberOfItems);
    UNREFERENCED_PARAMETER(Items);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
ExpandVirtualDisk(
    _In_ HANDLE VirtualDiskHandle,
    _In_ EXPAND_VIRTUAL_DISK_FLAG Flags,
    _In_ PEXPAND_VIRTUAL_DISK_PARAMETERS Parameters,
    _In_opt_ LPOVERLAPPED Overlapped)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Overlapped);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
GetVirtualDiskMetadata(
    _In_ HANDLE VirtualDiskHandle,
    _In_ LPGUID Item,
    _Inout_ PULONG MetaDataSize,
    _Out_writes_bytes_(*MetaDataSize) PVOID MetaData)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Item);
    UNREFERENCED_PARAMETER(MetaDataSize);
    UNREFERENCED_PARAMETER(MetaData);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
GetVirtualDiskOperationProgress(
    _In_ HANDLE VirtualDiskHandle,
    _In_ LPOVERLAPPED Overlapped,
    _Out_ PVIRTUAL_DISK_PROGRESS Progress)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Overlapped);
    UNREFERENCED_PARAMETER(Progress);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
MergeVirtualDisk(
    _In_ HANDLE VirtualDiskHandle,
    _In_ MERGE_VIRTUAL_DISK_FLAG Flags,
    _In_ PMERGE_VIRTUAL_DISK_PARAMETERS Parameters,
    _In_opt_ LPOVERLAPPED Overlapped)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Overlapped);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
MirrorVirtualDisk(
    _In_ HANDLE VirtualDiskHandle,
    _In_ MIRROR_VIRTUAL_DISK_FLAG Flags,
    _In_ PMIRROR_VIRTUAL_DISK_PARAMETERS Parameters,
    _In_ LPOVERLAPPED Overlapped)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Overlapped);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
ModifyVhdSet(
    _In_ HANDLE VirtualDiskHandle,
    _In_ const PMODIFY_VHDSET_PARAMETERS Parameters,
    _In_ MODIFY_VHDSET_FLAG Flags)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Flags);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
QueryChangesVirtualDisk(
    _In_ HANDLE VirtualDiskHandle,
    _In_ PCWSTR ChangeTrackingId,
    _In_ ULONG64 ByteOffset,
    _In_ ULONG64 ByteLength,
    _In_ QUERY_CHANGES_VIRTUAL_DISK_FLAG Flags,
    _Out_writes_to_(*RangeCount, *RangeCount) PQUERY_CHANGES_VIRTUAL_DISK_RANGE Ranges,
    _Inout_ PULONG RangeCount,
    _Out_ PULONG64 ProcessedLength)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(ChangeTrackingId);
    UNREFERENCED_PARAMETER(ByteOffset);
    UNREFERENCED_PARAMETER(ByteLength);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Ranges);
    UNREFERENCED_PARAMETER(RangeCount);
    UNREFERENCED_PARAMETER(ProcessedLength);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
ResizeVirtualDisk(
    _In_ HANDLE VirtualDiskHandle,
    _In_ RESIZE_VIRTUAL_DISK_FLAG Flags,
    _In_ PRESIZE_VIRTUAL_DISK_PARAMETERS Parameters,
    _In_opt_ LPOVERLAPPED Overlapped)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Overlapped);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
SetVirtualDiskInformation(
    _In_ HANDLE VirtualDiskHandle,
    _In_ PSET_VIRTUAL_DISK_INFO VirtualDiskInfo)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(VirtualDiskInfo);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
SetVirtualDiskMetadata(
    _In_ HANDLE VirtualDiskHandle,
    _In_ LPGUID Item,
    _In_ ULONG MetaDataSize,
    _In_reads_bytes_(MetaDataSize) PVOID MetaData)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Item);
    UNREFERENCED_PARAMETER(MetaDataSize);
    UNREFERENCED_PARAMETER(MetaData);
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
TakeSnapshotVhdSet(
    _In_ HANDLE VirtualDiskHandle,
    _In_ const PTAKE_SNAPSHOT_VHDSET_PARAMETERS Parameters,
    _In_ TAKE_SNAPSHOT_VHDSET_FLAG Flags)
{
    UNREFERENCED_PARAMETER(VirtualDiskHandle);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Flags);
    return ERROR_NOT_SUPPORTED;
}
