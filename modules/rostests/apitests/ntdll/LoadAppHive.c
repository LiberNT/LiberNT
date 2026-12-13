/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests where an application hive may be loaded and which files it may be read from
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <aclapi.h>
#include <strsafe.h>

#define APP_KEY_NAME L"\\REGISTRY\\A\\{6c1f3c52-8e0a-4d6b-9f2e-3a71c4b5d0e1}"
#define APP_KEY_NAME2 L"\\REGISTRY\\A\\{6c1f3c52-8e0a-4d6b-9f2e-3a71c4b5d0e2}"

static WCHAR HivePath[MAX_PATH];

static
NTSTATUS
LoadAppHive(
    _In_opt_ HANDLE Root,
    _In_ PCWSTR KeyName,
    _In_ PCWSTR DosFile,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES KeyAttributes, FileAttributes;
    UNICODE_STRING KeyString, FileString;
    NTSTATUS Status;

    *Key = NULL;
    if (!RtlDosPathNameToNtPathName_U(DosFile, &FileString, NULL, NULL))
        return STATUS_OBJECT_PATH_NOT_FOUND;

    RtlInitUnicodeString(&KeyString, KeyName);
    InitializeObjectAttributes(&KeyAttributes, &KeyString, OBJ_CASE_INSENSITIVE, Root, NULL);
    InitializeObjectAttributes(&FileAttributes, &FileString, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtLoadKeyEx(&KeyAttributes, &FileAttributes, REG_APP_HIVE, NULL, NULL,
                         KEY_ALL_ACCESS, Key, NULL);
    RtlFreeUnicodeString(&FileString);
    return Status;
}

static
NTSTATUS
OpenKeyByName(
    _In_ PCWSTR KeyName)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING String;
    HANDLE Key;
    NTSTATUS Status;

    RtlInitUnicodeString(&String, KeyName);
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenKey(&Key, KEY_READ, &Attributes);
    if (NT_SUCCESS(Status)) NtClose(Key);
    return Status;
}

static
VOID
TestOutsideAppRoot(
    _In_ PCWSTR KeyName)
{
    HANDLE Key;
    NTSTATUS Status;

    Status = LoadAppHive(NULL, KeyName, HivePath, &Key);
    ok(Status == STATUS_ACCESS_DENIED, "%ls: NtLoadKeyEx returned 0x%lx\n", KeyName, Status);
    if (NT_SUCCESS(Status)) NtClose(Key);

    Status = OpenKeyByName(KeyName);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "%ls: NtOpenKey returned 0x%lx\n", KeyName, Status);
}

static
BOOL
DenyCallerFileAccess(
    _In_ PCWSTR Path,
    _In_ BOOL Deny)
{
    EXPLICIT_ACCESSW Entries[2];
    BYTE UserBuffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    PTOKEN_USER User = (PTOKEN_USER)UserBuffer;
    PSID Everyone = NULL;
    SID_IDENTIFIER_AUTHORITY World = { SECURITY_WORLD_SID_AUTHORITY };
    HANDLE Token;
    PACL Acl = NULL;
    DWORD Length, Error;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token)) return FALSE;
    if (!GetTokenInformation(Token, TokenUser, User, sizeof(UserBuffer), &Length))
    {
        CloseHandle(Token);
        return FALSE;
    }
    CloseHandle(Token);
    if (!AllocateAndInitializeSid(&World, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &Everyone))
        return FALSE;

    ZeroMemory(Entries, sizeof(Entries));
    Entries[0].grfAccessPermissions = FILE_READ_DATA | FILE_WRITE_DATA;
    Entries[0].grfAccessMode = DENY_ACCESS;
    Entries[0].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    Entries[0].Trustee.ptstrName = (LPWSTR)User->User.Sid;
    Entries[1].grfAccessPermissions = GENERIC_ALL;
    Entries[1].grfAccessMode = GRANT_ACCESS;
    Entries[1].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    Entries[1].Trustee.ptstrName = (LPWSTR)Everyone;

    Error = SetEntriesInAclW(Deny ? 2 : 1, Deny ? Entries : &Entries[1], NULL, &Acl);
    if (Error == ERROR_SUCCESS)
    {
        Error = SetNamedSecurityInfoW((LPWSTR)Path, SE_FILE_OBJECT,
                                      DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                      NULL, NULL, Acl, NULL);
        LocalFree(Acl);
    }
    FreeSid(Everyone);
    return (Error == ERROR_SUCCESS);
}

START_TEST(LoadAppHive)
{
    WCHAR LogPath[MAX_PATH + 8];
    HANDLE Key, Second, User;
    NTSTATUS Status;

    GetTempPathW(MAX_PATH - 32, HivePath);
    wcscat(HivePath, L"LiberNTAppHive.dat");
    DeleteFileW(HivePath);
    StringCchPrintfW(LogPath, ARRAYSIZE(LogPath), L"%s.LOG1", HivePath);
    DeleteFileW(LogPath);
    StringCchPrintfW(LogPath, ARRAYSIZE(LogPath), L"%s.LOG2", HivePath);
    DeleteFileW(LogPath);

    Status = LoadAppHive(NULL, APP_KEY_NAME, HivePath, &Key);
    ok(Status == STATUS_SUCCESS, "creating the hive returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
    {
        skip("No application hive file to test with\n");
        return;
    }

    Status = OpenKeyByName(APP_KEY_NAME);
    ok(Status == STATUS_ACCESS_DENIED, "NtOpenKey of the loaded hive returned 0x%lx\n", Status);
    NtClose(Key);

    TestOutsideAppRoot(L"\\REGISTRY\\USER\\LiberNTAppHiveTest");
    TestOutsideAppRoot(L"\\REGISTRY\\MACHINE\\LiberNTAppHiveTest");
    TestOutsideAppRoot(L"\\REGISTRY\\LiberNTAppHiveTest");
    TestOutsideAppRoot(L"\\REGISTRY\\AB\\LiberNTAppHiveTest");

    Status = RtlOpenCurrentUser(KEY_ALL_ACCESS, &User);
    ok(Status == STATUS_SUCCESS, "RtlOpenCurrentUser returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Status = LoadAppHive(User, L"LiberNTAppHiveTest", HivePath, &Key);
        ok(Status == STATUS_INVALID_PARAMETER_1, "loading under a key handle returned 0x%lx\n", Status);
        if (NT_SUCCESS(Status)) NtClose(Key);
        NtClose(User);
    }

    Status = LoadAppHive(NULL, APP_KEY_NAME, HivePath, &Key);
    ok(Status == STATUS_SUCCESS, "loading the hive to share returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        if (!DenyCallerFileAccess(HivePath, TRUE))
        {
            skip("Cannot deny access to the loaded hive file, error %lu\n", GetLastError());
        }
        else
        {
            Status = LoadAppHive(NULL, APP_KEY_NAME2, HivePath, &Second);
            ok(Status == STATUS_ACCESS_DENIED, "sharing an unreadable hive returned 0x%lx\n", Status);
            if (NT_SUCCESS(Status)) NtClose(Second);
            ok(DenyCallerFileAccess(HivePath, FALSE), "Cannot restore access to the hive file\n");
        }
        NtClose(Key);
    }

    if (!DenyCallerFileAccess(HivePath, TRUE))
    {
        skip("Cannot deny access to the hive file, error %lu\n", GetLastError());
    }
    else
    {
        Status = LoadAppHive(NULL, APP_KEY_NAME, HivePath, &Key);
        ok(Status == STATUS_ACCESS_DENIED, "loading an unreadable hive returned 0x%lx\n", Status);
        if (NT_SUCCESS(Status)) NtClose(Key);
        ok(DenyCallerFileAccess(HivePath, FALSE), "Cannot restore access to the hive file\n");
    }

    Status = LoadAppHive(NULL, APP_KEY_NAME, HivePath, &Key);
    ok(Status == STATUS_SUCCESS, "reloading the hive returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status)) NtClose(Key);

    DeleteFileW(HivePath);
    StringCchPrintfW(LogPath, ARRAYSIZE(LogPath), L"%s.LOG1", HivePath);
    DeleteFileW(LogPath);
    StringCchPrintfW(LogPath, ARRAYSIZE(LogPath), L"%s.LOG2", HivePath);
    DeleteFileW(LogPath);
}
