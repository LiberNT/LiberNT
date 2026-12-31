/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/file/mntpoint.c
 * PURPOSE:         File volume mount point functions
 * PROGRAMMER:      Pierre Schweitzer (pierre@reactos.org)
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <k32.h>
#include <mountmgr.h>
#include "../../include/fileops.h"

#define NDEBUG
#include <debug.h>

typedef struct _REPARSE_INDEX_ENTRY
{
    LONGLONG FileReference;
    ULONG Tag;
} REPARSE_INDEX_ENTRY;

typedef struct _FIND_MOUNT_POINT
{
    HANDLE Index;
    BOOLEAN Started;
    UNICODE_STRING Current;
} FIND_MOUNT_POINT, *PFIND_MOUNT_POINT;

static HANDLE
BasepOpenMountManager(VOID)
{
    return CreateFileW(MOUNTMGR_DOS_DEVICE_NAME, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
}

static BOOL
BasepControlMountManager(
    _In_ DWORD Code,
    _In_ PVOID Input,
    _In_ DWORD InputSize,
    _Out_writes_bytes_opt_(OutputSize) PVOID Output,
    _In_ DWORD OutputSize)
{
    HANDLE Manager = BasepOpenMountManager();
    DWORD Returned;
    BOOL Result;

    if (Manager == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = DeviceIoControl(Manager, Code, Input, InputSize, Output, OutputSize, &Returned, NULL);
    CloseHandle(Manager);
    return Result;
}

/* Returns a heap block. The first call only asks for the size, so a success leaves ERROR_MORE_DATA behind */
PVOID
BasepQueryMountManager(
    _In_ DWORD Code,
    _In_ PVOID Input,
    _In_ DWORD InputSize)
{
    DWORD Size = Code == IOCTL_MOUNTMGR_QUERY_POINTS ? sizeof(MOUNTMGR_MOUNT_POINTS) : sizeof(MOUNTMGR_VOLUME_PATHS);
    HANDLE Manager = BasepOpenMountManager();
    PVOID Output = NULL;
    DWORD Returned;
    BOOL Result;

    ASSERT(Code == IOCTL_MOUNTMGR_QUERY_POINTS || Code == IOCTL_MOUNTMGR_QUERY_DOS_VOLUME_PATH ||
           Code == IOCTL_MOUNTMGR_QUERY_DOS_VOLUME_PATHS);
    if (Manager == INVALID_HANDLE_VALUE)
        return NULL;
    for (;;)
    {
        Output = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size);
        if (!Output)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            break;
        }
        Result = DeviceIoControl(Manager, Code, Input, InputSize, Output, Size, &Returned, NULL);
        if (Result)
            break;

        /* Both answers start with the size they need */
        Returned = *(PULONG)Output;
        if (Code != IOCTL_MOUNTMGR_QUERY_POINTS && Returned <= MAXLONG)
            Returned += sizeof(MOUNTMGR_VOLUME_PATHS);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Output);
        Output = NULL;
        if (GetLastError() != ERROR_MORE_DATA || Returned <= Size)
            break;
        Size = Returned;
    }
    CloseHandle(Manager);
    return Output;
}

/* Turns \??\Volume{...} into \\?\Volume{...}\ */
BOOL
BasepCopyVolumeName(
    _In_ PCUNICODE_STRING Link,
    _Out_writes_z_(Size) PWSTR VolumeName,
    _In_ DWORD Size)
{
    ASSERT(Link->Length == (BASEP_VOLUME_NAME_SIZE - 2) * sizeof(WCHAR));
    if (Size < BASEP_VOLUME_NAME_SIZE)
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    RtlCopyMemory(VolumeName, Link->Buffer, Link->Length);
    VolumeName[1] = L'\\';
    VolumeName[BASEP_VOLUME_NAME_SIZE - 2] = L'\\';
    VolumeName[BASEP_VOLUME_NAME_SIZE - 1] = UNICODE_NULL;
    return TRUE;
}

/* Finds the volume name among the links the mount manager has for a device */
BOOL
BasepVolumeNameOfTarget(
    _In_ PCUNICODE_STRING Device,
    _Out_writes_z_(Size) PWSTR VolumeName,
    _In_ DWORD Size)
{
    struct
    {
        MOUNTMGR_MOUNT_POINT Point;
        WCHAR Text[BASEP_DEVICE_NAME_SIZE];
    } Query = { { 0 } };
    PMOUNTMGR_MOUNT_POINTS Points;
    UNICODE_STRING Name;
    BOOL Result = FALSE;
    ULONG i;

    if (Device->Length > sizeof(Query.Text))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    RtlCopyMemory(Query.Text, Device->Buffer, Device->Length);
    Query.Point.DeviceNameOffset = (ULONG)((PUCHAR)Query.Text - (PUCHAR)&Query);
    Query.Point.DeviceNameLength = Device->Length;
    Points = BasepQueryMountManager(IOCTL_MOUNTMGR_QUERY_POINTS, &Query, Query.Point.DeviceNameOffset + Device->Length);
    if (!Points)
        return FALSE;

    for (i = 0; i < Points->NumberOfMountPoints; i++)
    {
        Name.Buffer = (PWSTR)((PUCHAR)Points + Points->MountPoints[i].SymbolicLinkNameOffset);
        Name.Length = Name.MaximumLength = Points->MountPoints[i].SymbolicLinkNameLength;
        if (MOUNTMGR_IS_NT_VOLUME_NAME(&Name))
            break;
    }
    if (i < Points->NumberOfMountPoints)
        Result = BasepCopyVolumeName(&Name, VolumeName, Size);
    else
        SetLastError(ERROR_INVALID_PARAMETER);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Points);
    return Result;
}

/* Asks the device behind a DOS device for its name */
static BOOL
BasepVolumeNameOfDevice(
    _In_ PCWSTR DosDevice,
    _Out_writes_z_(Size) PWSTR VolumeName,
    _In_ DWORD Size)
{
    union
    {
        MOUNTDEV_NAME Name;
        UCHAR Bytes[FIELD_OFFSET(MOUNTDEV_NAME, Name) + BASEP_DEVICE_NAME_SIZE * sizeof(WCHAR)];
    } Answer = { { 0 } };
    WCHAR Path[BASEP_VOLUME_NAME_SIZE + 4] = L"\\\\.\\";
    UNICODE_STRING Target;
    HANDLE Device;
    DWORD Returned;
    BOOL Result;

    ASSERT(wcslen(DosDevice) < BASEP_VOLUME_NAME_SIZE);
    wcscpy(Path + 4, DosDevice);
    Device = CreateFileW(Path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Device == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = DeviceIoControl(Device, IOCTL_MOUNTDEV_QUERY_DEVICE_NAME, NULL, 0, &Answer, sizeof(Answer), &Returned, NULL);
    CloseHandle(Device);
    if (!Result)
        return FALSE;
    Target.Buffer = Answer.Name.Name;
    Target.Length = Target.MaximumLength = Answer.Name.NameLength;
    return BasepVolumeNameOfTarget(&Target, VolumeName, Size);
}

static BOOL
BasepVolumeNameOfDirectory(
    _In_ PCWSTR Directory,
    _Out_writes_z_(Size) PWSTR VolumeName,
    _In_ DWORD Size)
{
    PREPARSE_DATA_BUFFER Data;
    WCHAR Device[BASEP_VOLUME_NAME_SIZE];
    UNICODE_STRING Target;
    NTSTATUS Status;
    HANDLE Handle;
    BOOL Result = FALSE;

    Handle = CreateFileW(Directory, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Status = BasepReadReparsePoint(Handle, &Data);
    CloseHandle(Handle);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    SetLastError(ERROR_INVALID_PARAMETER);
    if (Data->ReparseTag == IO_REPARSE_TAG_MOUNT_POINT)
    {
        Target.Buffer = Data->MountPointReparseBuffer.PathBuffer +
                        Data->MountPointReparseBuffer.SubstituteNameOffset / sizeof(WCHAR);
        Target.Length = Target.MaximumLength = Data->MountPointReparseBuffer.SubstituteNameLength;
        if (MOUNTMGR_IS_NT_VOLUME_NAME_WB(&Target))
        {
            Target.Length -= 5 * sizeof(WCHAR);
            RtlCopyMemory(Device, Target.Buffer + 4, Target.Length);
            Device[Target.Length / sizeof(WCHAR)] = UNICODE_NULL;
            Result = BasepVolumeNameOfDevice(Device, VolumeName, Size);
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Data);
    return Result;
}

/* Gives the DOS device a drive or volume path stands for, or an empty name */
static VOID
BasepGetPathDevice(
    _In_ PCWSTR Path,
    _Out_writes_(BASEP_VOLUME_NAME_SIZE) PWSTR Device)
{
    PCWSTR Name = Path;
    UNICODE_STRING Volume;
    ULONG Length = 0;

    if (Name[0] == L'\\' && Name[1] == L'\\' && (Name[2] == L'?' || Name[2] == L'.') && Name[3] == L'\\')
        Name += 4;
    RtlInitUnicodeString(&Volume, Path);
    if (Name[0] && Name[1] == L':' && Name[2] == L'\\' && !Name[3])
        Length = 2;
    else if (MOUNTMGR_IS_DOS_VOLUME_NAME_WB(&Volume))
        Length = Volume.Length / sizeof(WCHAR) - 5;
    ASSERT(Length < BASEP_VOLUME_NAME_SIZE);
    RtlCopyMemory(Device, Name, Length * sizeof(WCHAR));
    Device[Length] = UNICODE_NULL;
}

BOOL
WINAPI
GetVolumeNameForVolumeMountPointW(
    LPCWSTR lpszVolumeMountPoint,
    LPWSTR lpszVolumeName,
    DWORD cchBufferLength)
{
    WCHAR Device[BASEP_VOLUME_NAME_SIZE], VolumeName[BASEP_VOLUME_NAME_SIZE];
    SIZE_T Length;
    PWSTR Path;
    ULONG Size;
    BOOL Result;

    if (!lpszVolumeMountPoint || !lpszVolumeName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* The caller can give the same buffer for both names */
    Length = wcslen(lpszVolumeMountPoint);
    Size = Length && lpszVolumeMountPoint[Length - 1] == L'\\' ? RtlGetFullPathName_U(lpszVolumeMountPoint, 0, NULL, NULL) : 0;
    Path = Size ? RtlAllocateHeap(RtlGetProcessHeap(), 0, Size) : NULL;
    Length = Path ? RtlGetFullPathName_U(lpszVolumeMountPoint, Size, Path, NULL) : 0;
    if (cchBufferLength)
        *lpszVolumeName = UNICODE_NULL;
    if (!Path)
    {
        SetLastError(Size ? ERROR_NOT_ENOUGH_MEMORY : ERROR_INVALID_NAME);
        return FALSE;
    }
    if (!Length || Length >= Size)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }

    BasepGetPathDevice(Path, Device);
    Result = Device[0] && BasepVolumeNameOfDevice(Device, VolumeName, RTL_NUMBER_OF(VolumeName));

    /* An unknown volume name is reported as the missing path it is */
    if (!Result && (!Device[0] || Device[1] != L':'))
        Result = BasepVolumeNameOfDirectory(Path, VolumeName, RTL_NUMBER_OF(VolumeName));
    RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
    if (!Result)
        return FALSE;

    if (cchBufferLength < RTL_NUMBER_OF(VolumeName))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    RtlCopyMemory(lpszVolumeName, VolumeName, sizeof(VolumeName));
    return TRUE;
}

BOOL
WINAPI
GetVolumeNameForVolumeMountPointA(
    LPCSTR lpszVolumeMountPoint,
    LPSTR lpszVolumeName,
    DWORD cchBufferLength)
{
    WCHAR VolumeName[BASEP_VOLUME_NAME_SIZE];
    PWSTR MountPoint;
    BOOL Result;
    ULONG i;

    if (!lpszVolumeName || !cchBufferLength)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!lpszVolumeMountPoint)
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    MountPoint = FilenameA2W(lpszVolumeMountPoint);
    Result = MountPoint &&
             GetVolumeNameForVolumeMountPointW(MountPoint, VolumeName, min(cchBufferLength, RTL_NUMBER_OF(VolumeName)));
    RtlFreeHeap(RtlGetProcessHeap(), 0, MountPoint);
    if (!Result)
        return FALSE;

    /* The name holds only ASCII characters */
    for (i = 0; i < RTL_NUMBER_OF(VolumeName); i++)
        lpszVolumeName[i] = (CHAR)VolumeName[i];
    return TRUE;
}

static BOOL
BasepIsDriveRoot(
    _In_ PCWSTR Path)
{
    return Path[0] && Path[1] == L':' && Path[2] == L'\\' && !Path[3];
}

static BOOL
BasepEndsInBackslash(
    _In_ PCWSTR Path)
{
    SIZE_T Length = wcslen(Path);

    if (Length && Path[Length - 1] == L'\\')
        return TRUE;
    SetLastError(ERROR_INVALID_NAME);
    return FALSE;
}

static BOOL
BasepIsDirectoryEmpty(
    _In_ HANDLE Directory)
{
    union
    {
        FILE_DIRECTORY_INFORMATION Information;
        UCHAR Bytes[sizeof(FILE_DIRECTORY_INFORMATION) + MAX_PATH * sizeof(WCHAR)];
    } Entry;
    PCWSTR Name = Entry.Information.FileName;
    BOOLEAN Restart = TRUE;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    ULONG Length;

    do
    {
        Status = NtQueryDirectoryFile(Directory, NULL, NULL, NULL, &Io, &Entry, sizeof(Entry), FileDirectoryInformation,
                                      TRUE, NULL, Restart);
        Restart = FALSE;
        Length = NT_SUCCESS(Status) ? Entry.Information.FileNameLength / sizeof(WCHAR) : 0;
    } while (NT_SUCCESS(Status) && Name[0] == L'.' && (Length == 1 || (Length == 2 && Name[1] == L'.')));
    return !NT_SUCCESS(Status);
}

static HANDLE
BasepOpenMountDirectory(
    _In_ PCWSTR Directory)
{
    return CreateFileW(Directory, GENERIC_WRITE | FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                       FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

static BOOL
BasepTellMountManager(
    _In_ DWORD Code,
    _In_ PCWSTR MountPoint,
    _In_ PCUNICODE_STRING Target)
{
    PMOUNTMGR_VOLUME_MOUNT_POINT Input;
    UNICODE_STRING Source;
    ULONG Size;
    BOOL Result;

    if (!RtlDosPathNameToNtPathName_U(MountPoint, &Source, NULL, NULL))
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }
    Size = sizeof(*Input) + Source.Length + Target->Length;
    Input = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (Input && Size <= MAXUSHORT)
    {
        Input->SourceVolumeNameOffset = sizeof(*Input);
        Input->SourceVolumeNameLength = Source.Length;
        Input->TargetVolumeNameOffset = Input->SourceVolumeNameOffset + Source.Length;
        Input->TargetVolumeNameLength = Target->Length;
        RtlCopyMemory(Input + 1, Source.Buffer, Source.Length);
        RtlCopyMemory((PUCHAR)Input + Input->TargetVolumeNameOffset, Target->Buffer, Target->Length);
        Result = BasepControlMountManager(Code, Input, Size, NULL, 0);
    }
    else
    {
        SetLastError(Input ? ERROR_FILENAME_EXCED_RANGE : ERROR_NOT_ENOUGH_MEMORY);
        Result = FALSE;
    }
    if (Input)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Input);
    RtlFreeUnicodeString(&Source);
    return Result;
}

static BOOL
BasepCreateDriveLetter(
    _In_ WCHAR Letter,
    _In_ PCUNICODE_STRING Target)
{
    WCHAR Link[] = L"\\DosDevices\\?:";
    struct
    {
        MOUNTMGR_CREATE_POINT_INPUT Input;
        UCHAR Text[sizeof(Link) + BASEP_VOLUME_NAME_SIZE * sizeof(WCHAR)];
    } Create;
    PUCHAR Text = Create.Text;

    ASSERT(Target->Length <= BASEP_VOLUME_NAME_SIZE * sizeof(WCHAR));
    Link[12] = RtlUpcaseUnicodeChar(Letter);
    Create.Input.SymbolicLinkNameOffset = (USHORT)(Text - (PUCHAR)&Create);
    Create.Input.SymbolicLinkNameLength = sizeof(Link) - sizeof(UNICODE_NULL);
    Create.Input.DeviceNameOffset = Create.Input.SymbolicLinkNameOffset + Create.Input.SymbolicLinkNameLength;
    Create.Input.DeviceNameLength = Target->Length;
    RtlCopyMemory(Text, Link, Create.Input.SymbolicLinkNameLength);
    RtlCopyMemory((PUCHAR)&Create + Create.Input.DeviceNameOffset, Target->Buffer, Target->Length);
    return BasepControlMountManager(IOCTL_MOUNTMGR_CREATE_POINT, &Create,
                                    Create.Input.DeviceNameOffset + Create.Input.DeviceNameLength, NULL, 0);
}

static BOOL
BasepDeleteDriveLetter(
    _In_ WCHAR Letter)
{
    WCHAR Link[] = L"\\DosDevices\\?:";
    struct
    {
        MOUNTMGR_MOUNT_POINT Point;
        WCHAR Link[RTL_NUMBER_OF(Link)];
    } Input = { 0 };
    PMOUNTMGR_MOUNT_POINTS Points;
    const ULONG PointsSize = 4096;
    BOOL Result;

    Points = RtlAllocateHeap(RtlGetProcessHeap(), 0, PointsSize);
    if (!Points)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Link[12] = RtlUpcaseUnicodeChar(Letter);
    Input.Point.SymbolicLinkNameOffset = (ULONG)((PUCHAR)Input.Link - (PUCHAR)&Input);
    Input.Point.SymbolicLinkNameLength = sizeof(Link) - sizeof(UNICODE_NULL);
    RtlCopyMemory(Input.Link, Link, sizeof(Link));
    Result = BasepControlMountManager(IOCTL_MOUNTMGR_DELETE_POINTS, &Input, sizeof(Input), Points, PointsSize);
    if (Result && !Points->NumberOfMountPoints)
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
        Result = FALSE;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Points);
    return Result;
}

static BOOL
BasepDeleteMountDirectory(
    _In_ PCWSTR Directory)
{
    REPARSE_DATA_BUFFER Data = { IO_REPARSE_TAG_MOUNT_POINT };
    DWORD Returned;
    HANDLE Handle;
    BOOL Result;

    Handle = BasepOpenMountDirectory(Directory);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = DeviceIoControl(Handle, FSCTL_DELETE_REPARSE_POINT, &Data, REPARSE_DATA_BUFFER_HEADER_SIZE, NULL, 0, &Returned, NULL);
    CloseHandle(Handle);
    return Result;
}

/* Target is \??\Volume{...}, the reparse point keeps it with a backslash at its end */
static BOOL
BasepCreateMountDirectory(
    _In_ PCWSTR Directory,
    _In_ PCUNICODE_STRING Target)
{
    union
    {
        REPARSE_DATA_BUFFER Data;
        UCHAR Bytes[FIELD_OFFSET(REPARSE_DATA_BUFFER, MountPointReparseBuffer.PathBuffer) +
                    (BASEP_VOLUME_NAME_SIZE + 1) * sizeof(WCHAR)];
    } Reparse = { 0 };
    USHORT Length = Target->Length + sizeof(WCHAR);
    NTSTATUS Status;
    HANDLE Handle;
    DWORD Error, Flags;

    ASSERT(Length == (BASEP_VOLUME_NAME_SIZE - 1) * sizeof(WCHAR));
    Reparse.Data.ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    Reparse.Data.ReparseDataLength = sizeof(Reparse.Bytes) - REPARSE_DATA_BUFFER_HEADER_SIZE;
    Reparse.Data.MountPointReparseBuffer.SubstituteNameLength = Length;
    Reparse.Data.MountPointReparseBuffer.PrintNameOffset = Length + sizeof(UNICODE_NULL);
    RtlCopyMemory(Reparse.Data.MountPointReparseBuffer.PathBuffer, Target->Buffer, Target->Length);
    Reparse.Data.MountPointReparseBuffer.PathBuffer[Target->Length / sizeof(WCHAR)] = L'\\';

    Handle = BasepOpenMountDirectory(Directory);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    /* FIXME: the file system has to refuse a directory with entries, and the NTFS driver does not */
    if (GetVolumeInformationByHandleW(Handle, NULL, 0, NULL, NULL, &Flags, NULL, 0) &&
        (Flags & FILE_SUPPORTS_REPARSE_POINTS) && !BasepIsDirectoryEmpty(Handle))
    {
        CloseHandle(Handle);
        SetLastError(ERROR_DIR_NOT_EMPTY);
        return FALSE;
    }
    Status = BasepWriteReparsePoint(Handle, &Reparse.Data);
    CloseHandle(Handle);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    if (BasepTellMountManager(IOCTL_MOUNTMGR_VOLUME_MOUNT_POINT_CREATED, Directory, Target))
        return TRUE;

    Error = GetLastError();
    BasepDeleteMountDirectory(Directory);
    SetLastError(Error);
    return FALSE;
}

BOOL
WINAPI
SetVolumeMountPointW(
    LPCWSTR lpszVolumeMountPoint,
    LPCWSTR lpszVolumeName)
{
    WCHAR TargetBuffer[BASEP_VOLUME_NAME_SIZE], Device[BASEP_VOLUME_NAME_SIZE];
    UNICODE_STRING Target;

    if (!lpszVolumeMountPoint || !lpszVolumeName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!BasepEndsInBackslash(lpszVolumeMountPoint))
        return FALSE;
    if (BasepIsDriveRoot(lpszVolumeMountPoint))
    {
        WCHAR Drive[] = { lpszVolumeMountPoint[0], L':', UNICODE_NULL };

        if (BasepVolumeNameOfDevice(Drive, TargetBuffer, RTL_NUMBER_OF(TargetBuffer)))
        {
            SetLastError(ERROR_DIR_NOT_EMPTY);
            return FALSE;
        }
    }
    RtlInitUnicodeString(&Target, lpszVolumeName);
    if (!MOUNTMGR_IS_DOS_VOLUME_NAME_WB(&Target))
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }
    BasepGetPathDevice(lpszVolumeName, Device);
    if (!BasepVolumeNameOfDevice(Device, TargetBuffer, RTL_NUMBER_OF(TargetBuffer)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Target.Length -= sizeof(WCHAR);
    Target.Buffer = TargetBuffer;
    RtlCopyMemory(TargetBuffer, lpszVolumeName, Target.Length);
    TargetBuffer[1] = L'?';
    if (BasepIsDriveRoot(lpszVolumeMountPoint))
        return BasepCreateDriveLetter(lpszVolumeMountPoint[0], &Target);
    return BasepCreateMountDirectory(lpszVolumeMountPoint, &Target);
}

BOOL
WINAPI
SetVolumeMountPointA(
    LPCSTR lpszVolumeMountPoint,
    LPCSTR lpszVolumeName)
{
    UNICODE_STRING MountPoint, VolumeName;
    BOOL Result;

    if (!Basep8BitStringToDynamicUnicodeString(&MountPoint, lpszVolumeMountPoint))
        return FALSE;
    if (!Basep8BitStringToDynamicUnicodeString(&VolumeName, lpszVolumeName))
    {
        RtlFreeUnicodeString(&MountPoint);
        return FALSE;
    }
    Result = SetVolumeMountPointW(MountPoint.Buffer, VolumeName.Buffer);
    RtlFreeUnicodeString(&VolumeName);
    RtlFreeUnicodeString(&MountPoint);
    return Result;
}

BOOL
WINAPI
DeleteVolumeMountPointW(
    LPCWSTR lpszVolumeMountPoint)
{
    WCHAR VolumeName[BASEP_VOLUME_NAME_SIZE];
    UNICODE_STRING Target;

    if (!lpszVolumeMountPoint)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!BasepEndsInBackslash(lpszVolumeMountPoint))
        return FALSE;
    if (BasepIsDriveRoot(lpszVolumeMountPoint))
        return BasepDeleteDriveLetter(lpszVolumeMountPoint[0]);

    if (!BasepVolumeNameOfDirectory(lpszVolumeMountPoint, VolumeName, RTL_NUMBER_OF(VolumeName)) ||
        !BasepDeleteMountDirectory(lpszVolumeMountPoint))
    {
        return FALSE;
    }
    VolumeName[1] = L'?';
    RtlInitUnicodeString(&Target, VolumeName);
    Target.Length -= sizeof(WCHAR);
    BasepTellMountManager(IOCTL_MOUNTMGR_VOLUME_MOUNT_POINT_DELETED, lpszVolumeMountPoint, &Target);
    return TRUE;
}

BOOL
WINAPI
DeleteVolumeMountPointA(
    LPCSTR lpszVolumeMountPoint)
{
    PWSTR MountPoint = FilenameA2W(lpszVolumeMountPoint);
    BOOL Result = MountPoint && DeleteVolumeMountPointW(MountPoint);

    RtlFreeHeap(RtlGetProcessHeap(), 0, MountPoint);
    return Result;
}

/* Gives the path below the root of the volume, with a backslash at its end */
static NTSTATUS
BasepQueryMountDirectoryName(
    _In_ HANDLE Directory,
    _Out_ PUNICODE_STRING Name)
{
    ULONG Size = sizeof(FILE_NAME_INFORMATION) + MAX_PATH * sizeof(WCHAR), Length;
    PFILE_NAME_INFORMATION Information;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    PWSTR Text;

    for (;;)
    {
        Information = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (!Information)
            return STATUS_NO_MEMORY;
        Status = NtQueryInformationFile(Directory, &Io, Information, Size, FileNameInformation);
        Length = Information->FileNameLength;
        if (Status != STATUS_BUFFER_OVERFLOW || Length > MAXUSHORT || Size >= sizeof(*Information) + Length)
            break;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Information);
        Size = sizeof(*Information) + Length;
    }

    if (NT_SUCCESS(Status))
    {
        Text = Information->FileName;
        Length /= sizeof(WCHAR);
        if (Length && Text[0] == L'\\')
        {
            Text++;
            Length--;
        }
        Status = STATUS_OBJECT_NAME_INVALID;
        if (Length && Length + 2 <= UNICODE_STRING_MAX_CHARS)
        {
            Name->Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, (Length + 2) * sizeof(WCHAR));
            Status = STATUS_NO_MEMORY;
            if (Name->Buffer)
            {
                RtlCopyMemory(Name->Buffer, Text, Length * sizeof(WCHAR));
                Name->Buffer[Length] = L'\\';
                Name->Buffer[Length + 1] = UNICODE_NULL;
                Name->Length = (USHORT)((Length + 1) * sizeof(WCHAR));
                Name->MaximumLength = Name->Length + sizeof(UNICODE_NULL);
                Status = STATUS_SUCCESS;
            }
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Information);
    return Status;
}

static NTSTATUS
BasepNameIndexedMountPoint(
    _In_ HANDLE Index,
    _In_ LONGLONG FileReference,
    _Out_ PUNICODE_STRING Name)
{
    OBJECT_ATTRIBUTES Attributes;
    WCHAR VolumeName[MAX_PATH];
    UNICODE_STRING Reference;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Directory;

    Reference.Buffer = (PWSTR)&FileReference;
    Reference.Length = Reference.MaximumLength = sizeof(FileReference);
    InitializeObjectAttributes(&Attributes, &Reference, 0, Index, NULL);
    Status = NtOpenFile(&Directory, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_ALL,
                        FILE_OPEN_BY_FILE_ID | FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = BasepIsVolumeMountPoint(Directory, VolumeName) ? BasepQueryMountDirectoryName(Directory, Name) :
                                                              STATUS_NOT_A_REPARSE_POINT;
    NtClose(Directory);
    return Status;
}

/* Makes the next mount point the current one, unless there is one that was not taken yet */
static BOOL
BasepAdvanceMountPoint(
    _Inout_ PFIND_MOUNT_POINT Find)
{
    REPARSE_INDEX_ENTRY Entry;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    while (!Find->Current.Buffer)
    {
        Status = NtQueryDirectoryFile(Find->Index, NULL, NULL, NULL, &Io, &Entry, sizeof(Entry), FileReparsePointInformation,
                                      TRUE, NULL, !Find->Started);
        Find->Started = TRUE;
        if (Status == STATUS_NO_MORE_FILES || Status == STATUS_NO_SUCH_FILE)
        {
            SetLastError(ERROR_NO_MORE_FILES);
            return FALSE;
        }
        if (NT_SUCCESS(Status) && Entry.Tag == IO_REPARSE_TAG_MOUNT_POINT)
        {
            /* An entry that cannot be read, or is no volume mount point, is passed over */
            Status = BasepNameIndexedMountPoint(Find->Index, Entry.FileReference, &Find->Current);
            if (!NT_SUCCESS(Status) && Status != STATUS_NO_MEMORY)
                Status = STATUS_SUCCESS;
        }
        if (!NT_SUCCESS(Status))
        {
            BaseSetLastNTError(Status);
            return FALSE;
        }
    }
    return TRUE;
}

static BOOL
BasepTakeMountPoint(
    _In_ HANDLE FindHandle,
    _Out_writes_opt_(Size) PWSTR Wide,
    _Out_writes_opt_(Size) PSTR Ansi,
    _In_ DWORD Size)
{
    PFIND_MOUNT_POINT Find = FindHandle;
    ANSI_STRING String;
    NTSTATUS Status;
    ULONG Needed;

    if (!Find || FindHandle == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!BasepAdvanceMountPoint(Find))
        return FALSE;

    Needed = Ansi ? RtlUnicodeStringToAnsiSize(&Find->Current) : Find->Current.MaximumLength / sizeof(WCHAR);
    if (Needed > Size)
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    if (Ansi)
    {
        String.Buffer = Ansi;
        String.Length = 0;
        String.MaximumLength = (USHORT)min(Size, MAXUSHORT);
        Status = RtlUnicodeStringToAnsiString(&String, &Find->Current, FALSE);
        if (!NT_SUCCESS(Status))
        {
            BaseSetLastNTError(Status);
            return FALSE;
        }
    }
    else
    {
        RtlCopyMemory(Wide, Find->Current.Buffer, Find->Current.MaximumLength);
    }
    RtlFreeUnicodeString(&Find->Current);
    ASSERT(!Find->Current.Buffer);
    return TRUE;
}

BOOL
WINAPI
FindVolumeMountPointClose(
    HANDLE hFindVolumeMountPoint)
{
    PFIND_MOUNT_POINT Find = hFindVolumeMountPoint;

    if (!Find || hFindVolumeMountPoint == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (Find->Index)
        NtClose(Find->Index);
    RtlFreeUnicodeString(&Find->Current);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Find);
    return TRUE;
}

static HANDLE
BasepFindFirstMountPoint(
    _In_opt_ PCWSTR Root,
    _Out_writes_opt_(Size) PWSTR Wide,
    _Out_writes_opt_(Size) PSTR Ansi,
    _In_ DWORD Size)
{
    static const WCHAR IndexName[] = L"$Extend\\$Reparse:$R:$INDEX_ALLOCATION";
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING NtRoot, Path;
    PFIND_MOUNT_POINT Find;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status = STATUS_NO_MEMORY;
    DWORD Error;

    if (!Root)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (!BasepEndsInBackslash(Root))
        return INVALID_HANDLE_VALUE;
    if (!RtlDosPathNameToNtPathName_U(Root, &NtRoot, NULL, NULL))
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }

    Find = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Find));
    Path.Length = 0;
    Path.MaximumLength = (USHORT)min(NtRoot.Length + sizeof(IndexName), MAXUSHORT - 1);
    Path.Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Path.MaximumLength);
    if (Find && Path.Buffer)
    {
        RtlCopyUnicodeString(&Path, &NtRoot);
        Status = RtlAppendUnicodeToString(&Path, IndexName);
        if (NT_SUCCESS(Status))
        {
            InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
            Status = NtOpenFile(&Find->Index, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &Io,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
        }
    }
    if (Path.Buffer)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Path.Buffer);
    RtlFreeUnicodeString(&NtRoot);
    if (!NT_SUCCESS(Status))
    {
        if (Find)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Find);
        BaseSetLastNTError(Status);
        return INVALID_HANDLE_VALUE;
    }

    if (BasepTakeMountPoint(Find, Wide, Ansi, Size))
        return Find;
    Error = GetLastError();
    FindVolumeMountPointClose(Find);
    SetLastError(Error);
    return INVALID_HANDLE_VALUE;
}

HANDLE
WINAPI
FindFirstVolumeMountPointW(
    LPCWSTR lpszRootPathName,
    LPWSTR lpszVolumeMountPoint,
    DWORD cchBufferLength)
{
    return BasepFindFirstMountPoint(lpszRootPathName, lpszVolumeMountPoint, NULL, cchBufferLength);
}

HANDLE
WINAPI
FindFirstVolumeMountPointA(
    LPCSTR lpszRootPathName,
    LPSTR lpszVolumeMountPoint,
    DWORD cchBufferLength)
{
    PWSTR Root = FilenameA2W(lpszRootPathName);
    HANDLE Find;

    if (!Root)
        return INVALID_HANDLE_VALUE;
    Find = BasepFindFirstMountPoint(Root, NULL, lpszVolumeMountPoint, cchBufferLength);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Root);
    return Find;
}

BOOL
WINAPI
FindNextVolumeMountPointW(
    HANDLE hFindVolumeMountPoint,
    LPWSTR lpszVolumeMountPoint,
    DWORD cchBufferLength)
{
    return BasepTakeMountPoint(hFindVolumeMountPoint, lpszVolumeMountPoint, NULL, cchBufferLength);
}

BOOL
WINAPI
FindNextVolumeMountPointA(
    HANDLE hFindVolumeMountPoint,
    LPSTR lpszVolumeMountPoint,
    DWORD cchBufferLength)
{
    return BasepTakeMountPoint(hFindVolumeMountPoint, NULL, lpszVolumeMountPoint, cchBufferLength);
}
