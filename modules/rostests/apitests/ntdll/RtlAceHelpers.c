/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for RtlFindAceByType and RtlOwnerAcesPresent
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef PVOID (NTAPI *PFIND_ACE)(PACL, UCHAR, PULONG);
typedef BOOLEAN (NTAPI *POWNER_ACES)(PACL);

static PFIND_ACE pRtlFindAceByType;
static POWNER_ACES pRtlOwnerAcesPresent;

static UCHAR OwnerRightsBuffer[SECURITY_SID_SIZE(1)];
static UCHAR WorldBuffer[SECURITY_SID_SIZE(1)];

static PACL NewAcl(PUCHAR Buffer, ULONG Size)
{
    PACL Acl = (PACL)Buffer;

    ok_ntstatus(RtlCreateAcl(Acl, Size, ACL_REVISION4), STATUS_SUCCESS);
    return Acl;
}

static VOID TestFindAceByType(VOID)
{
    UCHAR Buffer[256];
    PACL Acl = NewAcl(Buffer, sizeof(Buffer));
    PACE_HEADER Ace;
    ULONG Index;

    ok_ntstatus(RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_READ, (PSID)WorldBuffer), STATUS_SUCCESS);
    ok_ntstatus(RtlAddAccessDeniedAce(Acl, ACL_REVISION, GENERIC_WRITE, (PSID)WorldBuffer), STATUS_SUCCESS);
    ok_ntstatus(RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_EXECUTE, (PSID)OwnerRightsBuffer), STATUS_SUCCESS);

    ok(pRtlFindAceByType(NULL, ACCESS_ALLOWED_ACE_TYPE, NULL) == NULL, "NULL ACL\n");
    Ace = pRtlFindAceByType(Acl, ACCESS_ALLOWED_ACE_TYPE, NULL);
    ok(Ace == (PACE_HEADER)(Acl + 1), "first allowed %p\n", Ace);
    Ace = pRtlFindAceByType(Acl, ACCESS_DENIED_ACE_TYPE, NULL);
    ok(Ace != NULL && Ace->AceType == ACCESS_DENIED_ACE_TYPE &&
       ((PACCESS_DENIED_ACE)Ace)->Mask == GENERIC_WRITE, "denied %p\n", Ace);
    ok(pRtlFindAceByType(Acl, SYSTEM_AUDIT_ACE_TYPE, NULL) == NULL, "audit found\n");

    Index = 0;
    Ace = pRtlFindAceByType(Acl, ACCESS_ALLOWED_ACE_TYPE, &Index);
    ok(Ace == (PACE_HEADER)(Acl + 1) && Index == 0, "index 0: %p %lu\n", Ace, Index);
    Index = 1;
    Ace = pRtlFindAceByType(Acl, ACCESS_ALLOWED_ACE_TYPE, &Index);
    ok(Ace != NULL && Index == 2 && ((PACCESS_ALLOWED_ACE)Ace)->Mask == GENERIC_EXECUTE, "from 1: %p %lu\n", Ace,
       Index);
    Index = 3;
    ok(pRtlFindAceByType(Acl, ACCESS_ALLOWED_ACE_TYPE, &Index) == NULL && Index == 3, "past the end %lu\n", Index);
    Index = 0;
    ok(pRtlFindAceByType(Acl, SYSTEM_AUDIT_ACE_TYPE, &Index) == NULL && Index == 0, "missing type %lu\n", Index);
}

static VOID TestOwnerAcesPresent(VOID)
{
    static const GUID ObjectType = { 0x11111111, 0x2222, 0x3333, { 4, 4, 4, 4, 4, 4, 4, 4 } };
    UCHAR Buffer[512];
    PACL Acl;

    ok_bool_false(pRtlOwnerAcesPresent(NULL), "NULL ACL:");

    Acl = NewAcl(Buffer, sizeof(Buffer));
    ok_bool_false(pRtlOwnerAcesPresent(Acl), "empty ACL:");
    ok_ntstatus(RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_READ, (PSID)WorldBuffer), STATUS_SUCCESS);
    ok_bool_false(pRtlOwnerAcesPresent(Acl), "world only:");
    ok_ntstatus(RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_READ, (PSID)OwnerRightsBuffer), STATUS_SUCCESS);
    ok_bool_true(pRtlOwnerAcesPresent(Acl), "owner rights allowed:");

    Acl = NewAcl(Buffer, sizeof(Buffer));
    ok_ntstatus(RtlAddAccessAllowedAceEx(Acl, ACL_REVISION, INHERIT_ONLY_ACE | OBJECT_INHERIT_ACE, GENERIC_READ,
                                         (PSID)OwnerRightsBuffer), STATUS_SUCCESS);
    ok_bool_false(pRtlOwnerAcesPresent(Acl), "inherit only:");
    ok_ntstatus(RtlAddAccessAllowedAceEx(Acl, ACL_REVISION, OBJECT_INHERIT_ACE, GENERIC_READ,
                                         (PSID)OwnerRightsBuffer), STATUS_SUCCESS);
    ok_bool_true(pRtlOwnerAcesPresent(Acl), "inheritable and effective:");

    Acl = NewAcl(Buffer, sizeof(Buffer));
    ok_ntstatus(RtlAddAccessDeniedAce(Acl, ACL_REVISION, GENERIC_WRITE, (PSID)OwnerRightsBuffer), STATUS_SUCCESS);
    ok_bool_true(pRtlOwnerAcesPresent(Acl), "owner rights denied:");

    Acl = NewAcl(Buffer, sizeof(Buffer));
    ok_ntstatus(RtlAddAuditAccessAce(Acl, ACL_REVISION, GENERIC_READ, (PSID)OwnerRightsBuffer, TRUE, TRUE),
                STATUS_SUCCESS);
    ok_bool_true(pRtlOwnerAcesPresent(Acl), "owner rights audit:");

    Acl = NewAcl(Buffer, sizeof(Buffer));
    ok_ntstatus(RtlAddAccessAllowedObjectAce(Acl, ACL_REVISION4, 0, GENERIC_READ, (GUID *)&ObjectType, NULL,
                                             (PSID)OwnerRightsBuffer), STATUS_SUCCESS);
    ok_bool_true(pRtlOwnerAcesPresent(Acl), "object ACE with a type:");

    Acl = NewAcl(Buffer, sizeof(Buffer));
    ok_ntstatus(RtlAddAccessAllowedObjectAce(Acl, ACL_REVISION4, 0, GENERIC_READ, (GUID *)&ObjectType,
                                             (GUID *)&ObjectType, (PSID)OwnerRightsBuffer), STATUS_SUCCESS);
    ok_bool_true(pRtlOwnerAcesPresent(Acl), "object ACE with both types:");

    Acl = NewAcl(Buffer, sizeof(Buffer));
    ok_ntstatus(RtlAddAccessAllowedObjectAce(Acl, ACL_REVISION4, 0, GENERIC_READ, NULL, NULL, (PSID)OwnerRightsBuffer),
                STATUS_SUCCESS);
    ok_bool_true(pRtlOwnerAcesPresent(Acl), "object ACE without types:");
    Acl = NewAcl(Buffer, sizeof(Buffer));
    ok_ntstatus(RtlAddAccessAllowedObjectAce(Acl, ACL_REVISION4, 0, GENERIC_READ, (GUID *)&ObjectType, NULL,
                                             (PSID)WorldBuffer), STATUS_SUCCESS);
    ok_bool_false(pRtlOwnerAcesPresent(Acl), "object ACE for world:");

    Acl = NewAcl(Buffer, sizeof(Buffer));
    ok_ntstatus(RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_READ, (PSID)OwnerRightsBuffer), STATUS_SUCCESS);
    ((PACE_HEADER)(Acl + 1))->AceType = SYSTEM_MANDATORY_LABEL_ACE_TYPE;
    ok_bool_false(pRtlOwnerAcesPresent(Acl), "mandatory label type:");
    ((PACE_HEADER)(Acl + 1))->AceType = SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE;
    ok_bool_false(pRtlOwnerAcesPresent(Acl), "resource attribute type:");
    ((PACE_HEADER)(Acl + 1))->AceType = SYSTEM_ALARM_CALLBACK_ACE_TYPE;
    ok_bool_true(pRtlOwnerAcesPresent(Acl), "alarm callback type:");
}

START_TEST(RtlAceHelpers)
{
    static SID_IDENTIFIER_AUTHORITY Creator = { SECURITY_CREATOR_SID_AUTHORITY };
    static SID_IDENTIFIER_AUTHORITY World = { SECURITY_WORLD_SID_AUTHORITY };
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");

    pRtlFindAceByType = (PFIND_ACE)GetProcAddress(Ntdll, "RtlFindAceByType");
    pRtlOwnerAcesPresent = (POWNER_ACES)GetProcAddress(Ntdll, "RtlOwnerAcesPresent");
    if (!pRtlFindAceByType || !pRtlOwnerAcesPresent)
    {
        skip("ACE helpers missing\n");
        return;
    }
    RtlInitializeSid((PSID)OwnerRightsBuffer, &Creator, 1);
    *RtlSubAuthoritySid((PSID)OwnerRightsBuffer, 0) = SECURITY_CREATOR_OWNER_RIGHTS_RID;
    RtlInitializeSid((PSID)WorldBuffer, &World, 1);
    *RtlSubAuthoritySid((PSID)WorldBuffer, 0) = SECURITY_WORLD_RID;

    TestFindAceByType();
    TestOwnerAcesPresent();
}
