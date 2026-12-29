/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test setting the access list of the Perflib key, two subkeys of which open as predefined handles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <aclapi.h>

#define PERFLIB L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Perflib"
#define PERFLIB_NAME L"MACHINE\\" PERFLIB
/* Sorts after 009 and CurrentLanguage */
#define CHILD L"LiberNTPerflibSecurity"

static BYTE GuestsSid[SECURITY_MAX_SID_SIZE];
static ULONG Refused;

static BOOL InheritsGuests(HKEY Key)
{
    PSECURITY_DESCRIPTOR Descriptor;
    PACCESS_ALLOWED_ACE Ace;
    BOOL Found = FALSE;
    DWORD Error, i;
    PACL Acl;

    Error = GetSecurityInfo(Key, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, &Acl, NULL, &Descriptor);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    for (i = 0; Acl && GetAce(Acl, i, (PVOID *)&Ace); i++)
    {
        if (Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && (Ace->Header.AceFlags & INHERITED_ACE) &&
            EqualSid(&Ace->SidStart, GuestsSid))
            Found = TRUE;
    }
    LocalFree(Descriptor);
    return Found;
}

static VOID WINAPI Progress(LPWSTR Name, DWORD Status, PPROG_INVOKE_SETTING Setting, PVOID Args, BOOL Set)
{
    PCWSTR Last = wcsrchr(Name, L'\\');

    if (Status == ERROR_SUCCESS)
        return;
    ok(Last && (!_wcsicmp(Last, L"\\009") || !_wcsicmp(Last, L"\\CurrentLanguage")), "%s failed\n", wine_dbgstr_w(Name));
    ok(Status == ERROR_INVALID_HANDLE, "error %lu\n", Status);
    ok(!Set, "the security was set\n");
    Refused++;
}

START_TEST(PerflibSecurity)
{
    SECURITY_INFORMATION Information = DACL_SECURITY_INFORMATION;
    PSECURITY_DESCRIPTOR Descriptor;
    SECURITY_DESCRIPTOR_CONTROL Control;
    EXPLICIT_ACCESSW Access = { KEY_READ, GRANT_ACCESS, CONTAINER_INHERIT_ACE };
    DWORD Error, Revision, Size = sizeof(GuestsSid);
    PACL OldAcl, NewAcl;
    HKEY Key, Child;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, PERFLIB, 0, KEY_READ | KEY_CREATE_SUB_KEY | WRITE_DAC, &Key);
    if (Error == ERROR_ACCESS_DENIED)
    {
        skip("Administrator rights are needed\n");
        return;
    }
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = RegCreateKeyExW(Key, CHILD, 0, NULL, REG_OPTION_VOLATILE, KEY_READ, NULL, &Child, NULL);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        RegCloseKey(Key);
        return;
    }

    Error = GetSecurityInfo(Key, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, &OldAcl, NULL, &Descriptor);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    ok(GetSecurityDescriptorControl(Descriptor, &Control, &Revision), "error %lu\n", GetLastError());
    Information |= (Control & SE_DACL_PROTECTED) ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION;
    ok(CreateWellKnownSid(WinBuiltinGuestsSid, NULL, GuestsSid, &Size), "error %lu\n", GetLastError());
    BuildTrusteeWithSidW(&Access.Trustee, GuestsSid);
    Error = SetEntriesInAclW(1, &Access, OldAcl, &NewAcl);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    ok(!InheritsGuests(Child), "the entry is there already\n");

    Error = SetSecurityInfo(Key, SE_REGISTRY_KEY, Information, NULL, NULL, NewAcl, NULL);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    ok(InheritsGuests(Child), "the entry was not inherited\n");

    Error = SetNamedSecurityInfoW((PWSTR)PERFLIB_NAME, SE_REGISTRY_KEY, Information, NULL, NULL, OldAcl, NULL);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    ok(!InheritsGuests(Child), "the entry stays\n");

    Error = TreeSetNamedSecurityInfoW((PWSTR)PERFLIB_NAME, SE_REGISTRY_KEY, Information, NULL, NULL, NewAcl, NULL,
                                      TREE_SEC_INFO_SET, Progress, ProgressInvokeEveryObject, NULL);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    ok(Refused == 2, "%lu keys were refused\n", Refused);
    ok(InheritsGuests(Child), "the entry was not inherited\n");

    SetSecurityInfo(Key, SE_REGISTRY_KEY, Information, NULL, NULL, OldAcl, NULL);
    Error = RegSetKeySecurity(Key, DACL_SECURITY_INFORMATION, Descriptor);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    RegCloseKey(Child);
    Error = RegDeleteKeyW(Key, CHILD);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    LocalFree(NewAcl);
    LocalFree(Descriptor);
    RegCloseKey(Key);
}
