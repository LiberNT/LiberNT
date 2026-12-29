/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Offers the applications of a package under the command names it declares
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsvc.h"
#include <winioctl.h>
#include <shlobj.h>
#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>

/* The layout was read from the files that build 26100 creates */
#define ALIAS_REPARSE_TAG 0x8000001B
#define ALIAS_VERSION 3
/* Far more than a package needs; the service holds its lock while it walks what the user can add to */
#define MAX_ENTRIES 4096

typedef struct _ALIAS_DATA
{
    ULONG Tag;
    USHORT Length;
    USHORT Reserved;
    ULONG Version;
    WCHAR Text[(MAXIMUM_REPARSE_DATA_BUFFER_SIZE - 12) / sizeof(WCHAR)];
} ALIAS_DATA, *PALIAS_DATA;

C_ASSERT(FIELD_OFFSET(ALIAS_DATA, Text) == 12);
C_ASSERT(sizeof(ALIAS_DATA) == MAXIMUM_REPARSE_DATA_BUFFER_SIZE);

typedef struct _ALIAS_WORK
{
    PCWSTR Family;
    PAPPX_NAME_LIST Installed;
    WCHAR Folder[APPX_PATH_SIZE];
    WCHAR OwnFolder[APPX_PATH_SIZE];
    WCHAR Path[APPX_PATH_SIZE];
    ALIAS_DATA Found;
    ALIAS_DATA New;
} ALIAS_WORK, *PALIAS_WORK;

/* A file that the user holds an oplock on is given up, so that nobody can keep the service waiting */
static
LONG
OpenItem(
    _In_ PCWSTR Path,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Disposition,
    _Outptr_ HANDLE *Item)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Block;
    UNICODE_STRING Name;
    NTSTATUS Status;

    *Item = NULL;
    if (!RtlDosPathNameToNtPathName_U(Path, &Name, NULL, NULL))
        return ERROR_INVALID_NAME;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(Item, Access | SYNCHRONIZE, &Attributes, &Block, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, Disposition,
                          FILE_OPEN_REPARSE_POINT | FILE_COMPLETE_IF_OPLOCKED | FILE_NON_DIRECTORY_FILE |
                          FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    RtlFreeUnicodeString(&Name);
    if (Status == STATUS_OPLOCK_BREAK_IN_PROGRESS)
    {
        NtClose(*Item);
        Status = STATUS_SHARING_VIOLATION;
    }
    if (!NT_SUCCESS(Status))
        *Item = NULL;
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
}

static
LONG
DeleteItem(
    _In_ HANDLE Item)
{
    FILE_DISPOSITION_INFO_EX Now = { FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS };
    FILE_DISPOSITION_INFO Disposition = { TRUE };

    if (SetFileInformationByHandle(Item, FileDispositionInfoEx, &Now, sizeof(Now)))
        return ERROR_SUCCESS;
    /* Only NTFS frees the name while others have the file open */
    return SetFileInformationByHandle(Item, FileDispositionInfo, &Disposition, sizeof(Disposition)) ? ERROR_SUCCESS : GetLastError();
}

static
PCWSTR
ReadFamily(
    _In_ HANDLE Item,
    _Out_ PALIAS_DATA Data)
{
    DWORD Size;

    if (!DeviceIoControl(Item, FSCTL_GET_REPARSE_POINT, NULL, 0, Data, sizeof(*Data), &Size, NULL) ||
        Size < FIELD_OFFSET(ALIAS_DATA, Text) + sizeof(WCHAR) || Data->Tag != ALIAS_REPARSE_TAG || Data->Version != ALIAS_VERSION ||
        wcsnlen(Data->Text, (Size - FIELD_OFFSET(ALIAS_DATA, Text)) / sizeof(WCHAR)) ==
        (Size - FIELD_OFFSET(ALIAS_DATA, Text)) / sizeof(WCHAR))
    {
        return NULL;
    }
    return Data->Text;
}

static
LONG
BuildData(
    _Out_ PALIAS_DATA Data,
    _In_ PCWSTR Family,
    _In_ PCWSTR Folder,
    _In_ const APPX_APPLICATION *Application)
{
    PWSTR Text = Data->Text, Slash;
    size_t Left = ARRAYSIZE(Data->Text);

    if (FAILED(StringCchPrintfExW(Text, Left, &Text, &Left, 0, L"%s", Family)) || Left < 2)
        return ERROR_FILENAME_EXCED_RANGE;
    Text++, Left--;
    if (FAILED(StringCchPrintfExW(Text, Left, &Text, &Left, 0, L"%s!%s", Family, Application->Id)) || Left < 2)
        return ERROR_FILENAME_EXCED_RANGE;
    Text++, Left--;
    Slash = Text;
    if (FAILED(StringCchPrintfExW(Text, Left, &Text, &Left, 0, L"%s\\%s", Folder, Application->Executable)) || Left < 3)
        return ERROR_FILENAME_EXCED_RANGE;
    for (; (Slash = wcschr(Slash, L'/')); *Slash = L'\\')
        ;
    Text++;
    *Text++ = L'0';
    *Text++ = UNICODE_NULL;

    Data->Tag = ALIAS_REPARSE_TAG;
    Data->Reserved = 0;
    Data->Version = ALIAS_VERSION;
    Data->Length = (USHORT)((PBYTE)Text - (PBYTE)&Data->Version);
    return ERROR_SUCCESS;
}

static
LONG
SetAlias(
    _In_ HANDLE Item,
    _In_ const ALIAS_DATA *Data)
{
    DWORD Size;

    return DeviceIoControl(Item, FSCTL_SET_REPARSE_POINT, (PVOID)Data, FIELD_OFFSET(ALIAS_DATA, Version) + Data->Length,
                           NULL, 0, &Size, NULL) ? ERROR_SUCCESS : GetLastError();
}

static
BOOL
IsInstalled(
    _In_ const APPX_NAME_LIST *Installed,
    _In_ PCWSTR Family)
{
    WCHAR Other[APPX_FAMILY_NAME_SIZE];
    ULONG Index;

    for (Index = 0; Index < Installed->Count; Index++)
    {
        if (AppxNameFamily(Installed->Names[Index], Other) && !_wcsicmp(Other, Family))
            return TRUE;
    }
    return FALSE;
}

/* Measured on build 26100: a name stays with the installed package that took it first */
static
LONG
WriteAlias(
    _Inout_ PALIAS_WORK Work,
    _In_ PCWSTR Folder,
    _In_ PCWSTR Name)
{
    PCWSTR Owner;
    HANDLE Item;
    LONG Error;

    if (FAILED(StringCchPrintfW(Work->Path, ARRAYSIZE(Work->Path), L"%s\\%s", Folder, Name)))
        return ERROR_FILENAME_EXCED_RANGE;
    Error = OpenItem(Work->Path, FILE_READ_ATTRIBUTES, FILE_OPEN, &Item);
    if (Error == ERROR_SUCCESS)
    {
        Owner = ReadFamily(Item, &Work->Found);
        CloseHandle(Item);
        if (Owner && !_wcsicmp(Owner, Work->Family))
        {
            Error = OpenItem(Work->Path, FILE_WRITE_ATTRIBUTES, FILE_OPEN, &Item);
            if (Error == ERROR_SUCCESS)
            {
                Error = SetAlias(Item, &Work->New);
                CloseHandle(Item);
            }
            return Error;
        }
        if (Owner && IsInstalled(Work->Installed, Owner))
            return ERROR_SUCCESS;
        Error = OpenItem(Work->Path, DELETE, FILE_OPEN, &Item);
        if (Error == ERROR_SUCCESS)
        {
            Error = DeleteItem(Item);
            CloseHandle(Item);
        }
    }
    if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND)
        return Error;

    Error = OpenItem(Work->Path, FILE_WRITE_DATA | FILE_WRITE_ATTRIBUTES | DELETE, FILE_CREATE, &Item);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = SetAlias(Item, &Work->New);
    if (Error != ERROR_SUCCESS)
        DeleteItem(Item);
    CloseHandle(Item);
    return Error;
}

static
LONG
DeleteAlias(
    _Inout_ PALIAS_WORK Work,
    _In_ PCWSTR Folder,
    _In_ PCWSTR Name)
{
    PCWSTR Owner;
    HANDLE Item;
    LONG Error;

    if (FAILED(StringCchPrintfW(Work->Path, ARRAYSIZE(Work->Path), L"%s\\%s", Folder, Name)))
        return ERROR_FILENAME_EXCED_RANGE;
    Error = OpenItem(Work->Path, FILE_READ_ATTRIBUTES | DELETE, FILE_OPEN, &Item);
    if (Error != ERROR_SUCCESS)
        return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
    Owner = ReadFamily(Item, &Work->Found);
    if (Owner && !_wcsicmp(Owner, Work->Family))
        Error = DeleteItem(Item);
    CloseHandle(Item);
    return Error;
}

static
BOOL
IsDeclared(
    _In_opt_ const APPX_MANIFEST *Manifest,
    _In_ PCWSTR Name)
{
    const APPX_ALIAS *Alias;

    for (Alias = Manifest ? Manifest->Aliases : NULL; Alias; Alias = Alias->Next)
    {
        if (CompareStringOrdinal(Alias->Name, -1, Name, -1, TRUE) == CSTR_EQUAL)
            return TRUE;
    }
    return FALSE;
}

static
LONG
DeleteOthers(
    _Inout_ PALIAS_WORK Work,
    _In_opt_ const APPX_MANIFEST *Manifest)
{
    LONG Error, Result = ERROR_SUCCESS;
    WIN32_FIND_DATAW Data;
    ULONG Entries = 0;
    HANDLE Find;

    if (FAILED(StringCchPrintfW(Work->Path, ARRAYSIZE(Work->Path), L"%s\\*", Work->OwnFolder)))
        return ERROR_FILENAME_EXCED_RANGE;
    Find = FindFirstFileW(Work->Path, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND ? ERROR_SUCCESS : GetLastError();
    do
    {
        if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            IsDeclared(Manifest, Data.cFileName))
        {
            continue;
        }
        Error = DeleteAlias(Work, Work->Folder, Data.cFileName);
        if (Error == ERROR_SUCCESS)
            Error = DeleteAlias(Work, Work->OwnFolder, Data.cFileName);
        if (Error != ERROR_SUCCESS)
            Result = Error;
    } while (++Entries < MAX_ENTRIES && FindNextFileW(Find, &Data));
    if (Entries == MAX_ENTRIES)
        Result = ERROR_BUSY;
    else if (GetLastError() != ERROR_NO_MORE_FILES)
        Result = GetLastError();
    FindClose(Find);
    return Result;
}

static
LONG
MakeFolder(
    _In_ PCWSTR Path)
{
    return CreateDirectoryW(Path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS ? ERROR_SUCCESS : GetLastError();
}

static
LONG
WriteAliases(
    _Inout_ PALIAS_WORK Work,
    _In_ PCWSTR PackageFolder,
    _In_ const APPX_MANIFEST *Manifest)
{
    const APPX_ALIAS *Alias;
    LONG Error;

    if (!Manifest->Aliases)
        return ERROR_SUCCESS;
    Error = MakeFolder(Work->Folder);
    if (Error == ERROR_SUCCESS)
        Error = MakeFolder(Work->OwnFolder);
    for (Alias = Manifest->Aliases; Alias && Error == ERROR_SUCCESS; Alias = Alias->Next)
    {
        Error = BuildData(&Work->New, Work->Family, PackageFolder, &Manifest->Applications[Alias->Application]);
        /* The removal finds the aliases through this folder, so it comes first */
        if (Error == ERROR_SUCCESS)
            Error = WriteAlias(Work, Work->OwnFolder, Alias->Name);
        if (Error == ERROR_SUCCESS)
            Error = WriteAlias(Work, Work->Folder, Alias->Name);
    }
    return Error;
}

static
LONG
ChangeAliases(
    _In_ HANDLE Token,
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName,
    _In_opt_ PCWSTR PackageFolder,
    _In_opt_ const APPX_MANIFEST *Manifest)
{
    WCHAR Family[APPX_FAMILY_NAME_SIZE];
    PALIAS_WORK Work;
    LONG Error = ERROR_SUCCESS;
    PWSTR Base;
    HRESULT hr;

    assert(!Manifest == !PackageFolder);
    if (!AppxNameFamily(FullName, Family))
        return ERROR_INVALID_NAME;
    Work = HeapAlloc(GetProcessHeap(), 0, sizeof(*Work));
    if (!Work)
        return ERROR_NOT_ENOUGH_MEMORY;
    Work->Family = Family;
    Error = AppxIndexListUser(Sid, &Work->Installed);
    if (Error != ERROR_SUCCESS)
    {
        AppxIndexFree(Work);
        return Error;
    }
    if (!ImpersonateLoggedOnUser(Token))
    {
        Error = GetLastError();
        AppxIndexFree(Work->Installed);
        AppxIndexFree(Work);
        return Error;
    }
    hr = SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, Token, &Base);
    if (SUCCEEDED(hr))
    {
        hr = StringCchPrintfW(Work->Folder, ARRAYSIZE(Work->Folder), L"\\\\?\\%s\\Microsoft\\WindowsApps", Base);
        CoTaskMemFree(Base);
    }
    if (SUCCEEDED(hr))
        hr = StringCchPrintfW(Work->OwnFolder, ARRAYSIZE(Work->OwnFolder), L"%s\\%s", Work->Folder, Family);
    if (FAILED(hr))
        Error = HRESULT_CODE(hr);
    if (Error == ERROR_SUCCESS && Manifest)
        Error = WriteAliases(Work, PackageFolder, Manifest);
    if (Error == ERROR_SUCCESS)
    {
        Error = DeleteOthers(Work, Manifest);
        if (Error != ERROR_SUCCESS && Manifest)
        {
            DbgPrint("AppXSvc: old command names of %S were not removed completely (error %ld)\n", FullName, Error);
            Error = ERROR_SUCCESS;
        }
    }
    if (Error == ERROR_SUCCESS && (!Manifest || !Manifest->Aliases))
        RemoveDirectoryW(Work->OwnFolder);
    if (!RevertToSelf())
        TerminateProcess(GetCurrentProcess(), GetLastError());
    AppxIndexFree(Work->Installed);
    AppxIndexFree(Work);
    return Error;
}

LONG
AppxAliasesRegister(
    _In_ HANDLE Token,
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName,
    _In_ PCWSTR Folder,
    _In_ const APPX_MANIFEST *Manifest)
{
    return ChangeAliases(Token, Sid, FullName, Folder, Manifest);
}

LONG
AppxAliasesRemove(
    _In_ HANDLE Token,
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName)
{
    return ChangeAliases(Token, Sid, FullName, NULL, NULL);
}
