/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that RegDisablePredefinedCache makes HKEY_CURRENT_USER follow the impersonated user
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/cmfuncs.h>
#include <ntsecapi.h>
#include <lm.h>
#include <userenv.h>

#define TEST_USER L"LntPredefCache"
#define TEST_PASSWORD L"Lnt!Predef#Cache2026"

static BOOL GetKeyPath(HKEY Key, PWSTR Path, ULONG Count)
{
    BYTE Buffer[sizeof(KEY_NAME_INFORMATION) + 256 * sizeof(WCHAR)];
    PKEY_NAME_INFORMATION Name = (PKEY_NAME_INFORMATION)Buffer;
    ULONG Length;
    NTSTATUS Status;

    Path[0] = UNICODE_NULL;
    Status = NtQueryKey(Key, KeyNameInformation, Name, sizeof(Buffer), &Length);
    ok(NT_SUCCESS(Status), "NtQueryKey failed 0x%08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    return SUCCEEDED(StringCchCopyNW(Path, Count, Name->Name, Name->NameLength / sizeof(WCHAR)));
}

static BOOL GetCurrentUserPath(PWSTR Path, ULONG Count)
{
    HKEY Key;
    LONG Error;
    BOOL Result;

    Path[0] = UNICODE_NULL;
    Error = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software", 0, KEY_READ, &Key);
    ok(Error == ERROR_SUCCESS, "RegOpenKeyExW(HKEY_CURRENT_USER\\Software) failed %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Result = GetKeyPath(Key, Path, Count);
    RegCloseKey(Key);
    return Result;
}

static BOOL SetInteractiveLogonRight(PSID Sid, BOOL Grant)
{
    static const WCHAR InteractiveLogon[] = L"SeInteractiveLogonRight";
    LSA_OBJECT_ATTRIBUTES Attributes = { sizeof(Attributes) };
    LSA_UNICODE_STRING Right;
    LSA_HANDLE Policy;
    NTSTATUS Status;

    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_CREATE_ACCOUNT | POLICY_LOOKUP_NAMES, &Policy);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Right.Buffer = (PWSTR)InteractiveLogon;
    Right.Length = sizeof(InteractiveLogon) - sizeof(WCHAR);
    Right.MaximumLength = sizeof(InteractiveLogon);
    if (Grant)
        Status = LsaAddAccountRights(Policy, Sid, &Right, 1);
    else
        Status = LsaRemoveAccountRights(Policy, Sid, TRUE, NULL, 0);
    LsaClose(Policy);
    return NT_SUCCESS(Status);
}

static void TestImpersonatedPath(HANDLE Token, PCWSTR Expected)
{
    WCHAR Path[MAX_PATH];

    if (!ImpersonateLoggedOnUser(Token))
    {
        ok(FALSE, "ImpersonateLoggedOnUser failed %lu\n", GetLastError());
        return;
    }
    if (GetCurrentUserPath(Path, ARRAYSIZE(Path)))
        ok(!_wcsicmp(Path, Expected), "HKEY_CURRENT_USER\\Software is %ls, expected %ls\n", Path, Expected);
    ok(RevertToSelf(), "RevertToSelf failed %lu\n", GetLastError());
}

static void TestCachedHive(HANDLE Token)
{
    static const WCHAR Marker[] = L"LntPredefCacheMarker";
    DWORD Data = 1;

    ok_dec(RegSetValueExW(HKEY_CURRENT_USER, Marker, 0, REG_DWORD, (PBYTE)&Data, sizeof(Data)), ERROR_SUCCESS);
    if (ImpersonateLoggedOnUser(Token))
    {
        ok_dec(RegQueryValueExW(HKEY_CURRENT_USER, Marker, NULL, NULL, NULL, NULL), ERROR_SUCCESS);
        ok(RevertToSelf(), "RevertToSelf failed %lu\n", GetLastError());
    }
    else
    {
        ok(FALSE, "ImpersonateLoggedOnUser failed %lu\n", GetLastError());
    }
    ok_dec(RegDeleteValueW(HKEY_CURRENT_USER, Marker), ERROR_SUCCESS);
}

/* Without the cache every call opens the root of its own and must close it again */
static void TestNoHandleLeak(void)
{
    DWORD Before = 0, After = 0, SubKeys = 0, Size;
    WCHAR Name[64];
    HKEY Key;

    ok(GetProcessHandleCount(GetCurrentProcess(), &Before), "GetProcessHandleCount failed %lu\n", GetLastError());
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software", 0, KEY_READ, &Key) == ERROR_SUCCESS)
        RegCloseKey(Key);
    ok_dec(RegQueryInfoKeyW(HKEY_CURRENT_USER, NULL, NULL, NULL, &SubKeys, NULL, NULL, NULL, NULL, NULL, NULL, NULL),
           ERROR_SUCCESS);
    Size = ARRAYSIZE(Name);
    ok_dec(RegEnumKeyExW(HKEY_CURRENT_USER, 0, Name, &Size, NULL, NULL, NULL, NULL), ERROR_SUCCESS);
    ok_dec(RegQueryValueExW(HKEY_CURRENT_USER, L"LntNoSuchValue", NULL, NULL, NULL, NULL), ERROR_FILE_NOT_FOUND);
    ok(GetProcessHandleCount(GetCurrentProcess(), &After), "GetProcessHandleCount failed %lu\n", GetLastError());
    ok_dec(After, Before);
}

static void TestUser(HANDLE Token, PCWSTR ProcessPath)
{
    PROFILEINFOW Profile = { sizeof(Profile) };
    WCHAR UserPath[MAX_PATH], Path[MAX_PATH];

    TestCachedHive(Token);

    Profile.lpUserName = TEST_USER;
    if (!LoadUserProfileW(Token, &Profile))
    {
        skip("LoadUserProfileW failed %lu\n", GetLastError());
        return;
    }
    if (GetKeyPath(Profile.hProfile, UserPath, ARRAYSIZE(UserPath)) &&
        SUCCEEDED(StringCchCatW(UserPath, ARRAYSIZE(UserPath), L"\\Software")))
    {
        ok(_wcsicmp(UserPath, ProcessPath) != 0, "the user hive is the hive of the process user\n");

        ok_dec(RegDisablePredefinedCache(), ERROR_SUCCESS);
        TestImpersonatedPath(Token, UserPath);

        if (GetCurrentUserPath(Path, ARRAYSIZE(Path)))
            ok(!_wcsicmp(Path, ProcessPath), "HKEY_CURRENT_USER\\Software after RevertToSelf is %ls, expected %ls\n",
               Path, ProcessPath);
        TestNoHandleLeak();
    }
    UnloadUserProfile(Token, Profile.hProfile);
}

START_TEST(RegDisablePredefinedCache)
{
    BYTE SidBuffer[SECURITY_MAX_SID_SIZE];
    WCHAR Domain[MAX_PATH], ProcessPath[MAX_PATH];
    DWORD SidSize = sizeof(SidBuffer), DomainSize = ARRAYSIZE(Domain);
    USER_INFO_1 User = { 0 };
    NET_API_STATUS Status;
    SID_NAME_USE Use;
    HANDLE Token;

    if (!GetCurrentUserPath(ProcessPath, ARRAYSIZE(ProcessPath)))
        return;

    NetUserDel(NULL, TEST_USER);
    User.usri1_name = TEST_USER;
    User.usri1_password = TEST_PASSWORD;
    User.usri1_priv = USER_PRIV_USER;
    User.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    Status = NetUserAdd(NULL, 1, (LPBYTE)&User, NULL);
    if (Status == ERROR_ACCESS_DENIED)
    {
        skip("Creating a user needs administrator rights\n");
        return;
    }
    ok(Status == NERR_Success, "NetUserAdd failed %lu\n", Status);
    if (Status != NERR_Success)
        return;

    ok(LookupAccountNameW(NULL, TEST_USER, SidBuffer, &SidSize, Domain, &DomainSize, &Use),
       "LookupAccountNameW failed %lu\n", GetLastError());
    ok(SetInteractiveLogonRight(SidBuffer, TRUE), "granting the interactive logon right failed\n");

    if (LogonUserW(TEST_USER, L".", TEST_PASSWORD, LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &Token))
    {
        TestUser(Token, ProcessPath);
        CloseHandle(Token);
    }
    else
    {
        ok(FALSE, "LogonUserW failed %lu\n", GetLastError());
    }

    SetInteractiveLogonRight(SidBuffer, FALSE);
    NetUserDel(NULL, TEST_USER);
}
