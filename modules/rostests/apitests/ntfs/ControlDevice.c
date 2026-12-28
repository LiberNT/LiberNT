/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test requests sent through a handle to the NTFS control device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>
#include <ntddstor.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <ndk/setypes.h>

static
HANDLE
OpenControlDevice(_In_ ACCESS_MASK Access)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Ntfs");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Handle,
                        Access | SYNCHRONIZE,
                        &Attributes,
                        &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_SYNCHRONOUS_IO_NONALERT);
    trace("open 0x%lx: 0x%lx\n", Access, Status);
    ok(Status == STATUS_SUCCESS, "Opening \\Ntfs for 0x%lx failed with 0x%lx\n", Access, Status);
    return NT_SUCCESS(Status) ? Handle : NULL;
}

static
NTSTATUS
QueryVolume(_In_ HANDLE Handle,
            _In_ FS_INFORMATION_CLASS Class)
{
    IO_STATUS_BLOCK IoStatus;
    UCHAR Buffer[512];
    NTSTATUS Status;

    Status = NtQueryVolumeInformationFile(Handle, &IoStatus, Buffer, sizeof(Buffer), Class);
    trace("volume class %d: 0x%lx\n", Class, Status);
    return Status;
}

static
NTSTATUS
QueryFile(_In_ HANDLE Handle,
          _In_ FILE_INFORMATION_CLASS Class)
{
    IO_STATUS_BLOCK IoStatus;
    UCHAR Buffer[512];
    NTSTATUS Status;

    Status = NtQueryInformationFile(Handle, &IoStatus, Buffer, sizeof(Buffer), Class);
    trace("file class %d: 0x%lx\n", Class, Status);
    return Status;
}

static
NTSTATUS
DeviceControl(_In_ HANDLE Handle,
              _In_ ULONG Code,
              _In_reads_bytes_opt_(InputLength) PVOID Input,
              _In_ ULONG InputLength)
{
    IO_STATUS_BLOCK IoStatus;
    UCHAR Buffer[512];
    NTSTATUS Status;

    Status = NtDeviceIoControlFile(Handle, NULL, NULL, NULL, &IoStatus, Code, Input, InputLength,
                                   Buffer, sizeof(Buffer));
    trace("ioctl 0x%lx: 0x%lx\n", Code, Status);
    return Status;
}

static
NTSTATUS
FileSystemControl(_In_ HANDLE Handle,
                  _In_ ULONG Code)
{
    IO_STATUS_BLOCK IoStatus;
    UCHAR Buffer[512];
    NTSTATUS Status;

    Status = NtFsControlFile(Handle, NULL, NULL, NULL, &IoStatus, Code, NULL, 0, Buffer, sizeof(Buffer));
    trace("fsctl 0x%lx: 0x%lx\n", Code, Status);
    return Status;
}

START_TEST(ControlDevice)
{
    STORAGE_PROPERTY_QUERY Query = { StorageDeviceProperty, PropertyStandardQuery };
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset = { { 0 } };
    LARGE_INTEGER Length = { { 1 } };
    UCHAR Buffer[512];
    ULONG Needed;
    HANDLE Handle;
    NTSTATUS Status;

    Handle = OpenControlDevice(FILE_READ_ATTRIBUTES);
    if (!Handle)
        return;

    ok_hex(DeviceControl(Handle, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query)), STATUS_INVALID_PARAMETER);
    ok_hex(DeviceControl(Handle, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0), STATUS_ACCESS_DENIED);

    ok_hex(QueryVolume(Handle, FileFsVolumeInformation), STATUS_INVALID_DEVICE_REQUEST);
    ok_hex(QueryVolume(Handle, FileFsSizeInformation), STATUS_INVALID_DEVICE_REQUEST);
    ok_hex(QueryVolume(Handle, FileFsDeviceInformation), STATUS_SUCCESS);
    ok_hex(QueryVolume(Handle, FileFsAttributeInformation), STATUS_INVALID_DEVICE_REQUEST);
    ok_hex(QueryVolume(Handle, FileFsFullSizeInformation), STATUS_INVALID_DEVICE_REQUEST);
    ok_hex(QueryVolume(Handle, FileFsSectorSizeInformation), STATUS_INVALID_DEVICE_REQUEST);

    ok_hex(QueryFile(Handle, FileBasicInformation), STATUS_INVALID_DEVICE_REQUEST);
    ok_hex(QueryFile(Handle, FileStandardInformation), STATUS_INVALID_DEVICE_REQUEST);

    ok_hex(FileSystemControl(Handle, FSCTL_IS_VOLUME_MOUNTED), STATUS_INVALID_DEVICE_REQUEST);
    ok_hex(FileSystemControl(Handle, FSCTL_GET_NTFS_VOLUME_DATA), STATUS_INVALID_DEVICE_REQUEST);
    NtClose(Handle);

    Handle = OpenControlDevice(FILE_READ_DATA | FILE_WRITE_DATA | FILE_READ_EA | FILE_WRITE_EA |
                               FILE_WRITE_ATTRIBUTES | READ_CONTROL);
    if (!Handle)
        return;

    ok_hex(DeviceControl(Handle, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0), STATUS_INVALID_PARAMETER);

    Status = NtFlushBuffersFile(Handle, &IoStatus);
    trace("flush: 0x%lx\n", Status);
    ok_hex(Status, STATUS_INVALID_DEVICE_REQUEST);

    Status = NtQueryDirectoryFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer),
                                  FileDirectoryInformation, TRUE, NULL, TRUE);
    trace("directory: 0x%lx\n", Status);
    ok_hex(Status, STATUS_INVALID_DEVICE_REQUEST);

    Status = NtQueryEaFile(Handle, &IoStatus, Buffer, sizeof(Buffer), TRUE, NULL, 0, NULL, TRUE);
    trace("ea: 0x%lx\n", Status);
    ok_hex(Status, STATUS_INVALID_DEVICE_REQUEST);

    Status = NtLockFile(Handle, NULL, NULL, NULL, &IoStatus, &Offset, &Length, 0, TRUE, FALSE);
    trace("lock: 0x%lx\n", Status);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    Status = NtQuerySecurityObject(Handle, OWNER_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Needed);
    trace("security: 0x%lx\n", Status);
    ok_hex(Status, STATUS_SUCCESS);

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Status = NtSetInformationFile(Handle, &IoStatus, Buffer, sizeof(FILE_BASIC_INFORMATION), FileBasicInformation);
    trace("set file: 0x%lx\n", Status);
    ok_hex(Status, STATUS_INVALID_DEVICE_REQUEST);

    ((PFILE_FULL_EA_INFORMATION)Buffer)->EaNameLength = 1;
    ((PFILE_FULL_EA_INFORMATION)Buffer)->EaName[0] = 'A';
    Status = NtSetEaFile(Handle, &IoStatus, Buffer, FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName) + 2);
    trace("set ea: 0x%lx\n", Status);
    ok_hex(Status, STATUS_INVALID_DEVICE_REQUEST);

    RtlZeroMemory(Buffer, sizeof(Buffer));
    ((PFILE_FS_LABEL_INFORMATION)Buffer)->VolumeLabelLength = sizeof(WCHAR);
    ((PFILE_FS_LABEL_INFORMATION)Buffer)->VolumeLabel[0] = L'A';
    Status = NtSetVolumeInformationFile(Handle, &IoStatus, Buffer, sizeof(FILE_FS_LABEL_INFORMATION),
                                        FileFsLabelInformation);
    trace("set label: 0x%lx\n", Status);
    ok_hex(Status, STATUS_INVALID_DEVICE_REQUEST);

    Status = NtReadFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer), &Offset, NULL);
    trace("read: 0x%lx\n", Status);
    ok_hex(Status, STATUS_INVALID_DEVICE_REQUEST);

    Status = NtWriteFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer), &Offset, NULL);
    trace("write: 0x%lx\n", Status);
    ok_hex(Status, STATUS_INVALID_DEVICE_REQUEST);
    NtClose(Handle);
}
