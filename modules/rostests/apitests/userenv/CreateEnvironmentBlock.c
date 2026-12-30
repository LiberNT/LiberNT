/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CreateEnvironmentBlock for a user whose profile is not loaded, once it is, and when it is refused
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winreg.h>
#include <sddl.h>
#include <userenv.h>
#include <lm.h>

#define TEST_USER L"LntEnvBlockTest"
#define TEST_PASSWORD L"Lnt!EnvBlock#2026q"

static
PCWSTR
FindVariable(
    _In_ PCWSTR Environment,
    _In_ PCWSTR Name)
{
    SIZE_T Length = wcslen(Name);
    PCWSTR p;

    for (p = Environment; *p != UNICODE_NULL; p += wcslen(p) + 1)
    {
        if (_wcsnicmp(p, Name, Length) == 0 && p[Length] == L'=')
            return p + Length + 1;
    }

    return NULL;
}

static
VOID
CheckUnchangedVariable(
    _In_ HANDLE hToken,
    _In_ BOOL Inherit,
    _In_ PCWSTR Name)
{
    PVOID Environment = NULL, Common = NULL;
    PCWSTR Value, Expected;

    ok(CreateEnvironmentBlock(&Environment, hToken, Inherit), "CreateEnvironmentBlock failed %lu\n", GetLastError());
    ok(CreateEnvironmentBlock(&Common, NULL, Inherit), "CreateEnvironmentBlock failed %lu\n", GetLastError());
    if (Environment != NULL && Common != NULL)
    {
        Value = FindVariable(Environment, Name);
        Expected = FindVariable(Common, Name);
        ok(Value == NULL ? Expected == NULL : Expected != NULL && _wcsicmp(Value, Expected) == 0,
           "inherit %d: %ls is %ls, expected %ls\n",
           Inherit, Name, Value ? Value : L"(none)", Expected ? Expected : L"(none)");
    }
    if (Environment != NULL)
        DestroyEnvironmentBlock(Environment);
    if (Common != NULL)
        DestroyEnvironmentBlock(Common);
}

static
VOID
CheckVariable(
    _In_ HANDLE hToken,
    _In_ BOOL Inherit,
    _In_ PCWSTR Name,
    _In_ PCWSTR Expected)
{
    PVOID Environment = NULL;
    PCWSTR Value;

    ok(CreateEnvironmentBlock(&Environment, hToken, Inherit), "CreateEnvironmentBlock failed %lu\n", GetLastError());
    if (Environment == NULL)
        return;

    Value = FindVariable(Environment, Name);
    ok(Value != NULL && _wcsicmp(Value, Expected) == 0, "inherit %d: %ls is %ls, expected %ls\n",
       Inherit, Name, Value ? Value : L"(none)", Expected);
    DestroyEnvironmentBlock(Environment);
}

static
VOID
SetUserValue(
    _In_ HKEY UserKey,
    _In_ PCWSTR SubKey,
    _In_ PCWSTR Name,
    _In_opt_ PCWSTR Value,
    _In_ DWORD Type)
{
    HKEY Key;
    LONG Error;

    Error = RegCreateKeyExW(UserKey, SubKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW(%ls) failed %ld\n", SubKey, Error);
    if (Error != ERROR_SUCCESS)
        return;

    if (Value != NULL)
        Error = RegSetValueExW(Key, Name, 0, Type, (const BYTE *)Value, (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR)));
    else
        Error = RegDeleteValueW(Key, Name);
    ok(Error == ERROR_SUCCESS, "changing %ls failed %ld\n", Name, Error);
    RegCloseKey(Key);
}

typedef struct _SAVED_VALUE
{
    PCWSTR SubKey;
    PCWSTR Name;
    LONG Error;
    DWORD Type;
    DWORD Size;
    BYTE Data[1024];
} SAVED_VALUE;

static
BOOL
SaveUserValue(
    _In_ HKEY UserKey,
    _Inout_ SAVED_VALUE *Saved)
{
    HKEY Key;

    Saved->Error = RegOpenKeyExW(UserKey, Saved->SubKey, 0, KEY_QUERY_VALUE, &Key);
    if (Saved->Error == ERROR_SUCCESS)
    {
        Saved->Size = sizeof(Saved->Data);
        Saved->Error = RegQueryValueExW(Key, Saved->Name, NULL, &Saved->Type, Saved->Data, &Saved->Size);
        RegCloseKey(Key);
    }
    ok(Saved->Error == ERROR_SUCCESS || Saved->Error == ERROR_FILE_NOT_FOUND,
       "saving %ls failed %ld\n", Saved->Name, Saved->Error);
    return Saved->Error == ERROR_SUCCESS || Saved->Error == ERROR_FILE_NOT_FOUND;
}

static
VOID
RestoreUserValue(
    _In_ HKEY UserKey,
    _In_ const SAVED_VALUE *Saved)
{
    HKEY Key;
    LONG Error;

    Error = RegOpenKeyExW(UserKey, Saved->SubKey, 0, KEY_SET_VALUE, &Key);
    if (Error == ERROR_SUCCESS)
    {
        if (Saved->Error == ERROR_SUCCESS)
            Error = RegSetValueExW(Key, Saved->Name, 0, Saved->Type, Saved->Data, Saved->Size);
        else
            Error = RegDeleteValueW(Key, Saved->Name);
        RegCloseKey(Key);
    }
    ok(Error == ERROR_SUCCESS || (Saved->Error == ERROR_FILE_NOT_FOUND && Error == ERROR_FILE_NOT_FOUND),
       "restoring %ls failed %ld\n", Saved->Name, Error);
}

static const WCHAR Folders[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders";

static
VOID
TestFolderValues(
    _In_ HANDLE hToken,
    _In_ HKEY UserKey,
    _In_ PCWSTR Directory)
{
    static const struct
    {
        DWORD Type;
        PCWSTR Value;
        BOOL InProfile;
        PCWSTR Expected;
    } Tests[] =
    {
        { REG_EXPAND_SZ, L"%USERPROFILE%\\Other", TRUE, L"\\Other" },
        { REG_SZ, L"%USERPROFILE%\\Other", TRUE, L"\\Other" },
        { REG_EXPAND_SZ, L"%userprofile%\\Other", TRUE, L"\\Other" },
        { REG_EXPAND_SZ, L"%USERPROFILE%/Other", TRUE, L"\\Other" },
        { REG_EXPAND_SZ, L"%USERPROFILE%x", TRUE, L"\\" },
        { REG_EXPAND_SZ, L"%USERPROFILE%\\%USERNAME%", TRUE, L"\\%USERNAME%" },
        { REG_EXPAND_SZ, L"%USERPROFILE%\\%USERPROFILE%", TRUE, L"\\%USERPROFILE%" },
        { REG_EXPAND_SZ, L"D:\\%USERPROFILE%", FALSE, L"D:\\%USERPROFILE%" },
        { REG_EXPAND_SZ, L"D:\\%USERNAME%", FALSE, L"D:\\%USERNAME%" },
        { REG_EXPAND_SZ, L"D:\\%USERDOMAIN%", FALSE, L"D:\\%USERDOMAIN%" },
        { REG_EXPAND_SZ, L"D:\\%HOMEDRIVE%", FALSE, L"D:\\%HOMEDRIVE%" },
        { REG_EXPAND_SZ, L"D:\\%HOMEPATH%", FALSE, L"D:\\%HOMEPATH%" },
        { REG_EXPAND_SZ, L"D:\\%SystemRoot%", FALSE, L"D:\\%SystemRoot%" },
        { REG_EXPAND_SZ, L"\\\\lntsrv\\users\\%USERNAME%\\AppData", FALSE, L"\\\\lntsrv\\users\\%USERNAME%\\AppData" },
        { REG_SZ, L"D:Local", FALSE, L"D:Local" },
        { REG_EXPAND_SZ, L"%HOMEDRIVE%%HOMEPATH%\\Other", FALSE, NULL },
        { REG_EXPAND_SZ, L"%SystemRoot%\\Other", FALSE, NULL },
        { REG_EXPAND_SZ, L"\\Other", FALSE, NULL },
        { REG_SZ, L"Other", FALSE, NULL },
        { REG_SZ, L"", FALSE, NULL },
    };
    static WCHAR Long[1200], Expected[1200 + MAX_PATH];
    ULONG i, Length;
    BOOL Inherit;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        SetUserValue(UserKey, Folders, L"AppData", Tests[i].Value, Tests[i].Type);
        SetUserValue(UserKey, Folders, L"Local AppData", Tests[i].Value, Tests[i].Type);
        _snwprintf(Expected, ARRAYSIZE(Expected), L"%ls%ls",
                   Tests[i].InProfile ? Directory : L"", Tests[i].Expected ? Tests[i].Expected : L"");

        winetest_push_context("type %lu, %ls", Tests[i].Type, Tests[i].Value);
        for (Inherit = FALSE; Inherit <= TRUE; Inherit++)
        {
            if (Tests[i].Expected != NULL)
            {
                CheckVariable(hToken, Inherit, L"APPDATA", Expected);
                CheckVariable(hToken, Inherit, L"LOCALAPPDATA", Expected);
            }
            else
            {
                CheckUnchangedVariable(hToken, Inherit, L"APPDATA");
                CheckUnchangedVariable(hToken, Inherit, L"LOCALAPPDATA");
            }
        }
        winetest_pop_context();
    }

    for (Length = 259; Length < ARRAYSIZE(Long); Length += 261)
    {
        wcscpy(Long, L"%USERPROFILE%\\");
        for (i = 14; i < Length; i++)
            Long[i] = L'a';
        Long[Length] = UNICODE_NULL;
        _snwprintf(Expected, ARRAYSIZE(Expected), L"%ls%ls", Directory, Long + 13);
        SetUserValue(UserKey, Folders, L"AppData", Long, REG_EXPAND_SZ);
        SetUserValue(UserKey, Folders, L"Local AppData", Long, REG_SZ);
        for (Inherit = FALSE; Inherit <= TRUE; Inherit++)
        {
            CheckVariable(hToken, Inherit, L"APPDATA", Expected);
            CheckVariable(hToken, Inherit, L"LOCALAPPDATA", Expected);
        }
    }
}

static
VOID
TestRawValues(
    _In_ HANDLE hToken,
    _In_ HKEY UserKey,
    _In_ PCWSTR Default)
{
    static const struct
    {
        DWORD Type;
        PCWSTR Data;
        DWORD Size;
        PCWSTR Expected;
    } Tests[] =
    {
        { REG_BINARY, L"D:\\Raw", sizeof(L"D:\\Raw"), NULL },
        { REG_MULTI_SZ, L"D:\\Raw", sizeof(L"D:\\Raw"), NULL },
        { REG_EXPAND_SZ, L"D:\\Raw", sizeof(L"D:\\Raw") - 1, NULL },
        { REG_EXPAND_SZ, L"", 0, NULL },
        { REG_SZ, L"D:\\Raw", sizeof(L"D:\\Raw") - sizeof(WCHAR), L"D:\\Raw" },
        { REG_SZ, L"D:\\Raw\0x", sizeof(L"D:\\Raw\0x"), L"D:\\Raw" },
    };
    HKEY Key;
    LONG Error;
    ULONG i;

    Error = RegOpenKeyExW(UserKey, Folders, 0, KEY_SET_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "RegOpenKeyExW failed %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("raw %lu", i);
        Error = RegSetValueExW(Key, L"AppData", 0, Tests[i].Type, (const BYTE *)Tests[i].Data, Tests[i].Size);
        ok(Error == ERROR_SUCCESS, "RegSetValueExW failed %ld\n", Error);
        CheckVariable(hToken, FALSE, L"APPDATA", Tests[i].Expected ? Tests[i].Expected : Default);
        winetest_pop_context();
    }

    RegCloseKey(Key);
}

static
VOID
TestApplicationData(
    _In_ HANDLE hToken,
    _In_ HKEY UserKey,
    _In_ PCWSTR Directory)
{
    static SAVED_VALUE Saved[] =
    {
        { Folders, L"AppData" },
        { Folders, L"Local AppData" },
        { L"Environment", L"APPDATA" },
        { L"Environment", L"LntEnvBlock" },
    };
    WCHAR Roaming[MAX_PATH], Local[MAX_PATH];
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Saved); i++)
    {
        if (!SaveUserValue(UserKey, &Saved[i]))
            return;
    }

    _snwprintf(Roaming, ARRAYSIZE(Roaming), L"%ls\\AppData\\Roaming", Directory);
    _snwprintf(Local, ARRAYSIZE(Local), L"%ls\\AppData\\Local", Directory);

    CheckVariable(hToken, FALSE, L"APPDATA", Roaming);
    CheckVariable(hToken, FALSE, L"LOCALAPPDATA", Local);

    TestFolderValues(hToken, UserKey, Directory);
    TestRawValues(hToken, UserKey, Roaming);

    SetUserValue(UserKey, Folders, L"AppData", NULL, 0);
    SetUserValue(UserKey, Folders, L"Local AppData", NULL, 0);
    CheckVariable(hToken, FALSE, L"APPDATA", Roaming);
    CheckVariable(hToken, FALSE, L"LOCALAPPDATA", Local);

    SetUserValue(UserKey, L"Environment", L"LntEnvBlock", L"%APPDATA%\\x", REG_EXPAND_SZ);
    wcscat(Roaming, L"\\x");
    CheckVariable(hToken, FALSE, L"LntEnvBlock", Roaming);

    SetUserValue(UserKey, L"Environment", L"APPDATA", L"E:\\Own", REG_SZ);
    CheckVariable(hToken, FALSE, L"APPDATA", L"E:\\Own");

    for (i = 0; i < ARRAYSIZE(Saved); i++)
        RestoreUserValue(UserKey, &Saved[i]);
}

static
VOID
TestEnvironment(
    _In_ HANDLE hToken)
{
    PROFILEINFOW Profile = {sizeof(Profile)};
    WCHAR Directory[MAX_PATH];
    DWORD Length = ARRAYSIZE(Directory);
    PVOID Environment = NULL;
    PCWSTR Value;

    /* User-specific variables come only with the profile, but the block is made without it (CreateEnvironmentBlock) */
    ok(CreateEnvironmentBlock(&Environment, hToken, FALSE), "CreateEnvironmentBlock failed %lu\n", GetLastError());
    if (Environment != NULL)
    {
        ok(FindVariable(Environment, L"SystemRoot") != NULL, "SystemRoot is missing\n");
        DestroyEnvironmentBlock(Environment);
        Environment = NULL;
    }

    Profile.lpUserName = TEST_USER;
    Profile.dwFlags = PI_NOUI;
    if (!LoadUserProfileW(hToken, &Profile))
    {
        ok(FALSE, "LoadUserProfileW failed %lu\n", GetLastError());
        return;
    }

    ok(GetUserProfileDirectoryW(hToken, Directory, &Length), "GetUserProfileDirectoryW failed %lu\n", GetLastError());
    ok(CreateEnvironmentBlock(&Environment, hToken, FALSE), "CreateEnvironmentBlock failed %lu\n", GetLastError());
    if (Environment != NULL)
    {
        Value = FindVariable(Environment, L"USERPROFILE");
        ok(Value != NULL && _wcsicmp(Value, Directory) == 0, "USERPROFILE is %ls, expected %ls\n",
           Value ? Value : L"(none)", Directory);
        DestroyEnvironmentBlock(Environment);
    }
    TestApplicationData(hToken, Profile.hProfile, Directory);

    ok(UnloadUserProfile(hToken, Profile.hProfile), "UnloadUserProfile failed %lu\n", GetLastError());
}

static
VOID
DeleteTestProfile(
    _In_ HANDLE hToken)
{
    union
    {
        TOKEN_USER User;
        BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    } Identity;
    LPWSTR SidString = NULL;
    DWORD Length;

    if (GetTokenInformation(hToken, TokenUser, &Identity, sizeof(Identity), &Length) &&
        ConvertSidToStringSidW(Identity.User.User.Sid, &SidString))
    {
        DeleteProfileW(SidString, NULL, NULL);
        LocalFree(SidString);
    }
}

/* A block that could not be made is not handed back */
static
VOID
TestRefused(VOID)
{
    PVOID Environment = NULL;
    DWORD Error;
    BOOL Result;

    ok(CreateEnvironmentBlock(&Environment, NULL, FALSE), "CreateEnvironmentBlock failed %lu\n", GetLastError());
    if (Environment != NULL)
        DestroyEnvironmentBlock(Environment);
    Environment = NULL;

    if (!ImpersonateAnonymousToken(GetCurrentThread()))
    {
        skip("ImpersonateAnonymousToken failed %lu\n", GetLastError());
        return;
    }

    SetLastError(0xdeadbeef);
    Result = CreateEnvironmentBlock(&Environment, NULL, FALSE);
    Error = GetLastError();
    ok(RevertToSelf(), "RevertToSelf failed %lu\n", GetLastError());

    if (Result)
    {
        DestroyEnvironmentBlock(Environment);
        return;
    }

    ok(Environment == NULL, "the refused call left %p behind\n", Environment);
    ok(Error != 0xdeadbeef && Error != ERROR_SUCCESS, "the refused call set no error\n");
}

START_TEST(CreateEnvironmentBlock)
{
    USER_INFO_1 User = {0};
    HANDLE hToken = NULL;
    NET_API_STATUS Status;

    TestRefused();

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

    if (LogonUserW(TEST_USER, L".", TEST_PASSWORD, LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &hToken))
    {
        TestEnvironment(hToken);
        DeleteTestProfile(hToken);
        CloseHandle(hToken);
    }
    else
    {
        ok(FALSE, "LogonUserW failed %lu\n", GetLastError());
    }

    NetUserDel(NULL, TEST_USER);
}
