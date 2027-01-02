/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether a new process belongs to the package of the one that starts it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <appmodel.h>
#include <appxindex.h>
#include "include/process.h"

#define PACKAGE_KEEP_TREE 0x20ULL

static
BOOL
KeepsTree(
    _In_ HANDLE Token)
{
    struct
    {
        /* TOKEN_SECURITY_ATTRIBUTES_INFORMATION and what it points at, from phnt ntseapi.h (System Informer) */
        USHORT Version;
        USHORT Reserved;
        ULONG AttributeCount;
        struct
        {
            UNICODE_STRING Name;
            USHORT ValueType;
            USHORT Reserved;
            ULONG Flags;
            ULONG ValueCount;
            PULONGLONG Values;
        } *Attributes;
        ULONGLONG Room[16];
    } Answer;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"WIN://PKG");
    ULONG Size;

    return NT_SUCCESS(NtQuerySecurityAttributesToken(Token, &Name, 1, &Answer, sizeof(Answer), &Size)) &&
           Answer.Attributes->ValueType == CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64 &&
           Answer.Attributes->ValueCount == 1 && (*Answer.Attributes->Values & PACKAGE_KEEP_TREE);
}

static
BOOL
IsInFolder(
    _In_ PCWSTR Path,
    _In_ PCWSTR Folder)
{
    SIZE_T Length = wcslen(Folder);

    if (Length && Folder[Length - 1] == L'\\')
        Length--;
    return !_wcsnicmp(Path, Folder, Length) && Path[Length] == L'\\';
}

static
BOOL
GetRealPath(
    _In_ PCWSTR Path,
    _Out_writes_(UNICODE_STRING_MAX_CHARS) PWSTR RealPath)
{
    HANDLE File;
    DWORD Length;

    File = CreateFileW(Path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Length = GetFinalPathNameByHandleW(File, RealPath, UNICODE_STRING_MAX_CHARS, VOLUME_NAME_DOS);
    CloseHandle(File);
    return Length && Length < UNICODE_STRING_MAX_CHARS;
}

static
BOOL
IsProgramOfPackage(
    _In_ PCWSTR ImagePath,
    _In_ PCWSTR FullName)
{
    UINT32 Length = UNICODE_STRING_MAX_CHARS;
    PWSTR Folder, RealImage, RealFolder;
    BOOL Result = FALSE;

    Folder = RtlAllocateHeap(RtlGetProcessHeap(), 0, 3 * UNICODE_STRING_MAX_CHARS * sizeof(WCHAR));
    if (!Folder)
        return FALSE;
    RealImage = Folder + UNICODE_STRING_MAX_CHARS;
    RealFolder = RealImage + UNICODE_STRING_MAX_CHARS;

    if (GetPackagePathByFullName(FullName, &Length, Folder) == ERROR_SUCCESS)
    {
        Result = IsInFolder(ImagePath, Folder) ||
                 (GetRealPath(ImagePath, RealImage) && GetRealPath(Folder, RealFolder) && IsInFolder(RealImage, RealFolder));
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Folder);
    return Result;
}

/* TODO: a thread that impersonates another user looks for the package among those of that user, and leaves it */
ULONG
BasepGetDesktopAppPolicy(
    _In_opt_ HANDLE Token,
    _In_ HANDLE ParentProcess,
    _In_ PCWSTR ImagePath,
    _In_ ULONG Policy)
{
    WCHAR FullName[APPX_FULL_NAME_SIZE];
    UINT32 Length = ARRAYSIZE(FullName);
    HANDLE Opened = NULL;

    if (Policy & (PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_DISABLE_PROCESS_TREE | PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_OVERRIDE))
        return Policy;

    if (!Token)
    {
        if (!NT_SUCCESS(NtOpenProcessToken(ParentProcess, TOKEN_QUERY, &Opened)))
            return Policy;
        Token = Opened;
    }

    if (GetPackageFullNameFromToken(Token, &Length, FullName) == ERROR_SUCCESS &&
        ((!Policy && KeepsTree(Token)) || IsProgramOfPackage(ImagePath, FullName)))
    {
        Policy |= PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_OVERRIDE;
    }

    if (Opened)
        NtClose(Opened);
    return Policy;
}
