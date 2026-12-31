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

typedef struct _SAVED_KEY
{
    struct _SAVED_KEY *Next;
    HKEY Key;
    DWORD Length;
    PSECURITY_DESCRIPTOR Descriptor;
    PSECURITY_DESCRIPTOR Current;
} SAVED_KEY, *PSAVED_KEY;

static DWORD SaveSecurity(HKEY Parent, PCWSTR Name, PSAVED_KEY *List)
{
    DWORD Error, Length = 0, i;
    PSAVED_KEY Saved;
    WCHAR Child[256];
    HKEY Key;

    Error = RegOpenKeyExW(Parent, Name, REG_OPTION_OPEN_LINK, KEY_READ | WRITE_DAC, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Key == HKEY_PERFORMANCE_TEXT || Key == HKEY_PERFORMANCE_NLSTEXT)
        return ERROR_SUCCESS;
    RegGetKeySecurity(Key, DACL_SECURITY_INFORMATION, NULL, &Length);
    Saved = LocalAlloc(LPTR, sizeof(*Saved) + 2 * (SIZE_T)Length);
    if (!Saved)
    {
        RegCloseKey(Key);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    Saved->Next = *List;
    Saved->Key = Key;
    Saved->Length = Length;
    Saved->Descriptor = Saved + 1;
    Saved->Current = (PBYTE)Saved->Descriptor + Length;
    *List = Saved;

    Error = RegGetKeySecurity(Key, DACL_SECURITY_INFORMATION, Saved->Descriptor, &Saved->Length);
    for (i = 0; Error == ERROR_SUCCESS; i++)
    {
        Length = ARRAYSIZE(Child);
        Error = RegEnumKeyExW(Key, i, Child, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_NO_MORE_ITEMS)
            return ERROR_SUCCESS;
        if (Error == ERROR_SUCCESS)
            Error = SaveSecurity(Key, Child, List);
    }
    return Error;
}

static ULONG RestoreSecurity(PSAVED_KEY Saved)
{
    PISECURITY_DESCRIPTOR Descriptor;
    SECURITY_DESCRIPTOR_CONTROL Control;
    ULONG Different = 0;
    DWORD Length;

    for (; Saved; Saved = Saved->Next)
    {
        Descriptor = Saved->Descriptor;
        Control = Descriptor->Control;
        if (Control & SE_DACL_AUTO_INHERITED)
            Descriptor->Control |= SE_DACL_AUTO_INHERIT_REQ;
        RegSetKeySecurity(Saved->Key, DACL_SECURITY_INFORMATION, Descriptor);
        Descriptor->Control = Control;
        Length = Saved->Length;
        if (RegGetKeySecurity(Saved->Key, DACL_SECURITY_INFORMATION, Saved->Current, &Length) != ERROR_SUCCESS ||
            Length != Saved->Length || memcmp(Saved->Current, Descriptor, Length))
            Different++;
    }
    return Different;
}

static VOID FreeSecurity(PSAVED_KEY Saved)
{
    PSAVED_KEY Next;

    for (; Saved; Saved = Next)
    {
        Next = Saved->Next;
        RegCloseKey(Saved->Key);
        LocalFree(Saved);
    }
}

START_TEST(PerflibSecurity)
{
    SECURITY_INFORMATION Information = DACL_SECURITY_INFORMATION;
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    SECURITY_DESCRIPTOR_CONTROL Control;
    EXPLICIT_ACCESSW Access = { KEY_READ, GRANT_ACCESS, CONTAINER_INHERIT_ACE };
    DWORD Error, Revision, Disposition, Size = sizeof(GuestsSid);
    PACL OldAcl, NewAcl = NULL;
    PSAVED_KEY Saved = NULL;
    HKEY Key, Child;
    ULONG Different;
    BOOL Ret;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, PERFLIB, 0, KEY_READ | KEY_CREATE_SUB_KEY | WRITE_DAC, &Key);
    if (Error == ERROR_ACCESS_DENIED)
    {
        skip("Administrator rights are needed\n");
        return;
    }
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    Error = GetSecurityInfo(Key, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, NULL, NULL, &OldAcl, NULL, &Descriptor);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    if (!OldAcl)
    {
        skip("Perflib has no access list\n");
        goto Cleanup;
    }
    Ret = GetSecurityDescriptorControl(Descriptor, &Control, &Revision);
    ok(Ret, "error %lu\n", GetLastError());
    if (!Ret)
        goto Cleanup;
    Information |= (Control & SE_DACL_PROTECTED) ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION;
    Ret = CreateWellKnownSid(WinBuiltinGuestsSid, NULL, GuestsSid, &Size);
    ok(Ret, "error %lu\n", GetLastError());
    if (!Ret)
        goto Cleanup;
    BuildTrusteeWithSidW(&Access.Trustee, GuestsSid);
    Error = SetEntriesInAclW(1, &Access, OldAcl, &NewAcl);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    Error = SaveSecurity(HKEY_LOCAL_MACHINE, PERFLIB, &Saved);
    if (Error == ERROR_ACCESS_DENIED)
    {
        skip("The security of a subkey cannot be saved\n");
        goto Cleanup;
    }
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    Error = RegCreateKeyExW(Key, CHILD, 0, NULL, REG_OPTION_VOLATILE, KEY_READ, NULL, &Child, &Disposition);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        goto Cleanup;
    ok(Disposition == REG_CREATED_NEW_KEY, "the key exists already\n");
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(Child);
        goto Cleanup;
    }
    Ret = InheritsGuests(Child);
    ok(!Ret, "the entry is there already\n");
    if (Ret)
        goto Delete;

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

    Different = RestoreSecurity(Saved);
    ok(Different == 0, "%lu keys have another security\n", Different);

Delete:
    RegCloseKey(Child);
    Error = RegDeleteKeyW(Key, CHILD);
    ok(Error == ERROR_SUCCESS, "error %lu\n", Error);

Cleanup:
    FreeSecurity(Saved);
    LocalFree(NewAcl);
    LocalFree(Descriptor);
    RegCloseKey(Key);
}
