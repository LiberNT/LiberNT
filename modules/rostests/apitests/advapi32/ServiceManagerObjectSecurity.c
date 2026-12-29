/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Query and change the service control manager security descriptor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <aclapi.h>

#define ALL_BUT_SACL (OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION)

#define ALL_PARTS (ALL_BUT_SACL | SACL_SECURITY_INFORMATION)

static BOOL
EnablePrivilege(HANDLE Token, PCWSTR Name, PTOKEN_PRIVILEGES Previous)
{
    TOKEN_PRIVILEGES Privileges = { 1 };
    DWORD Size;

    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    return LookupPrivilegeValueW(NULL, Name, &Privileges.Privileges[0].Luid) &&
           AdjustTokenPrivileges(Token, FALSE, &Privileges, sizeof(*Previous), Previous, &Size) &&
           GetLastError() == ERROR_SUCCESS;
}

static PSECURITY_DESCRIPTOR
QueryDescriptor(SC_HANDLE Handle, SECURITY_INFORMATION Information)
{
    PSECURITY_DESCRIPTOR Descriptor;
    DWORD Needed = 0, Written = 0;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = QueryServiceObjectSecurity(Handle, Information, NULL, 0, &Needed);
    ok(!Result, "Information 0x%lx: the size query succeeded\n", Information);
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER,
       "Information 0x%lx: the size query gave error %lu\n", Information, GetLastError());
    ok(Needed >= sizeof(SECURITY_DESCRIPTOR_RELATIVE),
       "Information 0x%lx: %lu bytes needed\n", Information, Needed);
    if (Needed < sizeof(SECURITY_DESCRIPTOR_RELATIVE)) return NULL;

    Descriptor = LocalAlloc(LMEM_FIXED, Needed);
    ok(Descriptor != NULL, "Cannot allocate %lu bytes\n", Needed);
    if (!Descriptor) return NULL;

    SetLastError(0xdeadbeef);
    Result = QueryServiceObjectSecurity(Handle, Information, Descriptor, Needed - 1, &Written);
    ok(!Result, "Information 0x%lx: a buffer one byte short was filled\n", Information);
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER,
       "Information 0x%lx: a buffer one byte short gave error %lu\n", Information, GetLastError());
    ok(Written == Needed, "Information 0x%lx: %lu bytes needed, first %lu\n", Information, Written, Needed);

    Written = 0;
    Result = QueryServiceObjectSecurity(Handle, Information, Descriptor, Needed, &Written);
    ok(Result, "Information 0x%lx: error %lu\n", Information, GetLastError());
    if (!Result || !IsValidSecurityDescriptor(Descriptor))
    {
        ok(!Result, "Information 0x%lx: invalid descriptor\n", Information);
        LocalFree(Descriptor);
        return NULL;
    }
    ok(GetSecurityDescriptorLength(Descriptor) == Needed, "Information 0x%lx: length %lu, needed %lu\n",
       Information, GetSecurityDescriptorLength(Descriptor), Needed);
    ok((((PISECURITY_DESCRIPTOR_RELATIVE)Descriptor)->Control & SE_SELF_RELATIVE) != 0,
       "Information 0x%lx: absolute descriptor\n", Information);
    return Descriptor;
}

static VOID
CheckParts(SC_HANDLE Manager, SECURITY_INFORMATION Information)
{
    PSECURITY_DESCRIPTOR Descriptor = QueryDescriptor(Manager, Information);
    BOOL Present = FALSE, Defaulted;
    PSID Owner = NULL, Group = NULL;
    PACL Acl = NULL;

    if (!Descriptor) return;

    ok(GetSecurityDescriptorOwner(Descriptor, &Owner, &Defaulted), "0x%lx: no owner field\n", Information);
    ok((Owner != NULL) == !!(Information & OWNER_SECURITY_INFORMATION), "0x%lx: owner %p\n", Information, Owner);
    ok(!Owner || IsWellKnownSid(Owner, WinLocalSystemSid), "0x%lx: the owner is not the system\n", Information);

    ok(GetSecurityDescriptorGroup(Descriptor, &Group, &Defaulted), "0x%lx: no group field\n", Information);
    ok((Group != NULL) == !!(Information & GROUP_SECURITY_INFORMATION), "0x%lx: group %p\n", Information, Group);
    ok(!Group || IsWellKnownSid(Group, WinLocalSystemSid), "0x%lx: the group is not the system\n", Information);

    ok(GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted), "0x%lx: no DACL field\n", Information);
    ok(Present == !!(Information & DACL_SECURITY_INFORMATION), "0x%lx: DACL present %d\n", Information, Present);
    ok(!Present || Acl != NULL, "0x%lx: the DACL is NULL\n", Information);

    ok(GetSecurityDescriptorSacl(Descriptor, &Present, &Acl, &Defaulted), "0x%lx: no SACL field\n", Information);
    ok(Present == !!(Information & SACL_SECURITY_INFORMATION), "0x%lx: SACL present %d\n", Information, Present);
    ok(!Present || Acl != NULL, "0x%lx: the SACL is NULL\n", Information);
    LocalFree(Descriptor);
}

static VOID
CheckDacl(SC_HANDLE Manager)
{
    static const struct { WELL_KNOWN_SID_TYPE Type; ACCESS_MASK Mask; } Expected[] =
    {
        { WinAuthenticatedUserSid, SC_MANAGER_CONNECT },
        { WinInteractiveSid, READ_CONTROL | SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE |
                             SC_MANAGER_QUERY_LOCK_STATUS },
        { WinServiceSid, READ_CONTROL | SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE |
                         SC_MANAGER_QUERY_LOCK_STATUS },
        { WinLocalSystemSid, READ_CONTROL | SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE |
                             SC_MANAGER_QUERY_LOCK_STATUS | SC_MANAGER_MODIFY_BOOT_CONFIG },
        { WinBuiltinAdministratorsSid, SC_MANAGER_ALL_ACCESS },
        { WinBuiltinAnyPackageSid, SC_MANAGER_CONNECT },
    };
    PSECURITY_DESCRIPTOR Descriptor = QueryDescriptor(Manager, DACL_SECURITY_INFORMATION);
    BOOL Present = FALSE, Defaulted;
    ACCESS_ALLOWED_ACE *Ace;
    ACCESS_MASK Mask;
    PACL Acl = NULL;
    DWORD i, j;

    if (!Descriptor) return;

    if (GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted) && Present && Acl)
    {
        for (i = 0; i < ARRAYSIZE(Expected); i++)
        {
            for (Mask = 0, j = 0; j < Acl->AceCount; j++)
            {
                if (GetAce(Acl, j, (PVOID *)&Ace) && Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
                    IsWellKnownSid(&Ace->SidStart, Expected[i].Type))
                {
                    Mask |= Ace->Mask;
                }
            }
            ok(Mask == Expected[i].Mask, "Well-known SID %d: mask 0x%lx, expected 0x%lx\n",
               Expected[i].Type, Mask, Expected[i].Mask);
        }
    }
    LocalFree(Descriptor);
}

static VOID
CheckDenied(ACCESS_MASK Access, SECURITY_INFORMATION Information)
{
    BYTE Buffer[1024];
    DWORD Needed = 0;
    SC_HANDLE Manager = OpenSCManagerW(NULL, NULL, Access);

    ok(Manager != NULL, "Access 0x%lx: error %lu\n", Access, GetLastError());
    if (!Manager) return;

    SetLastError(0xdeadbeef);
    ok(!QueryServiceObjectSecurity(Manager, Information, (PSECURITY_DESCRIPTOR)Buffer, sizeof(Buffer), &Needed),
       "Access 0x%lx, information 0x%lx: succeeded\n", Access, Information);
    ok(GetLastError() == ERROR_ACCESS_DENIED,
       "Access 0x%lx, information 0x%lx: error %lu\n", Access, Information, GetLastError());
    CloseServiceHandle(Manager);
}

static VOID
CheckSecurityInfo(SC_HANDLE Manager)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    PACL Acl = NULL;
    DWORD Error;

    Error = GetSecurityInfo(Manager, SE_SERVICE, DACL_SECURITY_INFORMATION, NULL, NULL, &Acl, NULL, &Descriptor);
    ok(Error == ERROR_SUCCESS, "Error %lu\n", Error);
    ok(Descriptor != NULL && Acl != NULL, "Descriptor %p, DACL %p\n", Descriptor, Acl);
    if (Error == ERROR_SUCCESS) LocalFree(Descriptor);
}

static VOID
CheckBadBuffers(SC_HANDLE Handle)
{
    BYTE Buffer[1024];
    DWORD Needed = 0;

    SetLastError(0xdeadbeef);
    ok(!QueryServiceObjectSecurity(Handle, DACL_SECURITY_INFORMATION, NULL, sizeof(Buffer), &Needed),
       "Succeeded without a buffer\n");
    ok(GetLastError() == ERROR_INVALID_ADDRESS, "Error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!QueryServiceObjectSecurity(Handle, DACL_SECURITY_INFORMATION, (PSECURITY_DESCRIPTOR)Buffer,
                                   sizeof(Buffer), NULL),
       "Succeeded without a place for the size\n");
    ok(GetLastError() == ERROR_INVALID_ADDRESS, "Error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!QueryServiceObjectSecurity(Handle, DACL_SECURITY_INFORMATION, NULL, 0, NULL),
       "Succeeded without a buffer and a place for the size\n");
    ok(GetLastError() == ERROR_INVALID_ADDRESS, "Error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(!QueryServiceObjectSecurity(NULL, DACL_SECURITY_INFORMATION, NULL, 0, &Needed),
       "Succeeded without a handle\n");
    ok(GetLastError() == ERROR_INVALID_HANDLE, "Error %lu\n", GetLastError());
}

static VOID
CheckDescriptor(SC_HANDLE Manager, PSECURITY_DESCRIPTOR Expected)
{
    PSECURITY_DESCRIPTOR Actual = QueryDescriptor(Manager, ALL_PARTS);
    DWORD Size = GetSecurityDescriptorLength(Expected);

    ok(Actual && GetSecurityDescriptorLength(Actual) == Size && !memcmp(Actual, Expected, Size),
       "The manager descriptor differs\n");
    LocalFree(Actual);
}

static VOID
CheckStored(PSECURITY_DESCRIPTOR Expected)
{
    static const WCHAR Path[] = L"SYSTEM\\CurrentControlSet\\Control\\ServiceGroupOrder\\Security";
    DWORD Length = GetSecurityDescriptorLength(Expected), Size = Length, Type = 0;
    PBYTE Buffer = LocalAlloc(LMEM_FIXED, Size);
    LONG Error;
    HKEY Key;

    ok(Buffer != NULL, "Cannot allocate %lu bytes\n", Size);
    if (!Buffer) return;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "Open error %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegQueryValueExW(Key, L"Security", NULL, &Type, Buffer, &Size);
        ok(Error == ERROR_SUCCESS, "Query error %ld\n", Error);
        ok(Type == REG_BINARY && Size == Length, "Type %lu, size %lu, expected %lu\n", Type, Size, Length);
        ok(Error == ERROR_SUCCESS && Size == Length && !memcmp(Buffer, Expected, Length),
           "Registry data differs from the queried descriptor\n");
        RegCloseKey(Key);
    }
    LocalFree(Buffer);
}

static VOID
CheckRefused(SC_HANDLE Reader, SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Descriptor)
{
    SetLastError(0xdeadbeef);
    ok(!SetServiceObjectSecurity(Reader, Information, Descriptor), "Set 0x%lx succeeded\n", Information);
    ok(GetLastError() == ERROR_ACCESS_DENIED, "Set 0x%lx gave error %lu\n", Information, GetLastError());
}

static VOID
CheckChange(SC_HANDLE Manager, SC_HANDLE Reader, PSECURITY_DESCRIPTOR Original)
{
    EXPLICIT_ACCESSW Entries[2] = { 0 };
    BYTE Guests[SECURITY_MAX_SID_SIZE], World[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Guests), Error;
    PSECURITY_DESCRIPTOR Changed;
    BOOL Present, Defaulted, Result;
    SECURITY_DESCRIPTOR Absolute;
    PACL Acl, NewAcl = NULL;
    SC_HANDLE Other;
    ACCESS_MASK Mask = 0;

    Result = GetSecurityDescriptorDacl(Original, &Present, &Acl, &Defaulted) && Present && Acl &&
             CreateWellKnownSid(WinBuiltinGuestsSid, NULL, Guests, &Size);
    Size = sizeof(World);
    Result = Result && CreateWellKnownSid(WinWorldSid, NULL, World, &Size);
    ok(Result, "Cannot prepare ACL, error %lu\n", GetLastError());
    if (!Result) return;

    Entries[0].grfAccessPermissions = SC_MANAGER_LOCK;
    Entries[0].grfAccessMode = DENY_ACCESS;
    BuildTrusteeWithSidW(&Entries[0].Trustee, World);
    Entries[1].grfAccessPermissions = SC_MANAGER_CONNECT;
    Entries[1].grfAccessMode = GRANT_ACCESS;
    BuildTrusteeWithSidW(&Entries[1].Trustee, Guests);
    Error = SetEntriesInAclW(ARRAYSIZE(Entries), Entries, Acl, &NewAcl);
    ok(Error == ERROR_SUCCESS, "SetEntriesInAclW error %lu\n", Error);
    if (Error != ERROR_SUCCESS) return;

    Result = InitializeSecurityDescriptor(&Absolute, SECURITY_DESCRIPTOR_REVISION) &&
             SetSecurityDescriptorDacl(&Absolute, TRUE, NewAcl, FALSE);
    ok(Result, "Cannot prepare descriptor, error %lu\n", GetLastError());
    if (Result)
    {
        CheckRefused(Reader, DACL_SECURITY_INFORMATION, &Absolute);
        CheckDescriptor(Manager, Original);
        Result = SetServiceObjectSecurity(Manager, DACL_SECURITY_INFORMATION, &Absolute);
        ok(Result, "Set DACL error %lu\n", GetLastError());
        if (Result)
        {
            Other = OpenSCManagerW(NULL, NULL, SC_MANAGER_LOCK);
            Error = GetLastError();
            ok(!Other && Error == ERROR_ACCESS_DENIED, "New lock handle %p, error %lu\n", Other, Error);
            if (Other) CloseServiceHandle(Other);

            Changed = QueryDescriptor(Manager, ALL_PARTS);
            if (Changed)
            {
                CheckStored(Changed);
                LocalFree(Changed);
            }
            Changed = QueryDescriptor(Reader, DACL_SECURITY_INFORMATION);
            if (Changed)
            {
                Result = GetSecurityDescriptorDacl(Changed, &Present, &Acl, &Defaulted);
                ok(Result && Present && Acl, "The second handle lost the DACL\n");
                if (Result && Present && Acl)
                {
                    Error = GetEffectiveRightsFromAclW(Acl, &Entries[1].Trustee, &Mask);
                    ok(Error == ERROR_SUCCESS && (Mask & SC_MANAGER_CONNECT), "Error %lu, mask 0x%lx\n", Error, Mask);
                    ok(Acl->AclSize == NewAcl->AclSize && !memcmp(Acl, NewAcl, Acl->AclSize),
                       "The second handle did not see the new ACL\n");
                }
                LocalFree(Changed);
            }
        }
        ok(SetServiceObjectSecurity(Manager, DACL_SECURITY_INFORMATION, Original),
           "Cannot restore the DACL, error %lu\n", GetLastError());
        CheckDescriptor(Manager, Original);
        CheckStored(Original);
        Other = OpenSCManagerW(NULL, NULL, SC_MANAGER_LOCK);
        ok(Other != NULL, "Restored lock access error %lu\n", GetLastError());
        if (Other) CloseServiceHandle(Other);
    }
    LocalFree(NewAcl);
}

static VOID
CheckWrites(SC_HANDLE Reader, BOOL RestorePrivilege)
{
    static const SECURITY_INFORMATION Parts[] =
    {
        OWNER_SECURITY_INFORMATION, GROUP_SECURITY_INFORMATION, SACL_SECURITY_INFORMATION
    };
    PSECURITY_DESCRIPTOR Original;
    SC_HANDLE Manager;
    DWORD i;

    Manager = OpenSCManagerW(NULL, NULL, READ_CONTROL | WRITE_DAC | WRITE_OWNER | ACCESS_SYSTEM_SECURITY | SC_MANAGER_LOCK);
    ok(Manager != NULL, "Open error %lu\n", GetLastError());
    if (!Manager) return;

    CheckParts(Manager, SACL_SECURITY_INFORMATION);
    Original = QueryDescriptor(Manager, ALL_PARTS);
    if (Original)
    {
        for (i = 0; i < ARRAYSIZE(Parts); ++i)
        {
            CheckRefused(Reader, Parts[i], Original);
            if (Parts[i] == OWNER_SECURITY_INFORMATION && !RestorePrivilege)
            {
                skip("No restore privilege for the original system owner\n");
                continue;
            }
            ok(SetServiceObjectSecurity(Manager, Parts[i], Original),
               "Setting 0x%lx alone gave error %lu\n", Parts[i], GetLastError());
            CheckDescriptor(Manager, Original);
        }
        CheckChange(Manager, Reader, Original);
        LocalFree(Original);
    }
    CloseServiceHandle(Manager);
}

START_TEST(ServiceManagerObjectSecurity)
{
    static const SECURITY_INFORMATION Parts[] =
    {
        OWNER_SECURITY_INFORMATION, GROUP_SECURITY_INFORMATION, DACL_SECURITY_INFORMATION, ALL_BUT_SACL
    };
    TOKEN_PRIVILEGES Security, Restore;
    SC_HANDLE Manager;
    HANDLE Token;
    BOOL Enabled;
    DWORD i;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | READ_CONTROL);
    ok(Manager != NULL, "Open error %lu\n", GetLastError());
    if (!Manager) return;

    for (i = 0; i < ARRAYSIZE(Parts); ++i)
    {
        CheckParts(Manager, Parts[i]);
        CheckDenied(SC_MANAGER_CONNECT, Parts[i]);
    }
    CheckDenied(READ_CONTROL, SACL_SECURITY_INFORMATION);
    CheckDacl(Manager);
    CheckBadBuffers(Manager);
    CheckSecurityInfo(Manager);

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &Token))
    {
        if (EnablePrivilege(Token, L"SeSecurityPrivilege", &Security))
        {
            Enabled = EnablePrivilege(Token, L"SeRestorePrivilege", &Restore);
            CheckWrites(Manager, Enabled);
            if (Enabled)
                ok(AdjustTokenPrivileges(Token, FALSE, &Restore, 0, NULL, NULL), "Error %lu\n", GetLastError());
            ok(AdjustTokenPrivileges(Token, FALSE, &Security, 0, NULL, NULL), "Error %lu\n", GetLastError());
        }
        else
            skip("No security privilege\n");
        CloseHandle(Token);
    }
    else
        skip("Cannot open process token, error %lu\n", GetLastError());
    CloseServiceHandle(Manager);
}
