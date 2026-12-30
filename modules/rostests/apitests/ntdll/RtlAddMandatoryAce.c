/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the arguments, the statuses and the entry written by RtlAddMandatoryAce
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *FN_ADD_MANDATORY_ACE)(PACL, ULONG, ULONG, PSID, UCHAR, ACCESS_MASK);

#define POLICY_ALL (SYSTEM_MANDATORY_LABEL_NO_WRITE_UP | SYSTEM_MANDATORY_LABEL_NO_READ_UP | \
                    SYSTEM_MANDATORY_LABEL_NO_EXECUTE_UP)
#define LABEL_ACE_SIZE (FIELD_OFFSET(SYSTEM_MANDATORY_LABEL_ACE, SidStart) + SECURITY_SID_SIZE(1))

static FN_ADD_MANDATORY_ACE pRtlAddMandatoryAce;

static
VOID
InitAcl(
    _Out_writes_bytes_(Size) PACL Acl,
    _In_ ULONG Size)
{
    RtlZeroMemory(Acl, Size);
    ok_ntstatus(RtlCreateAcl(Acl, Size, ACL_REVISION), STATUS_SUCCESS);
}

static
VOID
TestEntry(
    _In_ PSID Label,
    _In_ ULONG Policy,
    _In_ ULONG Flags)
{
    ULONG_PTR Buffer[16];
    PACL Acl = (PACL)Buffer;
    PSYSTEM_MANDATORY_LABEL_ACE Ace;
    NTSTATUS Status;

    InitAcl(Acl, sizeof(Buffer));
    Status = pRtlAddMandatoryAce(Acl, ACL_REVISION, Flags, Label, SYSTEM_MANDATORY_LABEL_ACE_TYPE, Policy);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_int(Acl->AceCount, 1);
    if (!NT_SUCCESS(Status) || Acl->AceCount != 1)
        return;

    Ace = (PSYSTEM_MANDATORY_LABEL_ACE)(Acl + 1);
    ok_int(Ace->Header.AceType, SYSTEM_MANDATORY_LABEL_ACE_TYPE);
    ok_hex(Ace->Header.AceFlags, Flags);
    ok_int(Ace->Header.AceSize, LABEL_ACE_SIZE);
    ok_hex(Ace->Mask, Policy);
    ok(RtlEqualSid(&Ace->SidStart, Label), "The entry holds another SID\n");
}

static
VOID
TestRevision(
    _In_ PSID Label)
{
    ULONG_PTR Buffer[16];
    PACL Acl = (PACL)Buffer;

    InitAcl(Acl, sizeof(Buffer));
    ok_ntstatus(pRtlAddMandatoryAce(Acl, ACL_REVISION_DS, 0, Label, SYSTEM_MANDATORY_LABEL_ACE_TYPE, 1), STATUS_SUCCESS);
    ok_int(Acl->AclRevision, ACL_REVISION_DS);
    ok_ntstatus(pRtlAddMandatoryAce(Acl, ACL_REVISION, 0, Label, SYSTEM_MANDATORY_LABEL_ACE_TYPE, 1), STATUS_SUCCESS);
    ok_int(Acl->AclRevision, ACL_REVISION_DS);
    ok_int(Acl->AceCount, 2);
}

static
VOID
TestFailures(
    _In_ PSID Label)
{
    static SID World = { SID_REVISION, 1, { SECURITY_WORLD_SID_AUTHORITY }, { SECURITY_WORLD_RID } };
    static SID BadSid = { SID_REVISION + 1, 1, { SECURITY_MANDATORY_LABEL_AUTHORITY }, { SECURITY_MANDATORY_LOW_RID } };
    ULONG_PTR Buffer[16];
    PACL Acl = (PACL)Buffer;
    ULONG Small = sizeof(ACL) + LABEL_ACE_SIZE - sizeof(ULONG);

    InitAcl(Acl, sizeof(Buffer));
    ok_ntstatus(pRtlAddMandatoryAce(NULL, ACL_REVISION, 0, Label, SYSTEM_MANDATORY_LABEL_ACE_TYPE, 1), STATUS_INVALID_ACL);
    ok_ntstatus(pRtlAddMandatoryAce(Acl, ACL_REVISION, 0, Label, ACCESS_ALLOWED_ACE_TYPE, 1), STATUS_INVALID_PARAMETER);
    ok_ntstatus(pRtlAddMandatoryAce(Acl, ACL_REVISION, 0, &BadSid, SYSTEM_MANDATORY_LABEL_ACE_TYPE, 1), STATUS_INVALID_SID);
    ok_ntstatus(pRtlAddMandatoryAce(Acl, ACL_REVISION, 0, &World, SYSTEM_MANDATORY_LABEL_ACE_TYPE, 1), STATUS_INVALID_PARAMETER);
    ok_ntstatus(pRtlAddMandatoryAce(Acl, ACL_REVISION4 + 1, 0x20, Label, SYSTEM_MANDATORY_LABEL_ACE_TYPE, 1), STATUS_REVISION_MISMATCH);
    ok_ntstatus(pRtlAddMandatoryAce(Acl, ACL_REVISION, 0x20, Label, SYSTEM_MANDATORY_LABEL_ACE_TYPE, 1), STATUS_INVALID_PARAMETER);
    ok_ntstatus(pRtlAddMandatoryAce(Acl, ACL_REVISION, 0, Label, SYSTEM_MANDATORY_LABEL_ACE_TYPE, POLICY_ALL + 1), STATUS_INVALID_PARAMETER);
    ok_ntstatus(pRtlAddMandatoryAce(Acl, ACL_REVISION4 + 1, 0, Label, SYSTEM_MANDATORY_LABEL_ACE_TYPE, POLICY_ALL + 1), STATUS_REVISION_MISMATCH);
    ok_int(Acl->AceCount, 0);

    InitAcl(Acl, Small);
    ok_ntstatus(pRtlAddMandatoryAce(Acl, ACL_REVISION, 0, Label, SYSTEM_MANDATORY_LABEL_ACE_TYPE, 1), STATUS_ALLOTTED_SPACE_EXCEEDED);
    ok_int(Acl->AceCount, 0);
}

static
VOID
TestWin32(
    _In_ PSID Label)
{
    ULONG_PTR Buffer[16];
    PACL Acl = (PACL)Buffer;
    PSYSTEM_MANDATORY_LABEL_ACE Ace = (PSYSTEM_MANDATORY_LABEL_ACE)(Acl + 1);
    BOOL (WINAPI *pAddMandatoryAce)(PACL, DWORD, DWORD, DWORD, PSID);

    pAddMandatoryAce = (PVOID)GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "AddMandatoryAce");
    ok(pAddMandatoryAce != NULL, "AddMandatoryAce is missing\n");
    if (!pAddMandatoryAce)
        return;

    InitAcl(Acl, sizeof(Buffer));
    ok_int(pAddMandatoryAce(Acl, ACL_REVISION, 0, SYSTEM_MANDATORY_LABEL_NO_EXECUTE_UP, Label), TRUE);
    ok_int(Acl->AceCount, 1);
    ok_hex(Ace->Mask, SYSTEM_MANDATORY_LABEL_NO_EXECUTE_UP);
    ok(RtlEqualSid(&Ace->SidStart, Label), "The entry holds another SID\n");
}

START_TEST(RtlAddMandatoryAce)
{
    static SID Low = { SID_REVISION, 1, { SECURITY_MANDATORY_LABEL_AUTHORITY }, { SECURITY_MANDATORY_LOW_RID } };

    pRtlAddMandatoryAce = (FN_ADD_MANDATORY_ACE)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlAddMandatoryAce");
    ok(pRtlAddMandatoryAce != NULL, "RtlAddMandatoryAce is missing\n");
    if (!pRtlAddMandatoryAce)
        return;

    TestEntry(&Low, SYSTEM_MANDATORY_LABEL_NO_EXECUTE_UP, 0);
    TestEntry(&Low, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE);
    TestEntry(&Low, POLICY_ALL, 0);
    TestRevision(&Low);
    TestFailures(&Low);
    TestWin32(&Low);
}
