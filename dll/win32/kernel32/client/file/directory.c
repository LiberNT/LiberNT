/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creation and removal of directories
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "../../include/fileops.h"

#define NDEBUG
#include <debug.h>

/* A directory leaves room for an 8.3 name below it */
#define MAX_DIRECTORY_PATH (MAX_PATH - 12)
#define MAX_EA_SIZE 0x10000

NTSTATUS
BasepReadReparsePoint(
    _In_ HANDLE Handle,
    _Outptr_ PREPARSE_DATA_BUFFER *Data)
{
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    *Data = RtlAllocateHeap(RtlGetProcessHeap(), 0, MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
    if (!*Data)
        return STATUS_NO_MEMORY;
    Status = NtFsControlFile(Handle, NULL, NULL, NULL, &Io, FSCTL_GET_REPARSE_POINT, NULL, 0,
                             *Data, MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
    if (!NT_SUCCESS(Status))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, *Data);
        *Data = NULL;
    }
    return Status;
}

NTSTATUS
BasepWriteReparsePoint(
    _In_ HANDLE Handle,
    _In_ PREPARSE_DATA_BUFFER Data)
{
    ULONG Header = IsReparseTagMicrosoft(Data->ReparseTag) ? REPARSE_DATA_BUFFER_HEADER_SIZE
                                                           : REPARSE_GUID_DATA_BUFFER_HEADER_SIZE;
    IO_STATUS_BLOCK Io;

    return NtFsControlFile(Handle, NULL, NULL, NULL, &Io, FSCTL_SET_REPARSE_POINT, Data,
                           Header + Data->ReparseDataLength, NULL, 0);
}

static BOOL
GetMountedVolume(
    _In_ PREPARSE_DATA_BUFFER Data,
    _Out_writes_(MAX_PATH) PWSTR Volume)
{
    static const UNICODE_STRING Prefix = RTL_CONSTANT_STRING(L"\\??\\Volume{");
    UNICODE_STRING Name;

    if (Data->ReparseTag != IO_REPARSE_TAG_MOUNT_POINT)
        return FALSE;
    Name.Buffer = (PWSTR)((PUCHAR)Data->MountPointReparseBuffer.PathBuffer +
                          Data->MountPointReparseBuffer.SubstituteNameOffset);
    Name.Length = Data->MountPointReparseBuffer.SubstituteNameLength;
    Name.MaximumLength = Name.Length;

    /* a junction names a directory below the volume, a volume mount point its root */
    if (Name.Length >= MAX_PATH * sizeof(WCHAR) || !RtlPrefixUnicodeString(&Prefix, &Name, TRUE) ||
        Name.Buffer[Name.Length / sizeof(WCHAR) - 1] != L'\\' ||
        wmemchr(Name.Buffer + 4, L'\\', Name.Length / sizeof(WCHAR) - 5) != NULL)
        return FALSE;

    RtlCopyMemory(Volume, Name.Buffer, Name.Length);
    Volume[1] = L'\\';
    Volume[Name.Length / sizeof(WCHAR)] = UNICODE_NULL;
    return TRUE;
}

BOOL
BasepIsVolumeMountPoint(
    _In_ HANDLE Handle,
    _Out_writes_(MAX_PATH) PWSTR Volume)
{
    PREPARSE_DATA_BUFFER Data;
    BOOL Mounted;

    if (!NT_SUCCESS(BasepReadReparsePoint(Handle, &Data)))
        return FALSE;
    Mounted = GetMountedVolume(Data, Volume);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Data);
    return Mounted;
}

static BOOL
GetNewDirectoryPath(
    _In_opt_ PCWSTR Name,
    _Out_ PUNICODE_STRING NtName)
{
    ULONG Length;

    if (!BasepGetNtPath(Name, NtName, NULL))
        return FALSE;

    if (wcsncmp(Name, L"\\\\?\\", 4) != 0 && !NtCurrentPeb()->IsLongPathAwareProcess)
    {
        Length = NtName->Length / sizeof(WCHAR) - 4;
        if (Length >= MAX_DIRECTORY_PATH)
        {
            RtlFreeUnicodeString(NtName);
            SetLastError(ERROR_FILENAME_EXCED_RANGE);
            return FALSE;
        }
    }
    return TRUE;
}

static NTSTATUS
CreateNew(
    _In_ PUNICODE_STRING Name,
    _In_opt_ LPSECURITY_ATTRIBUTES Security,
    _In_ ACCESS_MASK Access,
    _In_ ULONG FileAttributes,
    _In_opt_ PVOID Ea,
    _In_ ULONG EaSize,
    _Out_ PHANDLE Directory)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;

    InitializeObjectAttributes(&Attributes, Name, OBJ_CASE_INSENSITIVE, NULL,
                               Security ? Security->lpSecurityDescriptor : NULL);
    return NtCreateFile(Directory, Access | FILE_LIST_DIRECTORY | SYNCHRONIZE, &Attributes, &Io, NULL,
                        FileAttributes, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_CREATE,
                        FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT,
                        Ea, EaSize);
}

/*
 * @implemented
 */
BOOL
WINAPI
CreateDirectoryW(
    _In_ LPCWSTR lpPathName,
    _In_opt_ LPSECURITY_ATTRIBUTES lpSecurityAttributes)
{
    UNICODE_STRING Name;
    NTSTATUS Status;
    HANDLE Directory;

    if (!GetNewDirectoryPath(lpPathName, &Name))
        return FALSE;
    Status = CreateNew(&Name, lpSecurityAttributes, 0, FILE_ATTRIBUTE_NORMAL, NULL, 0, &Directory);
    RtlFreeUnicodeString(&Name);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    NtClose(Directory);
    return TRUE;
}

/*
 * @implemented
 */
BOOL
WINAPI
CreateDirectoryA(
    _In_ LPCSTR lpPathName,
    _In_opt_ LPSECURITY_ATTRIBUTES lpSecurityAttributes)
{
    UNICODE_STRING Name;
    BOOL Created;

    if (!Basep8BitStringToDynamicUnicodeString(&Name, lpPathName))
        return FALSE;
    Created = CreateDirectoryW(Name.Buffer, lpSecurityAttributes);
    RtlFreeUnicodeString(&Name);
    return Created;
}

static NTSTATUS
ReadExtendedAttributes(
    _In_ HANDLE File,
    _Outptr_result_maybenull_ PVOID *Ea,
    _Out_ PULONG EaSize)
{
    FILE_EA_INFORMATION Information;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    *Ea = NULL;
    *EaSize = 0;
    Status = NtQueryInformationFile(File, &Io, &Information, sizeof(Information), FileEaInformation);
    if (!NT_SUCCESS(Status) || Information.EaSize == 0)
        return STATUS_SUCCESS;

    /* the size counts the attributes as OS/2 packs them, the NT list is larger */
    *Ea = RtlAllocateHeap(RtlGetProcessHeap(), 0, MAX_EA_SIZE);
    if (!*Ea)
        return STATUS_NO_MEMORY;
    Status = NtQueryEaFile(File, &Io, *Ea, MAX_EA_SIZE, FALSE, NULL, 0, NULL, TRUE);
    if (NT_SUCCESS(Status))
    {
        *EaSize = (ULONG)Io.Information;
        return Status;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, *Ea);
    *Ea = NULL;
    return Status;
}

/*
 * @implemented
 */
BOOL
WINAPI
CreateDirectoryExW(
    _In_ LPCWSTR lpTemplateDirectory,
    _In_ LPCWSTR lpNewDirectory,
    _In_opt_ LPSECURITY_ATTRIBUTES lpSecurityAttributes)
{
    static const ULONG Options = FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT;
    PREPARSE_DATA_BUFFER Reparse = NULL;
    FILE_BASIC_INFORMATION Basic;
    OBJECT_ATTRIBUTES Attributes;
    WCHAR Volume[MAX_PATH], Path[MAX_PATH];
    HANDLE Template, Directory;
    IO_STATUS_BLOCK Io;
    UNICODE_STRING Name;
    PVOID Ea = NULL;
    NTSTATUS Status;
    ULONG EaSize = 0, Length;
    BOOL Mounted = FALSE;

    if (!BasepGetNtPath(lpTemplateDirectory, &Name, NULL))
        return FALSE;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Template, FILE_LIST_DIRECTORY | FILE_READ_EA | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                        &Attributes, &Io, FILE_SHARE_ALL, Options | FILE_OPEN_REPARSE_POINT);
    if (Status == STATUS_INVALID_PARAMETER)
        Status = NtOpenFile(&Template, FILE_LIST_DIRECTORY | FILE_READ_EA | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                            &Attributes, &Io, FILE_SHARE_ALL, Options);
    RtlFreeUnicodeString(&Name);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    Status = NtQueryInformationFile(Template, &Io, &Basic, sizeof(Basic), FileBasicInformation);
    if (NT_SUCCESS(Status) && (Basic.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        Status = BasepReadReparsePoint(Template, &Reparse);
    if (NT_SUCCESS(Status))
        Status = ReadExtendedAttributes(Template, &Ea, &EaSize);
    NtClose(Template);

    if (NT_SUCCESS(Status))
    {
        if (!GetNewDirectoryPath(lpNewDirectory, &Name))
        {
            Status = STATUS_OBJECT_PATH_INVALID;
            goto Free;
        }
        Status = CreateNew(&Name, lpSecurityAttributes, Reparse ? DELETE | FILE_WRITE_ATTRIBUTES : 0,
                           Basic.FileAttributes & ~(FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY),
                           Ea, EaSize, &Directory);
        RtlFreeUnicodeString(&Name);
    }
    if (NT_SUCCESS(Status) && Reparse)
    {
        Mounted = GetMountedVolume(Reparse, Volume);
        if (!Mounted)
        {
            Status = BasepWriteReparsePoint(Directory, Reparse);
            if (!NT_SUCCESS(Status))
            {
                BasepDeleteByHandle(Directory);
                NtClose(Directory);
            }
        }
    }
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        goto Free;
    }
    NtClose(Directory);

    /* the mount manager has to learn of a new mount point */
    if (Mounted)
    {
        Length = GetFullPathNameW(lpNewDirectory, RTL_NUMBER_OF(Path) - 1, Path, NULL);
        if (Length == 0 || Length >= RTL_NUMBER_OF(Path) - 1)
        {
            SetLastError(ERROR_FILENAME_EXCED_RANGE);
            Status = STATUS_UNSUCCESSFUL;
        }
        else
        {
            if (Path[Length - 1] != L'\\')
            {
                Path[Length] = L'\\';
                Path[Length + 1] = UNICODE_NULL;
            }
            if (!SetVolumeMountPointW(Path, Volume))
                Status = STATUS_UNSUCCESSFUL;
        }
    }

Free:
    if (Reparse)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Reparse);
    if (Ea)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Ea);
    return NT_SUCCESS(Status);
}

/*
 * @implemented
 */
BOOL
WINAPI
RemoveDirectoryW(
    _In_ LPCWSTR lpPathName)
{
    static const ULONG Options = FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT | FILE_OPEN_FOR_BACKUP_INTENT;
    FILE_ATTRIBUTE_TAG_INFORMATION Tag;
    WCHAR Volume[MAX_PATH], Path[MAX_PATH];
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Io;
    HANDLE Directory;
    NTSTATUS Status;
    ULONG Length;

    if (!BasepGetNtPath(lpPathName, &Name, NULL))
        return FALSE;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Directory, DELETE | FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_ALL,
                        Options | FILE_OPEN_REPARSE_POINT);
    if (Status == STATUS_INVALID_PARAMETER)
        Status = NtOpenFile(&Directory, DELETE | FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_ALL,
                            Options);

    if (NT_SUCCESS(Status) &&
        NT_SUCCESS(NtQueryInformationFile(Directory, &Io, &Tag, sizeof(Tag), FileAttributeTagInformation)) &&
        (Tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        if (Tag.ReparseTag == IO_REPARSE_TAG_MOUNT_POINT && BasepIsVolumeMountPoint(Directory, Volume))
        {
            Length = GetFullPathNameW(lpPathName, RTL_NUMBER_OF(Path) - 1, Path, NULL);
            if (Length != 0 && Length < RTL_NUMBER_OF(Path) - 1)
            {
                if (Path[Length - 1] != L'\\')
                {
                    Path[Length] = L'\\';
                    Path[Length + 1] = UNICODE_NULL;
                }
                /* the directory below goes even when the mount manager does not know the mount point */
                DeleteVolumeMountPointW(Path);
            }
        }
        else if (Tag.ReparseTag != IO_REPARSE_TAG_MOUNT_POINT && Tag.ReparseTag != IO_REPARSE_TAG_SYMLINK)
        {
            HANDLE Target;

            Status = NtOpenFile(&Target, DELETE | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_ALL, Options);
            if (NT_SUCCESS(Status))
            {
                NtClose(Directory);
                Directory = Target;
            }
            else if (Status == STATUS_IO_REPARSE_TAG_NOT_HANDLED)
            {
                Status = STATUS_SUCCESS;
            }
            else
            {
                NtClose(Directory);
            }
        }
    }
    RtlFreeUnicodeString(&Name);

    if (NT_SUCCESS(Status))
    {
        Status = BasepDeleteByHandle(Directory);
        NtClose(Directory);
    }
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @implemented
 */
BOOL
WINAPI
RemoveDirectoryA(
    _In_ LPCSTR lpPathName)
{
    UNICODE_STRING Name;
    BOOL Removed;

    if (!Basep8BitStringToDynamicUnicodeString(&Name, lpPathName))
        return FALSE;
    Removed = RemoveDirectoryW(Name.Buffer);
    RtlFreeUnicodeString(&Name);
    return Removed;
}
