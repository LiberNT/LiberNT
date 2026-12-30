/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the registry views with an account that cannot write to the parent keys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <sddl.h>

#define TEST_KEY L"SOFTWARE\\LiberNT limited view test"

static
HANDLE
CreateLimitedToken(VOID)
{
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Sid);
    SID_AND_ATTRIBUTES Disabled = { Sid };
    HANDLE Process, Limited = NULL, Token = NULL;

    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Sid, &Size) ||
        !OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Process))
        return NULL;
    if (CreateRestrictedToken(Process, DISABLE_MAX_PRIVILEGE, 1, &Disabled, 0, NULL, 0, NULL, &Limited))
    {
        DuplicateTokenEx(Limited, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &Token);
        CloseHandle(Limited);
    }
    CloseHandle(Process);
    return Token;
}

static
LONG
CreateProtectedKey(LPCWSTR Name, LPCWSTR Rights, REGSAM View)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };
    HKEY Key;
    LONG Error;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Rights, SDDL_REVISION_1,
                                                              &Attributes.lpSecurityDescriptor, NULL))
        return GetLastError();
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Name, 0, NULL, 0, KEY_READ | View, &Attributes, &Key, NULL);
    if (!Error)
        RegCloseKey(Key);
    LocalFree(Attributes.lpSecurityDescriptor);
    return Error;
}

static
LONG
MarkView(REGSAM View)
{
    HKEY Key;
    LONG Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY L"\\Parent\\Open", 0, KEY_SET_VALUE | View, &Key);

    if (Error)
        return Error;
    Error = RegSetValueExW(Key, L"View", 0, REG_DWORD, (const BYTE *)&View, sizeof(View));
    RegCloseKey(Key);
    return Error;
}

static
VOID
CheckRelative(HANDLE Token)
{
    static const REGSAM Views[] = { KEY_WOW64_64KEY, KEY_WOW64_32KEY };
    static const REGSAM Rights[] = { KEY_READ, KEY_READ | KEY_WRITE, KEY_ALL_ACCESS };
    static const LPCWSTR Roots[] = { TEST_KEY, TEST_KEY L"\\Parent" };
    static const LPCWSTR Names[] = { L"Parent\\Open", L"Open" };
    DWORD i, View, Size;
    HKEY Root, Key;
    LONG Error;

    if (!SetThreadToken(NULL, Token))
    {
        ok(FALSE, "Got error %lu\n", GetLastError());
        return;
    }
    for (i = 0; i < ARRAYSIZE(Roots) * ARRAYSIZE(Views) * ARRAYSIZE(Rights); i++)
    {
        REGSAM Asked = Views[i / 2 % 2], Access = Rights[i / 4];

        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Roots[i % 2], 0, KEY_READ | KEY_WOW64_64KEY, &Root);
        ok(Error == ERROR_SUCCESS, "Case %lu: root returned %ld\n", i, Error);
        if (Error)
            continue;
        Error = RegOpenKeyExW(Root, Names[i % 2], 0, Access | Asked, &Key);
        ok(Error == ERROR_SUCCESS, "Case %lu: open returned %ld\n", i, Error);
        if (!Error)
        {
            View = 0;
            Size = sizeof(View);
            Error = RegQueryValueExW(Key, L"View", NULL, NULL, (BYTE *)&View, &Size);
            ok(Error == ERROR_SUCCESS && View == Asked, "Case %lu: error %ld, view %#lx\n", i, Error, View);
            RegCloseKey(Key);
        }
        RegCloseKey(Root);
    }
    Error = RegDeleteKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY L"\\Parent\\Open\\New\\Newer", KEY_WOW64_32KEY, 0);
    ok(Error == ERROR_SUCCESS, "Delete returned %ld\n", Error);
    Error = RegDeleteKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY L"\\Parent\\Open", KEY_WOW64_32KEY, 0);
    ok(Error == ERROR_ACCESS_DENIED, "Delete with a subkey returned %ld\n", Error);
    RevertToSelf();
}

static
VOID
CheckView(HANDLE Token, REGSAM View)
{
    static const struct
    {
        LPCWSTR Name;
        REGSAM Access;
        LONG OpenError;
        LONG CreateError;
    } Cases[] =
    {
        { TEST_KEY, KEY_READ, ERROR_SUCCESS, ERROR_SUCCESS },
        { TEST_KEY, KEY_WRITE, ERROR_ACCESS_DENIED, ERROR_ACCESS_DENIED },
        { TEST_KEY L"\\Parent\\Open", KEY_READ, ERROR_SUCCESS, ERROR_SUCCESS },
        { TEST_KEY L"\\Parent\\Open", KEY_WRITE, ERROR_SUCCESS, ERROR_SUCCESS },
        { TEST_KEY L"\\Parent\\Open", KEY_SET_VALUE, ERROR_SUCCESS, ERROR_SUCCESS },
        { TEST_KEY L"\\Parent\\Open", KEY_ALL_ACCESS, ERROR_SUCCESS, ERROR_SUCCESS },
        { TEST_KEY L"\\Parent\\Missing", KEY_READ, ERROR_FILE_NOT_FOUND, ERROR_ACCESS_DENIED },
        { TEST_KEY L"\\Parent\\Missing", KEY_WRITE, ERROR_FILE_NOT_FOUND, ERROR_ACCESS_DENIED },
        { TEST_KEY L"\\Missing\\Missing", KEY_WRITE, ERROR_FILE_NOT_FOUND, ERROR_ACCESS_DENIED },
        { TEST_KEY L"\\Parent\\Open\\New\\Newer", KEY_WRITE, ERROR_FILE_NOT_FOUND, ERROR_SUCCESS },
    };
    HKEY Key;
    LONG Error;
    DWORD i;

    if (CreateProtectedKey(TEST_KEY, L"D:P(A;;KA;;;BA)(A;;KA;;;SY)(A;;KR;;;WD)", View) ||
        CreateProtectedKey(TEST_KEY L"\\Parent", L"D:P(A;;KA;;;BA)(A;;KA;;;SY)(A;;KR;;;WD)", View) ||
        CreateProtectedKey(TEST_KEY L"\\Parent\\Open", L"D:P(A;CI;KA;;;WD)", View) ||
        MarkView(View))
    {
        ok(FALSE, "View %#lx: could not create the keys\n", View);
        return;
    }
    if (!SetThreadToken(NULL, Token))
    {
        ok(FALSE, "Got error %lu\n", GetLastError());
        return;
    }
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Cases[i].Name, 0, Cases[i].Access | View, &Key);
        if (!Error)
            RegCloseKey(Key);
        ok(Error == Cases[i].OpenError, "View %#lx, case %lu: open returned %ld\n", View, i, Error);
        Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Cases[i].Name, 0, NULL, 0, Cases[i].Access | View, NULL, &Key,
                                NULL);
        if (!Error)
            RegCloseKey(Key);
        ok(Error == Cases[i].CreateError, "View %#lx, case %lu: create returned %ld\n", View, i, Error);
    }
    RevertToSelf();
}

static
VOID
DeleteKeys(REGSAM View)
{
    static const LPCWSTR Names[] =
    {
        TEST_KEY L"\\Parent\\Open\\New\\Newer", TEST_KEY L"\\Parent\\Open\\New", TEST_KEY L"\\Parent\\Open",
        TEST_KEY L"\\Parent\\Missing", TEST_KEY L"\\Parent", TEST_KEY,
    };
    DWORD i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, Names[i], View, 0);
}

START_TEST(RegLimitedView)
{
    HANDLE Token = CreateLimitedToken();

    ok(Token != NULL, "Got error %lu\n", GetLastError());
    if (!Token)
        return;
    CheckView(Token, KEY_WOW64_64KEY);
    CheckView(Token, KEY_WOW64_32KEY);
    CheckRelative(Token);
    DeleteKeys(KEY_WOW64_64KEY);
    DeleteKeys(KEY_WOW64_32KEY);
    CloseHandle(Token);
}
