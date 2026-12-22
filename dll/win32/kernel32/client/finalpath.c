/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The final path of an open file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <mountmgr.h>

#define NDEBUG
#include <debug.h>

#define VOLUME_NAME_MASK (VOLUME_NAME_GUID | VOLUME_NAME_NT | VOLUME_NAME_NONE)

/* The caller frees the name with RtlFreeHeap */
static
NTSTATUS
BasepQueryFileName(
    _In_ HANDLE File,
    _In_ FILE_INFORMATION_CLASS Class,
    _Outptr_ PFILE_NAME_INFORMATION *Name)
{
    ULONG Size = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + MAX_PATH * sizeof(WCHAR);
    PFILE_NAME_INFORMATION Buffer;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    for (;;)
    {
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (!Buffer)
            return STATUS_NO_MEMORY;
        Status = NtQueryInformationFile(File, &Io, Buffer, Size, Class);
        if (NT_SUCCESS(Status))
            break;
        Size = Status == STATUS_BUFFER_OVERFLOW ? FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + Buffer->FileNameLength : 0;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        if (!Size || Size > UNICODE_STRING_MAX_BYTES)
            return Status;
    }
    ASSERT(Buffer->FileNameLength % sizeof(WCHAR) == 0);
    ASSERT(FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + Buffer->FileNameLength <= Size);
    *Name = Buffer;
    return STATUS_SUCCESS;
}

/* The caller frees the name with RtlFreeHeap */
static
NTSTATUS
BasepQueryObjectName(
    _In_ HANDLE Object,
    _Outptr_ POBJECT_NAME_INFORMATION *Name)
{
    ULONG Size = sizeof(OBJECT_NAME_INFORMATION) + MAX_PATH * sizeof(WCHAR), Needed;
    POBJECT_NAME_INFORMATION Buffer;
    NTSTATUS Status;

    for (;;)
    {
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (!Buffer)
            return STATUS_NO_MEMORY;
        Needed = 0;
        Status = NtQueryObject(Object, ObjectNameInformation, Buffer, Size, &Needed);
        if (NT_SUCCESS(Status))
            break;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        if (Needed <= Size)
            return Status;
        Size = Needed;
    }
    *Name = Buffer;
    return STATUS_SUCCESS;
}

static
BOOL
BasepIsPipeOrMailslot(
    _In_ HANDLE File)
{
    FILE_FS_DEVICE_INFORMATION Device;
    IO_STATUS_BLOCK Io;

    return NT_SUCCESS(NtQueryVolumeInformationFile(File, &Io, &Device, sizeof(Device), FileFsDeviceInformation)) &&
           (Device.DeviceType == FILE_DEVICE_NAMED_PIPE || Device.DeviceType == FILE_DEVICE_MAILSLOT);
}

/* A server that has no normalized names may have given the file another one since it was opened */
static
NTSTATUS
BasepCheckOpenedName(
    _In_ HANDLE File)
{
    POBJECT_NAME_INFORMATION Object;
    OBJECT_ATTRIBUTES Attributes;
    FILE_BASIC_INFORMATION Basic;
    NTSTATUS Status;

    Status = BasepQueryObjectName(File, &Object);
    if (!NT_SUCCESS(Status))
        return Status;
    InitializeObjectAttributes(&Attributes, &Object->Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtQueryAttributesFile(&Attributes, &Basic);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Object);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND || Status == STATUS_OBJECT_PATH_NOT_FOUND)
        return Status;
    return STATUS_SUCCESS;
}

static
NTSTATUS
BasepQueryNormalizedName(
    _In_ HANDLE File,
    _Inout_ PFILE_NAME_INFORMATION *Name)
{
    PFILE_NAME_INFORMATION Normalized;
    NTSTATUS Status;

    if (BasepIsPipeOrMailslot(File))
        return STATUS_INVALID_DEVICE_REQUEST;
    Status = BasepQueryFileName(File, FileNormalizedNameInformation, &Normalized);
    switch (Status)
    {
        case STATUS_SUCCESS:
            RtlFreeHeap(RtlGetProcessHeap(), 0, *Name);
            *Name = Normalized;
            return STATUS_SUCCESS;

        case STATUS_INVALID_DEVICE_REQUEST:
        case STATUS_INVALID_INFO_CLASS:
        case STATUS_INVALID_PARAMETER:
        case STATUS_NOT_IMPLEMENTED:
            /* FIXME: a file system without normalized names gives the name the file was opened by */
            return STATUS_SUCCESS;

        case STATUS_NOT_SUPPORTED:
            return BasepCheckOpenedName(File);
    }
    return Status;
}

/* The path at which the mount manager has the device, a drive letter before a directory, as \\?\path */
static
BOOL
BasepDosPathOfDevice(
    _In_ PCUNICODE_STRING Device,
    _Out_writes_z_(Size) PWSTR Path,
    _In_ ULONG Size)
{
    struct
    {
        MOUNTMGR_TARGET_NAME Name;
        WCHAR Text[BASEP_DEVICE_NAME_SIZE];
    } Target;
    PMOUNTMGR_VOLUME_PATHS Paths;
    NTSTATUS Status;

    if (Device->Length > sizeof(Target.Text))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    Target.Name.DeviceNameLength = Device->Length;
    RtlCopyMemory(Target.Name.DeviceName, Device->Buffer, Device->Length);
    Paths = BasepQueryMountManager(IOCTL_MOUNTMGR_QUERY_DOS_VOLUME_PATH, &Target,
                                   FIELD_OFFSET(MOUNTMGR_TARGET_NAME, DeviceName) + Device->Length);
    if (!Paths)
        return FALSE;

    /* A volume that is mounted nowhere has its volume name here */
    if (!Paths->MultiSz[0] || Paths->MultiSz[0] == L'\\')
        Status = STATUS_OBJECT_PATH_NOT_FOUND;
    else
        Status = RtlStringCchPrintfW(Path, Size, L"\\\\?\\%ls", Paths->MultiSz);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Paths);
    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}

static
BOOL
BasepIsNetworkDevice(
    _In_ PCUNICODE_STRING Device)
{
    static const UNICODE_STRING Mup = RTL_CONSTANT_STRING(L"\\Device\\Mup");
    static const UNICODE_STRING Redirector = RTL_CONSTANT_STRING(L"\\Device\\LanmanRedirector");

    return RtlEqualUnicodeString(Device, &Mup, TRUE) || RtlEqualUnicodeString(Device, &Redirector, TRUE);
}

/* What stands before the name on the volume, without a backslash at its end */
static
BOOL
BasepFinalPathPrefix(
    _In_ PCUNICODE_STRING Device,
    _In_ DWORD Form,
    _Out_writes_z_(Size) PWSTR Prefix,
    _In_ ULONG Size)
{
    if (BasepIsNetworkDevice(Device))
    {
        if (Form == VOLUME_NAME_DOS)
            return NT_SUCCESS(RtlStringCchCopyW(Prefix, Size, L"\\\\?\\UNC"));
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }

    if (Form == VOLUME_NAME_DOS)
    {
        if (!BasepDosPathOfDevice(Device, Prefix, Size))
            return FALSE;
    }
    else
    {
        ASSERT(Form == VOLUME_NAME_GUID);
        ASSERT(Size >= BASEP_VOLUME_NAME_SIZE);
        if (!BasepVolumeNameOfTarget(Device, Prefix, Size))
        {
            SetLastError(ERROR_PATH_NOT_FOUND);
            return FALSE;
        }
        Prefix[BASEP_VOLUME_NAME_SIZE - 2] = UNICODE_NULL;
    }
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

DWORD
WINAPI
GetFinalPathNameByHandleW(
    HANDLE hFile,
    LPWSTR lpszFilePath,
    DWORD cchFilePath,
    DWORD dwFlags)
{
    DWORD Form = dwFlags & VOLUME_NAME_MASK, Result = 0;
    WCHAR PrefixBuffer[MAX_PATH + 4];
    POBJECT_NAME_INFORMATION Object = NULL;
    PFILE_NAME_INFORMATION Name;
    UNICODE_STRING Prefix = { 0 }, Opened, Tail;
    ULONG NameLength, PrefixLength;
    NTSTATUS Status;

    if (Form & (Form - 1))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    Status = BasepQueryFileName(hFile, FileNameInformation, &Name);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return 0;
    }
    if (!Name->FileNameLength || Name->FileName[0] != L'\\')
    {
        SetLastError(ERROR_BAD_PATHNAME);
        goto Exit;
    }

    if (Form != VOLUME_NAME_NONE)
    {
        /* The object has the name of the device and then the one the file was opened by */
        Status = BasepQueryObjectName(hFile, &Object);
        if (!NT_SUCCESS(Status))
        {
            BaseSetLastNTError(Status);
            goto Exit;
        }
        Prefix = Object->Name;
        Opened.Buffer = Name->FileName;
        Opened.Length = Opened.MaximumLength = (USHORT)Name->FileNameLength;
        Tail.Length = Tail.MaximumLength = min(Opened.Length, Prefix.Length);
        Prefix.Length -= Tail.Length;
        Tail.Buffer = Prefix.Buffer + Prefix.Length / sizeof(WCHAR);
        if (!RtlEqualUnicodeString(&Opened, &Tail, TRUE))
        {
            SetLastError(ERROR_INVALID_HANDLE);
            goto Exit;
        }
    }

    if (!(dwFlags & FILE_NAME_OPENED))
    {
        Status = BasepQueryNormalizedName(hFile, &Name);
        if (!NT_SUCCESS(Status))
        {
            BaseSetLastNTError(Status);
            goto Exit;
        }
    }

    if (Form == VOLUME_NAME_DOS || Form == VOLUME_NAME_GUID)
    {
        if (!BasepFinalPathPrefix(&Prefix, Form, PrefixBuffer, RTL_NUMBER_OF(PrefixBuffer)))
            goto Exit;
        RtlInitUnicodeString(&Prefix, PrefixBuffer);
    }

    PrefixLength = Prefix.Length / sizeof(WCHAR);
    NameLength = Name->FileNameLength / sizeof(WCHAR);
    Result = PrefixLength + NameLength;
    if (cchFilePath <= Result)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        Result++;
    }
    else
    {
        RtlCopyMemory(lpszFilePath, Prefix.Buffer, Prefix.Length);
        RtlCopyMemory(lpszFilePath + PrefixLength, Name->FileName, Name->FileNameLength);
        lpszFilePath[Result] = UNICODE_NULL;
    }

Exit:
    RtlFreeHeap(RtlGetProcessHeap(), 0, Object);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Result;
}

DWORD
WINAPI
GetFinalPathNameByHandleA(
    HANDLE hFile,
    LPSTR lpszFilePath,
    DWORD cchFilePath,
    DWORD dwFlags)
{
    DWORD LastError = GetLastError();
    ULONG Length, Size = 0;
    PWSTR Path;

    Length = GetFinalPathNameByHandleW(hFile, NULL, 0, dwFlags);
    if (!Length)
        return 0;
    Path = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!Path)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }

    /* The first call only asked for the size, so its error is not the one of this function */
    SetLastError(LastError);
    if (GetFinalPathNameByHandleW(hFile, Path, Length, dwFlags) == Length - 1)
    {
        Size = WideCharToMultiByte(CP_ACP, 0, Path, Length, NULL, 0, NULL, NULL);
        ASSERT(Size != 0);
        if (cchFilePath >= Size)
            WideCharToMultiByte(CP_ACP, 0, Path, Length, lpszFilePath, cchFilePath, NULL, NULL);
        Size--;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Path);
    return Size;
}
