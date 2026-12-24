/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A remembered drive: what the profile keeps, what is said of it while it is away, and its return
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <uncshare.h>
#include <winreg.h>
#include <winnetwk.h>
#include <wincred.h>
#define SECURITY_WIN32
#include <security.h>
#include <libernt/netrestore.h>

typedef DWORD (WINAPI *RESTORE_SINGLE)(HWND, LPCWSTR, BOOL);

static WCHAR Local[] = L"Z:", Root[MAX_PATH], Account[64], Own[256];

static void CheckValue(LPCWSTR Name, DWORD Type, LPCVOID Expected)
{
    WCHAR Key[] = L"Network\\?", Text[MAX_PATH] = L"";
    DWORD Size = sizeof(Text), Error, Found = 0;

    Key[8] = Local[0];
    Error = RegGetValueW(HKEY_CURRENT_USER, Key, Name, RRF_RT_ANY, &Found, Text, &Size);
    if (Expected == NULL)
    {
        ok(Error == ERROR_FILE_NOT_FOUND, "%ls: %lu, expected no value\n", Name, Error);
        return;
    }
    ok(Error == NO_ERROR && Found == Type, "%ls: %lu, type %lu\n", Name, Error, Found);
    if (Error != NO_ERROR || Found != Type)
        return;
    if (Type == REG_SZ)
        ok(!wcscmp(Text, Expected), "%ls: \"%ls\", expected \"%ls\"\n", Name, Text, (LPCWSTR)Expected);
    else
        ok(*(DWORD *)Text == *(const DWORD *)Expected, "%ls: %lx, expected %lx\n", Name, *(DWORD *)Text, *(const DWORD *)Expected);
}

static void CheckProfile(LPCWSTR User, BOOL Deferrable)
{
    static const DWORD Lanman = WNNC_NET_LANMAN, Disk = RESOURCETYPE_DISK, None = 0;
    DWORD Flags = 0, Size = sizeof(Flags), Error;

    CheckValue(L"RemotePath", REG_SZ, Root);
    CheckValue(L"UserName", REG_SZ, User);
    CheckValue(L"ProviderName", REG_SZ, L"Microsoft Windows Network");
    CheckValue(L"ProviderType", REG_DWORD, &Lanman);
    CheckValue(L"ConnectionType", REG_DWORD, &Disk);
    CheckValue(L"ConnectFlags", REG_DWORD, &None);
    Error = RegGetValueW(HKEY_CURRENT_USER, L"Network\\Z", L"DeferFlags", RRF_RT_REG_DWORD, NULL, &Flags, &Size);
    ok(Error == NO_ERROR && !(Flags & 4) == !Deferrable, "DeferFlags: %lx, error %lu\n", Flags, Error);
}

static void CheckState(DWORD Connection, LPCWSTR User, BOOL Works, int Line)
{
    WCHAR Text[MAX_PATH] = L"", Path[] = L"?:\\hello.txt";
    DWORD Size = _countof(Text), Error;

    Error = WNetGetConnectionW(Local, Text, &Size);
    ok_(__FILE__, Line)(Error == Connection, "WNetGetConnectionW: %lu, expected %lu\n", Error, Connection);
    if (Connection != ERROR_NOT_CONNECTED)
    {
        ok_(__FILE__, Line)(!_wcsicmp(Text, Root), "\"%ls\", expected \"%ls\"\n", Text, Root);
        Size = 2;
        Error = WNetGetConnectionW(Local, Text, &Size);
        ok_(__FILE__, Line)(Error == ERROR_MORE_DATA && Size == wcslen(Root) + 1, "two characters: %lu, size %lu\n", Error, Size);
    }
    Size = _countof(Text);
    Error = WNetGetUserW(Local, Text, &Size);
    ok_(__FILE__, Line)(Error == (User ? NO_ERROR : ERROR_NOT_CONNECTED), "WNetGetUserW: %lu\n", Error);
    if (User && User[0] && Error == NO_ERROR)
        ok_(__FILE__, Line)(!_wcsicmp(Text, User), "user \"%ls\", expected \"%ls\"\n", Text, User);
    else if (User && Error == NO_ERROR)
        ok_(__FILE__, Line)(!_wcsicmp(Text, Own) || !_wcsicmp(Text, Account), "user \"%ls\", expected \"%ls\" or \"%ls\"\n",
                            Text, Own, Account);
    Path[0] = Local[0];
    SetLastError(0xdeadbeef);
    if (Works)
        ok_(__FILE__, Line)(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "%ls: %lu\n", Path, GetLastError());
    else
        ok_(__FILE__, Line)(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_PATH_NOT_FOUND,
                            "%ls: %lu\n", Path, GetLastError());
}

#define CHECK_STATE(Connection, User, Works) CheckState(Connection, User, Works, __LINE__)

static DWORD Connect(LPWSTR User, LPWSTR Password)
{
    NETRESOURCEW Resource = { 0 };

    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = Local;
    Resource.lpRemoteName = Root;
    return WNetAddConnection2W(&Resource, Password, User, CONNECT_UPDATE_PROFILE);
}

START_TEST(WNetRestoreSingleConnectionW)
{
    HMODULE Mpr = LoadLibraryW(L"mpr.dll");
    RESTORE_SINGLE Restore = (RESTORE_SINGLE)GetProcAddress(Mpr, "WNetRestoreSingleConnectionW");
    PLNT_RESTORE_CONNECTIONS RestoreAll = (PLNT_RESTORE_CONNECTIONS)GetProcAddress(Mpr, LNT_RESTORE_CONNECTIONS_ENTRY);
    WCHAR Server[MAX_PATH], Password[64];
    CREDENTIALW Credential = { 0 }, *Saved;
    DWORD Error;
    ULONG Size = _countof(Own);

    ok(Restore != NULL, "WNetRestoreSingleConnectionW is not exported\n");
    if (Restore == NULL)
        return;
    Local[0] = UncFreeLetter();
    if (Local[0] == UNICODE_NULL)
    {
        skip("No letter is free\n");
        return;
    }

    Error = Restore(NULL, NULL, FALSE);
    ok(Error == ERROR_INVALID_PARAMETER, "NULL: %lu\n", Error);
    Error = Restore(NULL, L"", FALSE);
    ok(Error == ERROR_BAD_DEVICE, "empty: %lu\n", Error);
    Error = Restore(NULL, L"Z", FALSE);
    ok(Error == ERROR_BAD_DEVICE, "no colon: %lu\n", Error);
    Error = Restore(NULL, Local, FALSE);
    ok(Error == NO_ERROR, "not remembered: %lu\n", Error);
    CHECK_STATE(ERROR_NOT_CONNECTED, NULL, FALSE);

    if (!UncHaveShare(Root, _countof(Root)) || !UncServer(Server, _countof(Server)))
        return;
    if (!GetEnvironmentVariableW(L"LNT_SMB_USER", Account, _countof(Account)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_PASSWORD", Password, _countof(Password)))
    {
        skip("Set LNT_SMB_USER and LNT_SMB_PASSWORD to an account of the server\n");
        return;
    }

    Error = Connect(Account, Password);
    ok(Error == NO_ERROR, "WNetAddConnection2W: %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    CheckProfile(Account, FALSE);
    CHECK_STATE(NO_ERROR, Account, TRUE);
    Error = Restore(NULL, Local, FALSE);
    ok(Error == ERROR_ALREADY_ASSIGNED, "connected already: %lu\n", Error);
    CHECK_STATE(NO_ERROR, Account, TRUE);

    Error = WNetCancelConnection2W(Local, 0, TRUE);
    ok(Error == NO_ERROR, "WNetCancelConnection2W: %lu\n", Error);
    CheckProfile(Account, FALSE);
    CHECK_STATE(ERROR_CONNECTION_UNAVAIL, NULL, FALSE);
    Error = Restore(NULL, Local, FALSE);
    ok(Error == NO_ERROR, "restored: %lu\n", Error);
    CheckProfile(Account, FALSE);
    CHECK_STATE(NO_ERROR, Account, TRUE);

    if (RestoreAll != NULL)
    {
        Error = WNetCancelConnection2W(Local, 0, TRUE);
        ok(Error == NO_ERROR, "WNetCancelConnection2W: %lu\n", Error);
        Error = RestoreAll();
        ok(Error == NO_ERROR, "all of them: %lu\n", Error);
        CheckProfile(Account, FALSE);
        CHECK_STATE(NO_ERROR, Account, TRUE);
        Error = RestoreAll();
        ok(Error == NO_ERROR, "all of them again: %lu\n", Error);
        CHECK_STATE(NO_ERROR, Account, TRUE);
    }

    Error = WNetCancelConnection2W(Local, 0, TRUE);
    ok(Error == NO_ERROR, "WNetCancelConnection2W: %lu\n", Error);
    Error = WNetCancelConnection2W(Local, CONNECT_UPDATE_PROFILE, TRUE);
    ok(Error == NO_ERROR, "forgotten: %lu\n", Error);
    CheckValue(L"RemotePath", REG_SZ, NULL);
    CHECK_STATE(ERROR_NOT_CONNECTED, NULL, FALSE);
    Error = WNetCancelConnection2W(Local, CONNECT_UPDATE_PROFILE, TRUE);
    ok(Error == ERROR_NOT_CONNECTED, "forgotten twice: %lu\n", Error);

    ok(GetUserNameExW(NameSamCompatible, Own, &Size), "GetUserNameExW: %lu\n", GetLastError());
    Credential.Type = CRED_TYPE_DOMAIN_PASSWORD;
    Credential.TargetName = Server + 2;
    Credential.UserName = Account;
    Credential.CredentialBlob = (LPBYTE)Password;
    Credential.CredentialBlobSize = (DWORD)(wcslen(Password) * sizeof(WCHAR));
    Credential.Persist = CRED_PERSIST_SESSION;
    if (CredReadW(Credential.TargetName, Credential.Type, 0, &Saved))
    {
        CredFree(Saved);
        skip("This user has a saved account for the server, which the test would replace\n");
        return;
    }
    ok(CredWriteW(&Credential, 0), "CredWriteW: %lu\n", GetLastError());
    Error = Connect(NULL, NULL);
    ok(Error == NO_ERROR, "with the saved account: %lu\n", Error);
    if (Error == NO_ERROR)
    {
        CheckProfile(L"", TRUE);
        CHECK_STATE(NO_ERROR, L"", TRUE);
        Error = WNetCancelConnection2W(Local, 0, TRUE);
        ok(Error == NO_ERROR, "WNetCancelConnection2W: %lu\n", Error);
        CHECK_STATE(ERROR_CONNECTION_UNAVAIL, NULL, FALSE);
        Error = Restore(NULL, Local, FALSE);
        ok(Error == NO_ERROR, "restored: %lu\n", Error);
        CHECK_STATE(NO_ERROR, L"", TRUE);
        Error = WNetCancelConnection2W(Local, CONNECT_UPDATE_PROFILE, TRUE);
        ok(Error == NO_ERROR, "WNetCancelConnection2W: %lu\n", Error);
        CheckValue(L"RemotePath", REG_SZ, NULL);
    }
    ok(CredDeleteW(Credential.TargetName, Credential.Type, 0), "CredDeleteW: %lu\n", GetLastError());
}
