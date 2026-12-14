/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for adding and removing the privileges of an LSA account
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <ntsecapi.h>
#include <sddl.h>

static const PCWSTR TestPrivileges[] = {
    L"SeShutdownPrivilege",
    L"SeChangeNotifyPrivilege",
    L"SeTimeZonePrivilege",
    L"SeUndockPrivilege"
};

static
VOID
RemoveExistingRights(LSA_HANDLE Policy, PSID Sid)
{
    PLSA_UNICODE_STRING Rights = NULL;
    ULONG Count = 0;
    NTSTATUS Status;

    Status = LsaEnumerateAccountRights(Policy, Sid, &Rights, &Count);
    if (NT_SUCCESS(Status) && Count != 0)
        LsaRemoveAccountRights(Policy, Sid, FALSE, Rights, Count);
    if (Rights)
        LsaFreeMemory(Rights);
}

static
VOID
CheckRights(LSA_HANDLE Policy, PSID Sid, const BOOLEAN *Expected, PCSTR Step)
{
    PLSA_UNICODE_STRING Rights = NULL;
    BOOLEAN Found[RTL_NUMBER_OF(TestPrivileges)] = { FALSE };
    ULONG Count = 0, ExpectedCount = 0, Index, Entry;
    UNICODE_STRING Name;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(TestPrivileges); Index++)
    {
        if (Expected[Index])
            ExpectedCount++;
    }

    Status = LsaEnumerateAccountRights(Policy, Sid, &Rights, &Count);
    ok(Status == STATUS_SUCCESS, "%s: LsaEnumerateAccountRights returned 0x%lx\n", Step, Status);
    if (!NT_SUCCESS(Status))
        return;

    ok(Count == ExpectedCount, "%s: %lu rights instead of %lu\n", Step, Count, ExpectedCount);
    for (Entry = 0; Entry < Count; Entry++)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(TestPrivileges); Index++)
        {
            RtlInitUnicodeString(&Name, TestPrivileges[Index]);
            if (RtlEqualUnicodeString((PUNICODE_STRING)&Rights[Entry], &Name, TRUE))
                break;
        }
        ok(Index < RTL_NUMBER_OF(TestPrivileges), "%s: unexpected right %.*ls\n",
           Step, (int)(Rights[Entry].Length / sizeof(WCHAR)), Rights[Entry].Buffer);
        if (Index < RTL_NUMBER_OF(TestPrivileges))
        {
            ok(!Found[Index], "%s: %S listed twice\n", Step, TestPrivileges[Index]);
            Found[Index] = TRUE;
        }
    }
    for (Index = 0; Index < RTL_NUMBER_OF(TestPrivileges); Index++)
    {
        ok(Found[Index] == Expected[Index], "%s: %S is %s\n", Step, TestPrivileges[Index],
           Found[Index] ? "present" : "missing");
    }

    LsaFreeMemory(Rights);
}

static
NTSTATUS
RemoveRight(LSA_HANDLE Policy, PSID Sid, ULONG Index)
{
    LSA_UNICODE_STRING Right;

    RtlInitUnicodeString((PUNICODE_STRING)&Right, TestPrivileges[Index]);
    return LsaRemoveAccountRights(Policy, Sid, FALSE, &Right, 1);
}

static
VOID
TestAccountMissing(VOID)
{
    LSA_OBJECT_ATTRIBUTES Attributes = { 0 };
    LSA_UNICODE_STRING Right;
    LSA_HANDLE Policy = NULL;
    PSID Sid = NULL;
    NTSTATUS Status;

    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_LOOKUP_NAMES, &Policy);
    ok(Status == STATUS_SUCCESS, "LsaOpenPolicy for lookup returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    if (!ConvertStringSidToSidW(L"S-1-5-21-1-2-3-4244", &Sid))
    {
        ok(FALSE, "ConvertStringSidToSid failed with %lu\n", GetLastError());
        LsaClose(Policy);
        return;
    }

    RtlInitUnicodeString((PUNICODE_STRING)&Right, TestPrivileges[0]);
    Status = LsaRemoveAccountRights(Policy, Sid, FALSE, &Right, 1);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "Removing from a SID without an account returned 0x%lx\n", Status);

    Status = LsaRemoveAccountRights(Policy, Sid, FALSE, &Right, 1);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "Removing again returned 0x%lx\n", Status);

    LocalFree(Sid);
    LsaClose(Policy);
}

START_TEST(LsaAccountRights)
{
    LSA_OBJECT_ATTRIBUTES Attributes = { 0 };
    LSA_UNICODE_STRING Rights[RTL_NUMBER_OF(TestPrivileges)];
    BOOLEAN Expected[RTL_NUMBER_OF(TestPrivileges)];
    LSA_HANDLE Policy = NULL;
    PSID Sid = NULL;
    NTSTATUS Status;
    ULONG Index;

    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_LOOKUP_NAMES | POLICY_CREATE_ACCOUNT, &Policy);
    if (Status == STATUS_ACCESS_DENIED)
    {
        skip("Not running as an administrator\n");
        return;
    }
    ok(Status == STATUS_SUCCESS, "LsaOpenPolicy returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    if (!ConvertStringSidToSidW(L"S-1-5-21-1-2-3-4243", &Sid))
    {
        ok(FALSE, "ConvertStringSidToSid failed with %lu\n", GetLastError());
        LsaClose(Policy);
        return;
    }

    RemoveExistingRights(Policy, Sid);

    for (Index = 0; Index < RTL_NUMBER_OF(TestPrivileges); Index++)
    {
        RtlInitUnicodeString((PUNICODE_STRING)&Rights[Index], TestPrivileges[Index]);
        Expected[Index] = TRUE;
    }
    Status = LsaAddAccountRights(Policy, Sid, Rights, RTL_NUMBER_OF(Rights));
    ok(Status == STATUS_SUCCESS, "LsaAddAccountRights returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    CheckRights(Policy, Sid, Expected, "after adding");

    Status = RemoveRight(Policy, Sid, 1);
    ok(Status == STATUS_SUCCESS, "Removing a middle privilege returned 0x%lx\n", Status);
    Expected[1] = FALSE;
    CheckRights(Policy, Sid, Expected, "after removing a middle privilege");

    Status = RemoveRight(Policy, Sid, 0);
    ok(Status == STATUS_SUCCESS, "Removing the first privilege returned 0x%lx\n", Status);
    Expected[0] = FALSE;
    CheckRights(Policy, Sid, Expected, "after removing the first privilege");

    Status = RemoveRight(Policy, Sid, 3);
    ok(Status == STATUS_SUCCESS, "Removing the last privilege returned 0x%lx\n", Status);
    Expected[3] = FALSE;
    CheckRights(Policy, Sid, Expected, "after removing the last privilege");

Cleanup:
    RemoveExistingRights(Policy, Sid);
    LocalFree(Sid);
    LsaClose(Policy);
    TestAccountMissing();
}
