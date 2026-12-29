/*
 * PROJECT:     LiberNT AppX Deployment Service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Writes the package index
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsvc.h"
#include <sddl.h>

/* Only the service writes. A user reads the package list and their own registrations, an administrator reads all. */
#define PACKAGES_SDDL L"O:SYG:SYD:P(A;CI;KA;;;SY)(A;CI;KR;;;BA)(A;CI;KR;;;WD)(A;CI;KR;;;AC)"
#define USERS_SDDL L"O:SYG:SYD:P(A;CI;KA;;;SY)(A;CI;KR;;;BA)"

static
LONG
CreateSecuredKey(
    _In_ PCWSTR Path,
    _In_ PCWSTR Sddl)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };
    LONG Error;
    HKEY Key;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, &Attributes.lpSecurityDescriptor, NULL))
        return GetLastError();
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, REG_OPTION_NON_VOLATILE,
                            KEY_READ | WRITE_DAC | WRITE_OWNER | KEY_WOW64_64KEY, &Attributes, &Key, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetKeySecurity(Key, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                  Attributes.lpSecurityDescriptor);
        RegCloseKey(Key);
    }
    LocalFree(Attributes.lpSecurityDescriptor);
    return Error;
}

LONG
AppxIndexCreate(VOID)
{
    LONG Error;

    Error = CreateSecuredKey(APPX_INDEX_ROOT, PACKAGES_SDDL);
    if (Error == ERROR_SUCCESS)
        Error = CreateSecuredKey(APPX_INDEX_PACKAGES, PACKAGES_SDDL);
    if (Error == ERROR_SUCCESS)
        Error = CreateSecuredKey(APPX_INDEX_USERS, USERS_SDDL);
    return Error;
}

static
LONG
SetString(
    _In_ HKEY Key,
    _In_ PCWSTR Name,
    _In_ PCWSTR Text)
{
    return RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Text, (DWORD)((wcslen(Text) + 1) * sizeof(WCHAR)));
}

/* Everything written before the state reaches the disk before it, so an entry that reads as ready is complete */
static
LONG
SetState(
    _In_ HKEY Key,
    _In_ DWORD State)
{
    LONG Error;

    if (State == APPX_STATE_READY)
    {
        Error = RegFlushKey(Key);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    Error = RegSetValueExW(Key, APPX_VALUE_STATE, 0, REG_DWORD, (const BYTE *)&State, sizeof(State));
    return Error == ERROR_SUCCESS ? RegFlushKey(Key) : Error;
}

static
LONG
OpenEntry(
    _In_ PCWSTR Root,
    _In_opt_ PCWSTR Sid,
    _In_ PCWSTR FullName,
    _In_ BOOL Create,
    _Out_ PHKEY Key)
{
    WCHAR Path[ARRAYSIZE(APPX_INDEX_PACKAGES) + 2 * APPX_INDEX_NAME_SIZE];

    *Key = NULL;
    assert(*FullName && !wcschr(FullName, L'\\'));
    assert(!Sid || (*Sid && !wcschr(Sid, L'\\')));
    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s%s%s", Root, Sid ? Sid : L"", Sid ? L"\\" : L"", FullName)))
        return ERROR_INVALID_PARAMETER;
    if (Create)
    {
        return RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, REG_OPTION_NON_VOLATILE,
                               KEY_READ | KEY_WRITE | KEY_WOW64_64KEY, NULL, Key, NULL);
    }
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ | KEY_WRITE | KEY_WOW64_64KEY, Key);
}

static
LONG
DeleteKeys(
    _In_ HKEY Parent,
    _In_ PCWSTR Name)
{
    WCHAR Path[4 * APPX_INDEX_NAME_SIZE], Child[APPX_INDEX_NAME_SIZE];
    SIZE_T Root = wcslen(Name), Length;
    DWORD Size;
    LONG Error;
    HKEY Key;

    if (FAILED(StringCchCopyW(Path, ARRAYSIZE(Path), Name)))
        return ERROR_INVALID_PARAMETER;
    for (;;)
    {
        Error = RegOpenKeyExW(Parent, Path, 0, KEY_READ | KEY_WOW64_64KEY, &Key);
        if (Error != ERROR_SUCCESS)
            return Error;
        Size = ARRAYSIZE(Child);
        Error = RegEnumKeyExW(Key, 0, Child, &Size, NULL, NULL, NULL, NULL);
        RegCloseKey(Key);
        if (Error == ERROR_SUCCESS)
        {
            if (FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\")) || FAILED(StringCchCatW(Path, ARRAYSIZE(Path), Child)))
                return ERROR_FILENAME_EXCED_RANGE;
            continue;
        }
        if (Error != ERROR_NO_MORE_ITEMS)
            return Error;
        Error = RegDeleteKeyExW(Parent, Path, KEY_WOW64_64KEY, 0);
        if (Error != ERROR_SUCCESS)
            return Error;
        Length = wcslen(Path);
        assert(Length >= Root);
        if (Length == Root)
            return ERROR_SUCCESS;
        *wcsrchr(Path, L'\\') = UNICODE_NULL;
    }
}

/* The entry stops being ready before its files and its values go away */
static
LONG
DeleteEntry(
    _In_ PCWSTR Root,
    _In_opt_ PCWSTR Sid,
    _In_ PCWSTR FullName)
{
    WCHAR Parent[ARRAYSIZE(APPX_INDEX_PACKAGES) + APPX_INDEX_NAME_SIZE];
    const DWORD State = AppxIndexReadState(Root, Sid, FullName);
    BYTE Hash[APPX_BLOCK_MAP_HASH_SIZE];
    LONG Error;
    HKEY Key;

    Error = OpenEntry(Root, Sid, FullName, FALSE, &Key);
    if (Error == ERROR_FILE_NOT_FOUND)
        return ERROR_SUCCESS;
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = SetState(Key, State == APPX_STATE_READY || State == APPX_STATE_REMOVING ? APPX_STATE_REMOVING : APPX_STATE_PENDING);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS)
        return Error;

    /* The entry stays while its folder does, so that recovery tries again */
    if (!Sid && AppxIndexReadBlockMapHash(FullName, Hash) != ERROR_FILE_NOT_FOUND)
    {
        Error = AppxStageRemove(FullName);
        if (Error != ERROR_SUCCESS)
            return Error;
    }

    if (FAILED(StringCchPrintfW(Parent, ARRAYSIZE(Parent), L"%s%s%s", Root, Sid ? L"\\" : L"", Sid ? Sid : L"")))
        return ERROR_INVALID_PARAMETER;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Parent, 0, KEY_READ | KEY_WRITE | KEY_WOW64_64KEY, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = DeleteKeys(Key, FullName);
    if (Error == ERROR_SUCCESS)
        Error = RegFlushKey(Key);
    RegCloseKey(Key);
    return Error;
}

static
LONG
WriteApplications(
    _In_ HKEY Package,
    _In_ const APPX_MANIFEST *Manifest)
{
    WCHAR Path[ARRAYSIZE(APPX_KEY_APPLICATIONS) + APPX_APPLICATION_ID_SIZE];
    LONG Error = ERROR_SUCCESS;
    ULONG Index;
    HKEY Key;

    for (Index = 0; Index < Manifest->ApplicationCount && Error == ERROR_SUCCESS; Index++)
    {
        const APPX_APPLICATION *Application = &Manifest->Applications[Index];

        assert(*Application->Id && !wcschr(Application->Id, L'\\'));
        if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), APPX_KEY_APPLICATIONS L"\\%s", Application->Id)))
            return ERROR_INVALID_PARAMETER;
        Error = RegCreateKeyExW(Package, Path, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_READ | KEY_WRITE | KEY_WOW64_64KEY,
                                NULL, &Key, NULL);
        if (Error != ERROR_SUCCESS)
            break;
        Error = SetString(Key, APPX_VALUE_EXECUTABLE, Application->Executable);
        if (Error == ERROR_SUCCESS)
            Error = SetString(Key, APPX_VALUE_ENTRY_POINT, Application->EntryPoint);
        RegCloseKey(Key);
    }
    return Error;
}

/* A file that is open keeps the folder of a removed package in its place. The same package can use it again. */
static
BOOL
RestoreEntry(
    _In_ const APPX_INDEX_ENTRY *Entry)
{
    BYTE Hash[APPX_BLOCK_MAP_HASH_SIZE];
    LONG Error;
    HKEY Key;

    if (!Entry->BlockMapHash || AppxIndexReadState(APPX_INDEX_PACKAGES, NULL, Entry->FullName) != APPX_STATE_REMOVING ||
        AppxIndexReadBlockMapHash(Entry->FullName, Hash) != ERROR_SUCCESS || memcmp(Hash, Entry->BlockMapHash, sizeof(Hash)) ||
        !AppxStageExists(Entry->FullName) || OpenEntry(APPX_INDEX_PACKAGES, NULL, Entry->FullName, FALSE, &Key) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    Error = SetState(Key, APPX_STATE_READY);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS;
}

LONG
AppxIndexStage(
    _In_ const APPX_INDEX_ENTRY *Entry)
{
    const APPX_MANIFEST *Manifest = Entry->Manifest;
    LONG Error;
    HKEY Key;

    assert(AppxIndexReadState(APPX_INDEX_PACKAGES, NULL, Entry->FullName) != APPX_STATE_READY);
    /* Nothing is inherited from an entry that recovery could not remove. Its hash would say that the service owns the
       folder of an unpacked package. */
    Error = DeleteEntry(APPX_INDEX_PACKAGES, NULL, Entry->FullName);
    if (Error != ERROR_SUCCESS)
        return RestoreEntry(Entry) ? ERROR_SUCCESS : Error;
    Error = OpenEntry(APPX_INDEX_PACKAGES, NULL, Entry->FullName, TRUE, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = SetState(Key, APPX_STATE_PENDING);
    if (Error == ERROR_SUCCESS)
        Error = SetString(Key, APPX_VALUE_PATH, Entry->Path);
    if (Error == ERROR_SUCCESS)
        Error = SetString(Key, APPX_VALUE_PUBLISHER, Manifest->Publisher);
    if (Error == ERROR_SUCCESS)
        Error = SetString(Key, APPX_VALUE_DISPLAY_NAME, Manifest->DisplayName);
    if (Error == ERROR_SUCCESS)
        Error = SetString(Key, APPX_VALUE_PUBLISHER_DISPLAY_NAME, Manifest->PublisherDisplayName);
    if (Error == ERROR_SUCCESS)
        Error = SetString(Key, APPX_VALUE_DESCRIPTION, Manifest->Description);
    if (Error == ERROR_SUCCESS)
        Error = SetString(Key, APPX_VALUE_LOGO, Manifest->Logo);
    if (Error == ERROR_SUCCESS)
        Error = RegSetValueExW(Key, APPX_VALUE_MANIFEST_HASH, 0, REG_BINARY, Entry->ManifestHash, sizeof(Entry->ManifestHash));
    if (Error == ERROR_SUCCESS)
        Error = WriteApplications(Key, Manifest);
    if (Error == ERROR_SUCCESS && Entry->BlockMapHash)
    {
        /* The entry has to be on the disk before the folder, for recovery to know that the folder is to be deleted */
        Error = RegSetValueExW(Key, APPX_VALUE_BLOCK_MAP_HASH, 0, REG_BINARY, Entry->BlockMapHash, APPX_BLOCK_MAP_HASH_SIZE);
        if (Error == ERROR_SUCCESS)
            Error = RegFlushKey(Key);
        if (Error == ERROR_SUCCESS)
            Error = AppxStageCommit(Entry->StagedFolder, Entry->FullName);
    }
    if (Error == ERROR_SUCCESS)
        Error = SetState(Key, APPX_STATE_READY);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS)
        DeleteEntry(APPX_INDEX_PACKAGES, NULL, Entry->FullName);
    return Error;
}

static
LONG
SecureUserKey(
    _In_ PCWSTR Sid)
{
    WCHAR Path[ARRAYSIZE(APPX_INDEX_USERS) + APPX_INDEX_NAME_SIZE], Sddl[ARRAYSIZE(USERS_SDDL) + APPX_INDEX_NAME_SIZE + 16];

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), APPX_INDEX_USERS L"\\%s", Sid)) ||
        FAILED(StringCchPrintfW(Sddl, ARRAYSIZE(Sddl), USERS_SDDL L"(A;CI;KR;;;%s)", Sid)))
    {
        return ERROR_INVALID_PARAMETER;
    }
    return CreateSecuredKey(Path, Sddl);
}

LONG
AppxIndexRegister(
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName,
    _In_ ULONGLONG InstallTime)
{
    LONG Error;
    HKEY Key;

    assert(AppxIndexReadState(APPX_INDEX_PACKAGES, NULL, FullName) == APPX_STATE_READY);
    Error = SecureUserKey(Sid);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = OpenEntry(APPX_INDEX_USERS, Sid, FullName, TRUE, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, APPX_VALUE_INSTALL_TIME, 0, REG_QWORD, (const BYTE *)&InstallTime, sizeof(InstallTime));
    if (Error == ERROR_SUCCESS)
        Error = SetState(Key, APPX_STATE_READY);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS)
        DeleteEntry(APPX_INDEX_USERS, Sid, FullName);
    return Error;
}

/* Files are deleted when no user is found, so an entry that cannot be read is an error */
static
LONG
HasAnyUser(
    _In_ PCWSTR FullName,
    _Out_ PBOOL Found)
{
    DWORD State, Type, Size;
    PAPPX_NAME_LIST Users;
    ULONG Index;
    LONG Error;
    HKEY Key;

    *Found = FALSE;
    Error = AppxIndexListKeys(APPX_INDEX_USERS, &Users);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (Index = 0; Index < Users->Count && !*Found && Error == ERROR_SUCCESS; Index++)
    {
        Error = OpenEntry(APPX_INDEX_USERS, Users->Names[Index], FullName, FALSE, &Key);
        if (Error == ERROR_SUCCESS)
        {
            Size = sizeof(State);
            Error = RegQueryValueExW(Key, APPX_VALUE_STATE, NULL, &Type, (PBYTE)&State, &Size);
            RegCloseKey(Key);
            *Found = Error == ERROR_SUCCESS && Type == REG_DWORD && State == APPX_STATE_READY;
        }
        if (Error == ERROR_FILE_NOT_FOUND)
            Error = ERROR_SUCCESS;
    }
    AppxIndexFree(Users);
    return Error;
}

/* The user loses the package first; the package itself goes with its last user */
LONG
AppxIndexUnregister(
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName)
{
    BOOL Found;
    LONG Error;

    Error = DeleteEntry(APPX_INDEX_USERS, Sid, FullName);
    if (Error == ERROR_SUCCESS)
        Error = HasAnyUser(FullName, &Found);
    if (Error == ERROR_SUCCESS && !Found)
        Error = DeleteEntry(APPX_INDEX_PACKAGES, NULL, FullName);
    return Error;
}

/* The new version is registered before the old one goes, so stopping anywhere leaves the user one working version */
LONG
AppxIndexUpdate(
    _In_ PCWSTR Sid,
    _In_ const APPX_INDEX_ENTRY *Entry,
    _In_opt_ PCWSTR OldFullName,
    _In_ ULONGLONG InstallTime)
{
    /* Another user can have the same package already */
    const BOOL Shared = Entry->BlockMapHash && AppxIndexReadState(APPX_INDEX_PACKAGES, NULL, Entry->FullName) == APPX_STATE_READY;
    LONG Error;

    assert(!OldFullName || (AppxNameSameSlot(OldFullName, Entry->FullName) &&
                            AppxNameVersion(OldFullName) <= AppxNameVersion(Entry->FullName)));
    Error = Shared ? ERROR_SUCCESS : AppxIndexStage(Entry);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = AppxIndexRegister(Sid, Entry->FullName, InstallTime);
    if (Error != ERROR_SUCCESS)
    {
        if (!Shared)
            DeleteEntry(APPX_INDEX_PACKAGES, NULL, Entry->FullName);
        return Error;
    }
    /* The update is committed here: readers prefer the new version and recovery removes an old one that stays */
    if (OldFullName)
        AppxIndexUnregister(Sid, OldFullName);
    return ERROR_SUCCESS;
}

static
LONG
RecoverUser(
    _In_ PCWSTR Sid)
{
    WCHAR Path[ARRAYSIZE(APPX_INDEX_USERS) + APPX_INDEX_NAME_SIZE];
    PAPPX_NAME_LIST Entries, Valid;
    ULONG Index, Other;
    LONG Error, Result = ERROR_SUCCESS;

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), APPX_INDEX_USERS L"\\%s", Sid)))
        return ERROR_INVALID_PARAMETER;
    Error = AppxIndexListKeys(Path, &Entries);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = AppxIndexListUser(Sid, &Valid);
    if (Error != ERROR_SUCCESS)
    {
        AppxIndexFree(Entries);
        return Error;
    }
    for (Index = 0; Index < Entries->Count; Index++)
    {
        for (Other = 0; Other < Valid->Count && wcscmp(Entries->Names[Index], Valid->Names[Other]); Other++)
            ;
        if (Other < Valid->Count)
            continue;
        Error = DeleteEntry(APPX_INDEX_USERS, Sid, Entries->Names[Index]);
        if (Error != ERROR_SUCCESS)
            Result = Error;
    }
    AppxIndexFree(Valid);
    AppxIndexFree(Entries);
    return Result;
}

/* Removes what an interrupted deployment left. An entry that cannot be removed stays invisible to readers, and one
   file that a user keeps open must not stop the deployments of other packages. */
LONG
AppxIndexRecover(VOID)
{
    PAPPX_NAME_LIST List;
    ULONG Index;
    BOOL Found;
    LONG Error, Result = ERROR_SUCCESS;

    Error = AppxIndexListKeys(APPX_INDEX_USERS, &List);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (Index = 0; Index < List->Count; Index++)
    {
        Error = RecoverUser(List->Names[Index]);
        if (Error != ERROR_SUCCESS)
            Result = Error;
    }
    AppxIndexFree(List);

    Error = AppxIndexListKeys(APPX_INDEX_PACKAGES, &List);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (Index = 0; Index < List->Count; Index++)
    {
        Error = HasAnyUser(List->Names[Index], &Found);
        if (Error != ERROR_SUCCESS)
        {
            Result = Error;
            continue;
        }
        if (!Found)
            DeleteEntry(APPX_INDEX_PACKAGES, NULL, List->Names[Index]);
    }
    AppxIndexFree(List);
    return Result;
}

BOOL
AppxIndexSameManifest(
    _In_ PCWSTR FullName,
    _In_reads_(APPX_HASH_SIZE) const BYTE *Hash)
{
    DWORD Type = REG_NONE, Size = APPX_HASH_SIZE;
    BYTE Stored[APPX_HASH_SIZE];
    BOOL Same;
    HKEY Key;

    if (OpenEntry(APPX_INDEX_PACKAGES, NULL, FullName, FALSE, &Key) != ERROR_SUCCESS)
        return FALSE;
    Same = RegQueryValueExW(Key, APPX_VALUE_MANIFEST_HASH, NULL, &Type, Stored, &Size) == ERROR_SUCCESS &&
           Type == REG_BINARY && Size == sizeof(Stored) && !memcmp(Stored, Hash, sizeof(Stored));
    RegCloseKey(Key);
    return Same;
}
