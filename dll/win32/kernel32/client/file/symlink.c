/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Symbolic links
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <ndk/cmfuncs.h>
#include "../../include/fileops.h"

#define NDEBUG
#include <debug.h>

static
BOOLEAN
BasepIsDeveloperModeEnabled(VOID)
{
    static const UNICODE_STRING PolicyKeyPath =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\Policies\\Microsoft\\Windows\\Appx");
    static const UNICODE_STRING UnlockKeyPath =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock");
    static const UNICODE_STRING ValueName =
        RTL_CONSTANT_STRING(L"AllowDevelopmentWithoutDevLicense");
    const UNICODE_STRING *Paths[2] = { &PolicyKeyPath, &UnlockKeyPath };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Paths); Index++)
    {
        OBJECT_ATTRIBUTES ObjectAttributes;
        HANDLE KeyHandle;
        UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
        PKEY_VALUE_PARTIAL_INFORMATION Info = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
        ULONG ResultLength;
        NTSTATUS Status;

        InitializeObjectAttributes(&ObjectAttributes,
                                   (PUNICODE_STRING)Paths[Index],
                                   OBJ_CASE_INSENSITIVE,
                                   NULL,
                                   NULL);
        Status = NtOpenKey(&KeyHandle, KEY_QUERY_VALUE, &ObjectAttributes);
        if (!NT_SUCCESS(Status))
            continue;

        Status = NtQueryValueKey(KeyHandle,
                                 (PUNICODE_STRING)&ValueName,
                                 KeyValuePartialInformation,
                                 Info,
                                 sizeof(Buffer),
                                 &ResultLength);
        NtClose(KeyHandle);
        if (NT_SUCCESS(Status) && Info->Type == REG_DWORD && Info->DataLength == sizeof(ULONG))
        {
            ULONG Value;
            RtlCopyMemory(&Value, Info->Data, sizeof(Value));
            if (Index == 0 && Value <= 1)
                return Value == 1;
            if (Index == 1)
                return Value == 1;
        }
    }

    return FALSE;
}

static NTSTATUS
BasepSetSymbolicLink(
    _In_ HANDLE Link,
    _In_ PCUNICODE_STRING Print,
    _In_ PCUNICODE_STRING Substitute,
    _In_ BOOL Relative)
{
    ULONG Size = FIELD_OFFSET(REPARSE_DATA_BUFFER, SymbolicLinkReparseBuffer.PathBuffer) + Print->Length + Substitute->Length;
    PREPARSE_DATA_BUFFER Data;
    NTSTATUS Status;
    PUCHAR Path;

    ASSERT(!(Print->Length % sizeof(WCHAR)));
    ASSERT(!(Substitute->Length % sizeof(WCHAR)));
    if (Size > MAXIMUM_REPARSE_DATA_BUFFER_SIZE)
        return STATUS_IO_REPARSE_DATA_INVALID;
    Data = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    if (!Data)
        return STATUS_NO_MEMORY;
    Data->ReparseTag = IO_REPARSE_TAG_SYMLINK;
    Data->ReparseDataLength = (USHORT)(Size - REPARSE_DATA_BUFFER_HEADER_SIZE);
    Data->SymbolicLinkReparseBuffer.PrintNameLength = Print->Length;
    Data->SymbolicLinkReparseBuffer.SubstituteNameOffset = Print->Length;
    Data->SymbolicLinkReparseBuffer.SubstituteNameLength = Substitute->Length;
    Data->SymbolicLinkReparseBuffer.Flags = Relative ? SYMLINK_FLAG_RELATIVE : 0;
    Path = (PUCHAR)Data->SymbolicLinkReparseBuffer.PathBuffer;
    RtlCopyMemory(Path, Print->Buffer, Print->Length);
    RtlCopyMemory(Path + Print->Length, Substitute->Buffer, Substitute->Length);
    Status = BasepWriteReparsePoint(Link, Data);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Data);
    return Status;
}

BOOLEAN
WINAPI
CreateSymbolicLinkW(
    LPCWSTR lpSymlinkFileName,
    LPCWSTR lpTargetFileName,
    DWORD dwFlags)
{
    BOOL Directory = !!(dwFlags & SYMBOLIC_LINK_FLAG_DIRECTORY), Relative;
    ULONG Privilege = SE_CREATE_SYMBOLIC_LINK_PRIVILEGE;
    UNICODE_STRING LinkName, Print, Substitute;
    PVOID PrivilegeState = NULL;
    OBJECT_ATTRIBUTES Attributes;
    RTL_PATH_TYPE Type;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Link;

    if (!lpSymlinkFileName || !lpTargetFileName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!BasepGetNtPath(lpSymlinkFileName, &LinkName, NULL))
        return FALSE;

    /* A target without a drive or server keeps its text, and is resolved from where the link is */
    Type = RtlDetermineDosPathNameType_U(lpTargetFileName);
    Relative = !*lpTargetFileName || Type == RtlPathTypeRelative || Type == RtlPathTypeRooted;
    Status = RtlInitUnicodeStringEx(&Print, lpTargetFileName);
    Substitute = Print;
    if (NT_SUCCESS(Status) && !Relative)
        Status = RtlDosPathNameToNtPathName_U_WithStatus(lpTargetFileName, &Substitute, NULL, NULL);
    if (!NT_SUCCESS(Status))
    {
        RtlFreeUnicodeString(&LinkName);
        BaseSetLastNTError(Status);
        return FALSE;
    }

    Status = RtlAcquirePrivilege(&Privilege, 1, 0, &PrivilegeState);
    if (!NT_SUCCESS(Status))
        PrivilegeState = NULL;
    if (!NT_SUCCESS(Status) && (dwFlags & SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) && BasepIsDeveloperModeEnabled())
        Status = STATUS_SUCCESS;
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&Attributes, &LinkName, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtCreateFile(&Link, FILE_WRITE_ATTRIBUTES | DELETE | SYNCHRONIZE, &Attributes, &Io, NULL,
                              FILE_ATTRIBUTE_NORMAL, FILE_SHARE_ALL, FILE_CREATE,
                              FILE_OPEN_REPARSE_POINT | FILE_OPEN_FOR_BACKUP_INTENT | FILE_SYNCHRONOUS_IO_NONALERT |
                              (Directory ? FILE_DIRECTORY_FILE : FILE_NON_DIRECTORY_FILE), NULL, 0);
        if (NT_SUCCESS(Status))
        {
            Status = BasepSetSymbolicLink(Link, &Print, &Substitute, Relative);
            if (!NT_SUCCESS(Status))
                BasepDeleteByHandle(Link);
            NtClose(Link);
        }
    }

    if (PrivilegeState)
        RtlReleasePrivilege(PrivilegeState);
    if (Substitute.Buffer != Print.Buffer)
        RtlFreeUnicodeString(&Substitute);
    RtlFreeUnicodeString(&LinkName);
    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}

BOOLEAN
WINAPI
CreateSymbolicLinkA(
    LPCSTR lpSymlinkFileName,
    LPCSTR lpTargetFileName,
    DWORD dwFlags)
{
    UNICODE_STRING Link, Target;
    BOOLEAN Result;

    if (!lpSymlinkFileName || !lpTargetFileName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!Basep8BitStringToDynamicUnicodeString(&Link, lpSymlinkFileName))
        return FALSE;
    Result = Basep8BitStringToDynamicUnicodeString(&Target, lpTargetFileName);
    if (Result)
    {
        Result = CreateSymbolicLinkW(Link.Buffer, Target.Buffer, dwFlags);
        RtlFreeUnicodeString(&Target);
    }
    RtlFreeUnicodeString(&Link);
    return Result;
}
