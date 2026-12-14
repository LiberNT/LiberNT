/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test loading a hive at a key that exists and loading a hive twice
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>
#include <strsafe.h>

#define MACHINE L"\\Registry\\Machine\\"
#define TARGET MACHINE L"LoadKeyTarget"
#define OTHER MACHINE L"LoadKeyOther"

static WCHAR Files[2][MAX_PATH];

static
NTSTATUS
Load(
    _In_ PCWSTR KeyName,
    _In_ PCWSTR DosFile,
    _In_ ULONG Flags)
{
    OBJECT_ATTRIBUTES KeyAttributes, FileAttributes;
    UNICODE_STRING KeyString, FileString;
    NTSTATUS Status;

    if (!RtlDosPathNameToNtPathName_U(DosFile, &FileString, NULL, NULL))
        return STATUS_OBJECT_PATH_NOT_FOUND;

    RtlInitUnicodeString(&KeyString, KeyName);
    InitializeObjectAttributes(&KeyAttributes, &KeyString, OBJ_CASE_INSENSITIVE, NULL, NULL);
    InitializeObjectAttributes(&FileAttributes, &FileString, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtLoadKey2(&KeyAttributes, &FileAttributes, Flags);
    RtlFreeUnicodeString(&FileString);
    return Status;
}

static
NTSTATUS
Unload(
    _In_ PCWSTR KeyName)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, KeyName);
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtUnloadKey(&Attributes);
}

static
NTSTATUS
OpenKey(
    _In_ PCWSTR KeyName,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING String;

    *Key = NULL;
    RtlInitUnicodeString(&String, KeyName);
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtOpenKey(Key, KEY_READ, &Attributes);
}

static
NTSTATUS
KeyStatus(
    _In_ PCWSTR KeyName)
{
    HANDLE Key;
    NTSTATUS Status;

    Status = OpenKey(KeyName, &Key);
    if (NT_SUCCESS(Status))
        NtClose(Key);
    return Status;
}

static
BOOL
MakeHive(
    _In_ PCWSTR Marker,
    _In_ PCWSTR File)
{
    HKEY Key, Subkey;
    LONG Error;

    DeleteFileW(File);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LoadKeyTarget", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyEx failed: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;

    Error = RegCreateKeyExW(Key, Marker, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Subkey, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyEx failed: %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        RegCloseKey(Subkey);
        Error = RegSaveKeyW(Key, File, NULL);
        ok(Error == ERROR_SUCCESS, "RegSaveKey failed: %ld\n", Error);
        RegDeleteKeyW(Key, Marker);
    }
    RegCloseKey(Key);
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\LoadKeyTarget");
    return Error == ERROR_SUCCESS;
}

static
VOID
DeleteHiveFiles(
    _In_ PCWSTR File)
{
    static const PCWSTR Suffixes[] = { L"", L".LOG", L".LOG1", L".LOG2" };
    WCHAR Path[MAX_PATH + 8];
    ULONG i;

    for (i = 0; i < _countof(Suffixes); i++)
    {
        StringCchPrintfW(Path, _countof(Path), L"%s%s", File, Suffixes[i]);
        SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(Path);
    }
}

static
VOID
TestLoadedTwice(VOID)
{
    HANDLE Key;

    ok_ntstatus(Load(TARGET, Files[0], 0), STATUS_SUCCESS);
    ok_ntstatus(KeyStatus(TARGET L"\\First"), STATUS_SUCCESS);

    ok_ntstatus(Load(TARGET, Files[0], 0), STATUS_SUCCESS);
    ok_ntstatus(KeyStatus(TARGET L"\\First"), STATUS_SUCCESS);
    ok_ntstatus(Load(TARGET, Files[0], REG_NO_LAZY_FLUSH), STATUS_SUCCESS);

    ok_ntstatus(Load(OTHER, Files[0], 0), STATUS_SHARING_VIOLATION);
    ok_ntstatus(KeyStatus(OTHER), STATUS_OBJECT_NAME_NOT_FOUND);

    ok_ntstatus(Load(TARGET, Files[1], 0), STATUS_ACCESS_DENIED);
    ok_ntstatus(KeyStatus(TARGET L"\\First"), STATUS_SUCCESS);
    ok_ntstatus(KeyStatus(TARGET L"\\Second"), STATUS_OBJECT_NAME_NOT_FOUND);

    ok_ntstatus(OpenKey(TARGET L"\\First", &Key), STATUS_SUCCESS);
    ok_ntstatus(Load(TARGET, Files[0], 0), STATUS_SUCCESS);
    ok_ntstatus(Unload(TARGET), STATUS_CANNOT_DELETE);
    if (Key != NULL)
        NtClose(Key);

    ok_ntstatus(Unload(TARGET), STATUS_SUCCESS);
    ok_ntstatus(KeyStatus(TARGET), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_ntstatus(Unload(TARGET), STATUS_INVALID_PARAMETER);

    ok_ntstatus(Load(OTHER, Files[0], 0), STATUS_SUCCESS);
    ok_ntstatus(Unload(OTHER), STATUS_SUCCESS);
    ok_ntstatus(Load(TARGET, Files[1], 0), STATUS_SUCCESS);
    ok_ntstatus(KeyStatus(TARGET L"\\Second"), STATUS_SUCCESS);
    ok_ntstatus(Unload(TARGET), STATUS_SUCCESS);
}

static
VOID
TestExistingKey(VOID)
{
    ok_ntstatus(Load(MACHINE L"SOFTWARE", Files[0], 0), STATUS_ACCESS_DENIED);
    ok_ntstatus(KeyStatus(MACHINE L"SOFTWARE\\First"), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_ntstatus(KeyStatus(MACHINE L"SOFTWARE\\Microsoft"), STATUS_SUCCESS);

    ok_ntstatus(Load(MACHINE L"HARDWARE", Files[0], 0), STATUS_ACCESS_DENIED);
    ok_ntstatus(KeyStatus(MACHINE L"HARDWARE\\First"), STATUS_OBJECT_NAME_NOT_FOUND);

    ok_ntstatus(Load(MACHINE L"SOFTWARE\\Microsoft", Files[0], 0), STATUS_ACCESS_DENIED);
    ok_ntstatus(KeyStatus(MACHINE L"SOFTWARE\\Microsoft\\First"), STATUS_OBJECT_NAME_NOT_FOUND);

    ok_ntstatus(Load(MACHINE L"SOFTWARE\\LoadKeyTarget", Files[0], 0), STATUS_ACCESS_DENIED);
    ok_ntstatus(KeyStatus(MACHINE L"SOFTWARE\\LoadKeyTarget"), STATUS_OBJECT_NAME_NOT_FOUND);

    ok_ntstatus(Load(MACHINE L"LoadKeyMissing\\LoadKeyTarget", Files[0], 0), STATUS_OBJECT_NAME_NOT_FOUND);

    /* None of the refused loads keeps the file */
    ok_ntstatus(Load(TARGET, Files[0], 0), STATUS_SUCCESS);
    ok_ntstatus(Unload(TARGET), STATUS_SUCCESS);
}

START_TEST(LoadKeyTarget)
{
    BOOLEAN Restore, Backup;
    WCHAR Directory[MAX_PATH];
    NTSTATUS Status;
    DWORD Length;
    ULONG i;

    Length = GetTempPathW(_countof(Directory), Directory);
    ok(Length != 0 && Length < _countof(Directory), "No temporary directory: %lu\n", Length);
    if (Length == 0 || Length >= _countof(Directory))
        return;
    for (i = 0; i < _countof(Files); i++)
    {
        if (FAILED(StringCchPrintfW(Files[i], _countof(Files[i]), L"%sLoadKeyTarget%lu.hiv", Directory, i)))
        {
            skip("The temporary directory is too long\n");
            return;
        }
        DeleteHiveFiles(Files[i]);
    }

    Status = RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, TRUE, FALSE, &Restore);
    if (!NT_SUCCESS(Status))
    {
        skip("No restore privilege\n");
        return;
    }
    Status = RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, TRUE, FALSE, &Backup);
    if (!NT_SUCCESS(Status))
    {
        skip("No backup privilege\n");
        RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, Restore, FALSE, &Restore);
        return;
    }

    if (MakeHive(L"First", Files[0]) && MakeHive(L"Second", Files[1]))
    {
        TestLoadedTwice();
        TestExistingKey();
    }

    for (i = 0; i < _countof(Files); i++)
        DeleteHiveFiles(Files[i]);
    RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, Backup, FALSE, &Backup);
    RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, Restore, FALSE, &Restore);
}
