/*
 * PROJECT:     LiberNT Virtual Disk API
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Opens, attaches and detaches virtual disk images
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <stdarg.h>

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <windef.h>
#include <winbase.h>
#include <winioctl.h>
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <ntstatus.h>
#include <initguid.h>
#include <virtdisk.h>
#include <strsafe.h>
#include <libernt/drivers/vdisk.h>

#define ISO_SECTOR_SIZE 2048
#define ISO_DESCRIPTOR_OFFSET (16 * ISO_SECTOR_SIZE)

static
BOOL
IsEqualVendor(
    _In_ const GUID *Vendor,
    _In_ const GUID *Expected)
{
    return memcmp(Vendor, Expected, sizeof(GUID)) == 0;
}

static
DWORD
VdiskIoControl(
    _In_ HANDLE Handle,
    _In_ ULONG Code,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    if ((Handle == NULL) || (Handle == INVALID_HANDLE_VALUE))
        return ERROR_INVALID_HANDLE;

    Status = NtDeviceIoControlFile(Handle, NULL, NULL, NULL, &IoStatus, Code,
                                   Input, InputLength, Output, OutputLength);
    if (Status == STATUS_PENDING)
    {
        Status = NtWaitForSingleObject(Handle, FALSE, NULL);
        if (NT_SUCCESS(Status))
            Status = IoStatus.Status;
    }
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
}

static
DWORD
VdiskQuery(
    _In_ HANDLE Handle,
    _Out_ PVDISK_QUERY Query)
{
    return VdiskIoControl(Handle, IOCTL_VDISK_QUERY, NULL, 0, Query, sizeof(*Query));
}

static
DWORD
VdiskCompleteOverlapped(
    _In_opt_ LPOVERLAPPED Overlapped,
    _In_ DWORD Error)
{
    if (Overlapped == NULL)
        return Error;

    /* FIXME: the operation runs synchronously and only reports its result through the OVERLAPPED */
    Overlapped->Internal = (Error == ERROR_SUCCESS) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
    Overlapped->InternalHigh = 0;
    if (Overlapped->hEvent != NULL)
        SetEvent(Overlapped->hEvent);
    return Error;
}

static
DWORD
CheckIsoImage(
    _In_z_ PCWSTR Path)
{
    static const char *const Identifiers[] = { "CD001", "BEA01", "NSR02", "NSR03", "TEA01", "BOOT2", "CDW02" };
    UCHAR Descriptor[8];
    LARGE_INTEGER Offset;
    HANDLE File;
    DWORD Read = 0;
    DWORD Error = ERROR_FILE_CORRUPT;
    ULONG Index;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();

    Offset.QuadPart = ISO_DESCRIPTOR_OFFSET;
    if (SetFilePointerEx(File, Offset, NULL, FILE_BEGIN) &&
        ReadFile(File, Descriptor, sizeof(Descriptor), &Read, NULL) &&
        (Read == sizeof(Descriptor)))
    {
        for (Index = 0; Index < ARRAYSIZE(Identifiers); Index++)
        {
            if (memcmp(Descriptor + 1, Identifiers[Index], 5) == 0)
            {
                Error = ERROR_SUCCESS;
                break;
            }
        }
    }

    CloseHandle(File);
    return Error;
}

static
ULONG
DeviceIdFromPath(
    _In_z_ PCWSTR Path)
{
    PCWSTR Extension = wcsrchr(Path, L'.');

    if (Extension == NULL)
        return VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN;
    if (_wcsicmp(Extension, L".iso") == 0)
        return VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
    if (_wcsicmp(Extension, L".vhd") == 0)
        return VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
    if (_wcsicmp(Extension, L".vhdx") == 0)
        return VIRTUAL_STORAGE_TYPE_DEVICE_VHDX;
    if (_wcsicmp(Extension, L".vhds") == 0)
        return VIRTUAL_STORAGE_TYPE_DEVICE_VHDSET;
    return VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN;
}

static
DWORD
CheckUnsupportedImage(
    _In_z_ PCWSTR Path,
    _In_ ULONG DeviceId)
{
    UCHAR Signature[8];
    LARGE_INTEGER Offset;
    HANDLE File;
    DWORD Read = 0;
    BOOL Valid = FALSE;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();

    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHD)
    {
        Offset.QuadPart = -512;
        if (SetFilePointerEx(File, Offset, NULL, FILE_END) &&
            ReadFile(File, Signature, sizeof(Signature), &Read, NULL) && (Read == sizeof(Signature)))
        {
            Valid = (memcmp(Signature, "conectix", 8) == 0);
        }
    }
    else if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_VHDX)
    {
        if (ReadFile(File, Signature, sizeof(Signature), &Read, NULL) && (Read == sizeof(Signature)))
            Valid = (memcmp(Signature, "vhdxfile", 8) == 0);
    }
    CloseHandle(File);

    /* TODO: VHD, VHDX and VHD set images */
    return Valid ? ERROR_NOT_SUPPORTED : ERROR_FILE_CORRUPT;
}

static
DWORD
OpenControl(
    _Out_ PHANDLE Handle)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(VDISK_DEVICE_NAME);
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(Handle,
                          GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatus,
                          NULL,
                          0,
                          0,
                          FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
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
    UNICODE_STRING NtPath;
    PVDISK_OPEN Open;
    HANDLE Control;
    ULONG DeviceId;
    ULONG Length;
    DWORD Error;

    if ((VirtualStorageType == NULL) || (Path == NULL) || (Handle == NULL))
        return ERROR_INVALID_PARAMETER;
    if (!IsEqualVendor(&VirtualStorageType->VendorId, &VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT) &&
        !IsEqualVendor(&VirtualStorageType->VendorId, &VIRTUAL_STORAGE_TYPE_VENDOR_UNKNOWN))
    {
        return ERROR_INVALID_PARAMETER;
    }
    if (Flags & ~(OPEN_VIRTUAL_DISK_FLAG_NO_PARENTS | OPEN_VIRTUAL_DISK_FLAG_BLANK_FILE |
                  OPEN_VIRTUAL_DISK_FLAG_BOOT_DRIVE | OPEN_VIRTUAL_DISK_FLAG_CACHED_IO |
                  OPEN_VIRTUAL_DISK_FLAG_CUSTOM_DIFF_CHAIN | OPEN_VIRTUAL_DISK_FLAG_PARENT_CACHED_IO |
                  OPEN_VIRTUAL_DISK_FLAG_VHDSET_FILE_ONLY | OPEN_VIRTUAL_DISK_FLAG_IGNORE_RELATIVE_PARENT_LOCATOR |
                  OPEN_VIRTUAL_DISK_FLAG_NO_WRITE_HARDENING | OPEN_VIRTUAL_DISK_FLAG_SUPPORT_COMPRESSED_VOLUMES |
                  OPEN_VIRTUAL_DISK_FLAG_SUPPORT_SPARSE_FILES_ANY_FS | OPEN_VIRTUAL_DISK_FLAG_SUPPORT_ENCRYPTED_FILES))
    {
        return ERROR_INVALID_PARAMETER;
    }
    if ((Parameters != NULL) &&
        (Parameters->Version != OPEN_VIRTUAL_DISK_VERSION_1) &&
        (Parameters->Version != OPEN_VIRTUAL_DISK_VERSION_2) &&
        (Parameters->Version != OPEN_VIRTUAL_DISK_VERSION_3))
    {
        return ERROR_INVALID_PARAMETER;
    }

    *Handle = NULL;
    DeviceId = VirtualStorageType->DeviceId;
    if (DeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_UNKNOWN)
        DeviceId = DeviceIdFromPath(Path);

    if (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
    {
        if ((DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_VHD) &&
            (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_VHDX) &&
            (DeviceId != VIRTUAL_STORAGE_TYPE_DEVICE_VHDSET))
        {
            return ERROR_INVALID_PARAMETER;
        }
        return CheckUnsupportedImage(Path, DeviceId);
    }

    if ((VirtualDiskAccessMask & ~VIRTUAL_DISK_ACCESS_READ) != 0)
        return ERROR_INVALID_PARAMETER;

    Error = CheckIsoImage(Path);
    if (Error != ERROR_SUCCESS)
        return Error;

    if (!RtlDosPathNameToNtPathName_U(Path, &NtPath, NULL, NULL))
        return ERROR_PATH_NOT_FOUND;

    Length = FIELD_OFFSET(VDISK_OPEN, Path) + NtPath.Length;
    Open = HeapAlloc(GetProcessHeap(), 0, Length);
    if (Open == NULL)
    {
        RtlFreeUnicodeString(&NtPath);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    Open->Type = VDISK_TYPE_ISO;
    Open->PathLength = NtPath.Length;
    CopyMemory(Open->Path, NtPath.Buffer, NtPath.Length);
    RtlFreeUnicodeString(&NtPath);

    Error = OpenControl(&Control);
    if (Error == ERROR_SUCCESS)
    {
        Error = VdiskIoControl(Control, IOCTL_VDISK_OPEN, Open, Length, NULL, 0);
        if (Error == ERROR_SUCCESS)
            *Handle = Control;
        else
            NtClose(Control);
    }

    HeapFree(GetProcessHeap(), 0, Open);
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
    /* TODO: creating VHD and VHDX images */
    return ERROR_NOT_SUPPORTED;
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
    VDISK_ATTACH Attach;

    if ((Parameters != NULL) &&
        (Parameters->Version != ATTACH_VIRTUAL_DISK_VERSION_1) &&
        (Parameters->Version != ATTACH_VIRTUAL_DISK_VERSION_2))
    {
        return ERROR_INVALID_PARAMETER;
    }
    if (Flags & (ATTACH_VIRTUAL_DISK_FLAG_NO_LOCAL_HOST | ATTACH_VIRTUAL_DISK_FLAG_NON_PNP |
                 ATTACH_VIRTUAL_DISK_FLAG_RESTRICTED_RANGE | ATTACH_VIRTUAL_DISK_FLAG_SINGLE_PARTITION |
                 ATTACH_VIRTUAL_DISK_FLAG_REGISTER_VOLUME | ATTACH_VIRTUAL_DISK_FLAG_AT_BOOT))
    {
        /* TODO: attaching to a guest, non-PnP disks, restricted ranges and reattaching at boot */
        return ERROR_NOT_SUPPORTED;
    }
    if (!(Flags & ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY))
        return ERROR_ACCESS_DENIED;

    /* FIXME: ATTACH_VIRTUAL_DISK_FLAG_NO_DRIVE_LETTER still lets the mount manager assign a letter */
    Attach.Flags = (Flags & ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME) ? VDISK_ATTACH_PERMANENT : 0;
    return VdiskCompleteOverlapped(Overlapped,
                                   VdiskIoControl(VirtualDiskHandle, IOCTL_VDISK_ATTACH,
                                                  &Attach, sizeof(Attach), NULL, 0));
}

DWORD
WINAPI
DetachVirtualDisk(
    _In_ HANDLE VirtualDiskHandle,
    _In_ DETACH_VIRTUAL_DISK_FLAG Flags,
    _In_ ULONG ProviderSpecificFlags)
{
    if (Flags != DETACH_VIRTUAL_DISK_FLAG_NONE)
        return ERROR_INVALID_PARAMETER;
    return VdiskIoControl(VirtualDiskHandle, IOCTL_VDISK_DETACH, NULL, 0, NULL, 0);
}

DWORD
WINAPI
GetVirtualDiskPhysicalPath(
    _In_ HANDLE VirtualDiskHandle,
    _Inout_ PULONG DiskPathSizeInBytes,
    _Out_writes_bytes_(*DiskPathSizeInBytes) PWSTR DiskPath)
{
    WCHAR Buffer[32];
    VDISK_QUERY Query;
    ULONG Required;
    DWORD Error;

    if ((DiskPathSizeInBytes == NULL) || (DiskPath == NULL))
        return ERROR_INVALID_PARAMETER;

    Error = VdiskQuery(VirtualDiskHandle, &Query);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!Query.Attached)
        return ERROR_DEV_NOT_EXIST;

    StringCchPrintfW(Buffer, ARRAYSIZE(Buffer), L"\\\\.\\CDROM%lu", Query.DeviceNumber);
    Required = (ULONG)(wcslen(Buffer) + 1) * sizeof(WCHAR);
    if (*DiskPathSizeInBytes < Required)
    {
        *DiskPathSizeInBytes = Required;
        return ERROR_INSUFFICIENT_BUFFER;
    }

    CopyMemory(DiskPath, Buffer, Required);
    *DiskPathSizeInBytes = Required;
    return ERROR_SUCCESS;
}

DWORD
WINAPI
GetAllAttachedVirtualDiskPhysicalPaths(
    _Inout_ PULONG PathsBufferSizeInBytes,
    _Out_writes_bytes_(*PathsBufferSizeInBytes) PWSTR PathsBuffer)
{
    /* TODO: list every attached virtual disk */
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
GetStorageDependencyInformation(
    _In_ HANDLE ObjectHandle,
    _In_ GET_STORAGE_DEPENDENCY_FLAG Flags,
    _In_ ULONG StorageDependencyInfoSize,
    _Inout_ PSTORAGE_DEPENDENCY_INFO StorageDependencyInfo,
    _Inout_opt_ PULONG SizeUsed)
{
    /* TODO: report the images behind attached virtual disks */
    return ERROR_NOT_SUPPORTED;
}

DWORD
WINAPI
GetVirtualDiskInformation(
    _In_ HANDLE VirtualDiskHandle,
    _Inout_ PULONG VirtualDiskInfoSize,
    _Inout_updates_bytes_to_(*VirtualDiskInfoSize, *VirtualDiskInfoSize) PGET_VIRTUAL_DISK_INFO VirtualDiskInfo,
    _Out_opt_ PULONG SizeUsed)
{
    VDISK_QUERY Query;
    DWORD Error;

    if ((VirtualDiskInfoSize == NULL) || (VirtualDiskInfo == NULL) ||
        (*VirtualDiskInfoSize < sizeof(GET_VIRTUAL_DISK_INFO)))
    {
        return ERROR_INVALID_PARAMETER;
    }

    Error = VdiskQuery(VirtualDiskHandle, &Query);
    if (Error != ERROR_SUCCESS)
        return Error;

    switch (VirtualDiskInfo->Version)
    {
        case GET_VIRTUAL_DISK_INFO_SIZE:
            VirtualDiskInfo->Size.VirtualSize = Query.FileSize - (Query.FileSize % ISO_SECTOR_SIZE);
            VirtualDiskInfo->Size.PhysicalSize = Query.FileSize;
            VirtualDiskInfo->Size.BlockSize = 0;
            VirtualDiskInfo->Size.SectorSize = ISO_SECTOR_SIZE;
            break;

        case GET_VIRTUAL_DISK_INFO_VIRTUAL_STORAGE_TYPE:
            VirtualDiskInfo->VirtualStorageType.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
            VirtualDiskInfo->VirtualStorageType.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
            break;

        case GET_VIRTUAL_DISK_INFO_IDENTIFIER:
            return ERROR_INVALID_PARAMETER;

        default:
            /* TODO: the remaining information versions for ISO images */
            return ERROR_NOT_SUPPORTED;
    }

    if (SizeUsed != NULL)
        *SizeUsed = sizeof(GET_VIRTUAL_DISK_INFO);
    return ERROR_SUCCESS;
}
