/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests who may read the keys of the SAM and SECURITY hives
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <sddl.h>

static const struct
{
    PCWSTR Name;
    BOOL UserReads;
} Keys[] =
{
    { L"SAM", TRUE },
    { L"SAM\\SAM", FALSE },
    { L"SAM\\SAM\\Domains", FALSE },
    { L"SAM\\SAM\\Domains\\Account", FALSE },
    { L"SAM\\SAM\\Domains\\Account\\Users", FALSE },
    { L"SAM\\SAM\\Domains\\Account\\Users\\000001F4", FALSE },
    { L"SAM\\SAM\\Domains\\Builtin", FALSE },
    { L"SECURITY", FALSE },
    { L"SECURITY\\Policy", FALSE },
};

static const WCHAR RestrictedDacl[] = L"D:(A;CI;KA;;;SY)(A;CI;RCWD;;;BA)";

static
HANDLE
StandardUserToken(VOID)
{
    SID_IDENTIFIER_AUTHORITY Nt = {SECURITY_NT_AUTHORITY};
    SID_AND_ATTRIBUTES Deny;
    HANDLE Process, Restricted = NULL, Impersonation = NULL;
    PSID Admins;

    if (!AllocateAndInitializeSid(&Nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &Admins))
        return NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &Process))
    {
        Deny.Sid = Admins;
        Deny.Attributes = 0;
        if (CreateRestrictedToken(Process, DISABLE_MAX_PRIVILEGE, 1, &Deny, 0, NULL, 0, NULL, &Restricted))
        {
            DuplicateTokenEx(Restricted, TOKEN_IMPERSONATE | TOKEN_QUERY, NULL, SecurityImpersonation,
                             TokenImpersonation, &Impersonation);
            CloseHandle(Restricted);
        }
        CloseHandle(Process);
    }
    FreeSid(Admins);
    return Impersonation;
}

START_TEST(SamHiveAccess)
{
    BYTE Buffer[4096];
    PWSTR Sddl;
    DWORD Length, Index;
    HANDLE Token;
    HKEY Key;
    LONG Error;

    for (Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        if (Keys[Index].UserReads)
            continue;
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Keys[Index].Name, 0, READ_CONTROL, &Key);
        ok(Error == ERROR_SUCCESS, "%ls: READ_CONTROL error %ld\n", Keys[Index].Name, Error);
        if (Error)
            continue;
        Length = sizeof(Buffer);
        Error = RegGetKeySecurity(Key, DACL_SECURITY_INFORMATION, Buffer, &Length);
        ok(Error == ERROR_SUCCESS, "%ls: RegGetKeySecurity error %ld\n", Keys[Index].Name, Error);
        if (!Error && ConvertSecurityDescriptorToStringSecurityDescriptorW(Buffer, SDDL_REVISION_1,
                                                                          DACL_SECURITY_INFORMATION, &Sddl, NULL))
        {
            ok(!wcscmp(Sddl, RestrictedDacl), "%ls: DACL %ls\n", Keys[Index].Name, Sddl);
            LocalFree(Sddl);
        }
        RegCloseKey(Key);
    }

    Token = StandardUserToken();
    ok(Token != NULL, "no standard user token, error %lu\n", GetLastError());
    if (!Token)
        return;
    ok(SetThreadToken(NULL, Token), "SetThreadToken failed with %lu\n", GetLastError());
    for (Index = 0; Index < ARRAYSIZE(Keys); Index++)
    {
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Keys[Index].Name, 0, KEY_READ, &Key);
        ok(Error == (Keys[Index].UserReads ? ERROR_SUCCESS : ERROR_ACCESS_DENIED),
           "%ls: user KEY_READ error %ld\n", Keys[Index].Name, Error);
        if (!Error)
            RegCloseKey(Key);
    }
    SetThreadToken(NULL, NULL);
    CloseHandle(Token);
}
