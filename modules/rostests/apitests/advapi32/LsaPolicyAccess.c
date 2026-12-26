/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the access checks of LSA policy handles
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <ntsecapi.h>
#include <sddl.h>

static
NTSTATUS
OpenPolicy(ACCESS_MASK Access, LSA_HANDLE *Handle)
{
    LSA_OBJECT_ATTRIBUTES Attributes = { 0 };

    *Handle = NULL;
    return LsaOpenPolicy(NULL, &Attributes, Access, Handle);
}

static
VOID
TestOpen(VOID)
{
    static const ACCESS_MASK Granted[] = {
        POLICY_VIEW_LOCAL_INFORMATION, POLICY_LOOKUP_NAMES, READ_CONTROL, MAXIMUM_ALLOWED, GENERIC_EXECUTE,
        POLICY_VIEW_LOCAL_INFORMATION | POLICY_LOOKUP_NAMES | READ_CONTROL
    };
    static const ACCESS_MASK Denied[] = {
        POLICY_VIEW_AUDIT_INFORMATION, POLICY_GET_PRIVATE_INFORMATION, POLICY_CREATE_ACCOUNT,
        POLICY_CREATE_SECRET, POLICY_CREATE_PRIVILEGE, POLICY_SET_DEFAULT_QUOTA_LIMITS,
        POLICY_SET_AUDIT_REQUIREMENTS, POLICY_AUDIT_LOG_ADMIN, POLICY_SERVER_ADMIN, POLICY_NOTIFICATION,
        DELETE, WRITE_DAC, WRITE_OWNER, GENERIC_READ, GENERIC_WRITE, POLICY_ALL_ACCESS,
        POLICY_LOOKUP_NAMES | POLICY_CREATE_ACCOUNT
    };
    LSA_HANDLE Handle;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Granted); Index++)
    {
        Status = OpenPolicy(Granted[Index], &Handle);
        ok(Status == STATUS_SUCCESS, "Opening with 0x%lx returned 0x%lx\n", Granted[Index], Status);
        if (NT_SUCCESS(Status))
            LsaClose(Handle);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Denied); Index++)
    {
        Status = OpenPolicy(Denied[Index], &Handle);
        ok(Status == STATUS_ACCESS_DENIED, "Opening with 0x%lx returned 0x%lx\n", Denied[Index], Status);
        if (NT_SUCCESS(Status))
            LsaClose(Handle);
    }
}

static
VOID
RestoreRight(HANDLE Restricted, PSID Sid, PLSA_UNICODE_STRING Right)
{
    LSA_HANDLE Self;

    RevertToSelf();
    if (NT_SUCCESS(OpenPolicy(POLICY_LOOKUP_NAMES | POLICY_CREATE_ACCOUNT, &Self)))
    {
        LsaAddAccountRights(Self, Sid, Right, 1);
        LsaClose(Self);
    }
    ok(ImpersonateLoggedOnUser(Restricted), "ImpersonateLoggedOnUser failed with %lu\n", GetLastError());
}

static
VOID
TestHandle(HANDLE Restricted, ACCESS_MASK Access)
{
    LSA_UNICODE_STRING Right, Name;
    PLSA_UNICODE_STRING Data, Rights;
    PSID Unknown = NULL, Admins = NULL;
    LSA_HANDLE Handle;
    NTSTATUS Status;
    ULONG Count;

    Status = OpenPolicy(Access, &Handle);
    ok(Status == STATUS_SUCCESS, "Opening with 0x%lx returned 0x%lx\n", Access, Status);
    if (!NT_SUCCESS(Status))
        return;

    ok(ConvertStringSidToSidW(L"S-1-5-21-1-2-3-4242", &Unknown), "ConvertStringSidToSid failed\n");
    ok(ConvertStringSidToSidW(L"S-1-5-32-544", &Admins), "ConvertStringSidToSid failed\n");

    RtlInitUnicodeString((PUNICODE_STRING)&Right, L"SeDebugPrivilege");
    Status = LsaAddAccountRights(Handle, Unknown, &Right, 1);
    ok(Status == STATUS_ACCESS_DENIED, "0x%lx: adding a right to a new account returned 0x%lx\n", Access, Status);
    if (NT_SUCCESS(Status))
        LsaRemoveAccountRights(Handle, Unknown, TRUE, NULL, 0);

    RtlInitUnicodeString((PUNICODE_STRING)&Right, L"SeTimeZonePrivilege");
    Status = LsaAddAccountRights(Handle, Admins, &Right, 1);
    ok(Status == STATUS_ACCESS_DENIED, "0x%lx: adding a right to Administrators returned 0x%lx\n", Access, Status);

    RtlInitUnicodeString((PUNICODE_STRING)&Right, L"SeNetworkLogonRight");
    Status = LsaRemoveAccountRights(Handle, Admins, FALSE, &Right, 1);
    ok(Status == STATUS_ACCESS_DENIED, "0x%lx: removing a right from Administrators returned 0x%lx\n",
       Access, Status);
    if (NT_SUCCESS(Status))
        RestoreRight(Restricted, Admins, &Right);

    Status = LsaRemoveAccountRights(Handle, Admins, TRUE, NULL, 0);
    ok(Status == STATUS_ACCESS_DENIED, "0x%lx: removing every right from Administrators returned 0x%lx\n",
       Access, Status);

    Status = LsaRemoveAccountRights(Handle, Admins, FALSE, NULL, 0);
    ok(Status == STATUS_ACCESS_DENIED, "0x%lx: removing no right from Administrators returned 0x%lx\n",
       Access, Status);

    Rights = NULL;
    Status = LsaEnumerateAccountRights(Handle, Admins, &Rights, &Count);
    ok(Status == STATUS_ACCESS_DENIED, "0x%lx: enumerating the rights of Administrators returned 0x%lx\n",
       Access, Status);
    if (Rights)
        LsaFreeMemory(Rights);

    RtlInitUnicodeString((PUNICODE_STRING)&Name, L"DefaultPassword");
    Data = NULL;
    Status = LsaRetrievePrivateData(Handle, &Name, &Data);
    ok(Status == STATUS_ACCESS_DENIED, "0x%lx: retrieving private data returned 0x%lx\n", Access, Status);
    if (Data)
        LsaFreeMemory(Data);

    LocalFree(Admins);
    LocalFree(Unknown);
    LsaClose(Handle);
}

START_TEST(LsaPolicyAccess)
{
    SID_IDENTIFIER_AUTHORITY NtAuthority = { SECURITY_NT_AUTHORITY };
    SID_AND_ATTRIBUTES Disable;
    HANDLE Process, Restricted;
    PSID Admins = NULL;

    ok(AllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                0, 0, 0, 0, 0, 0, &Admins), "AllocateAndInitializeSid failed\n");
    Disable.Sid = Admins;
    Disable.Attributes = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Process))
    {
        ok(FALSE, "OpenProcessToken failed with %lu\n", GetLastError());
        FreeSid(Admins);
        return;
    }
    if (!CreateRestrictedToken(Process, DISABLE_MAX_PRIVILEGE, 1, &Disable, 0, NULL, 0, NULL, &Restricted))
    {
        ok(FALSE, "CreateRestrictedToken failed with %lu\n", GetLastError());
        CloseHandle(Process);
        FreeSid(Admins);
        return;
    }

    if (ImpersonateLoggedOnUser(Restricted))
    {
        TestOpen();
        TestHandle(Restricted, POLICY_LOOKUP_NAMES);
        TestHandle(Restricted, MAXIMUM_ALLOWED);
        RevertToSelf();
    }
    else
    {
        ok(FALSE, "ImpersonateLoggedOnUser failed with %lu\n", GetLastError());
    }

    CloseHandle(Restricted);
    CloseHandle(Process);
    FreeSid(Admins);
}
