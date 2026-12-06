/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     RtlAddProcessTrustLabelAce behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef NTSTATUS (NTAPI *PADD)(PACL, ULONG, ULONG, PSID, UCHAR, ACCESS_MASK);

static PADD pAdd;

static VOID MakeTrustSid(PSID Sid, UCHAR Count, ULONG Type, ULONG Level)
{
    static SID_IDENTIFIER_AUTHORITY Trust = { { 0, 0, 0, 0, 0, 19 } };

    RtlInitializeSid(Sid, &Trust, Count);
    if (Count > 0)
        *RtlSubAuthoritySid(Sid, 0) = Type;
    if (Count > 1)
        *RtlSubAuthoritySid(Sid, 1) = Level;
}

static NTSTATUS Add(PACL Acl, ULONG Revision, ULONG Flags, PSID Sid, UCHAR Type, ACCESS_MASK Mask)
{
    return pAdd(Acl, Revision, Flags, Sid, Type, Mask);
}

START_TEST(RtlProcessTrustLabelAce)
{
    UNICODE_STRING Name;
    UCHAR Buffer[256], Small[sizeof(ACL) + 8];
    UCHAR SidBuffer[SECURITY_SID_SIZE(3)];
    PSID Sid = (PSID)SidBuffer;
    PACL Acl = (PACL)Buffer;
    PACE_HEADER Ace;

    RtlInitUnicodeString(&Name, L"RtlAddProcessTrustLabelAce");
    pAdd = MmGetSystemRoutineAddress(&Name);
    if (!pAdd)
    {
        skip(FALSE, "RtlAddProcessTrustLabelAce missing\n");
        return;
    }

    MakeTrustSid(Sid, 2, 512, 8192);
    RtlCreateAcl(Acl, sizeof(Buffer), ACL_REVISION);
    ok_eq_hex(Add(NULL, ACL_REVISION, 0, Sid, 0x14, 0x20000), STATUS_INVALID_ACL);
    ((PACL)Buffer)->AclRevision = 9;
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, Sid, 0x14, 0x20000), STATUS_INVALID_ACL);
    RtlCreateAcl(Acl, sizeof(Buffer), ACL_REVISION);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, Sid, 0x11, 0x20000), STATUS_INVALID_PARAMETER);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, NULL, 0x14, 0x20000), STATUS_INVALID_SID);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, SeExports->SeWorldSid, 0x14, 0x20000), STATUS_INVALID_PARAMETER);
    MakeTrustSid(Sid, 1, 512, 0);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, Sid, 0x14, 0x20000), STATUS_INVALID_PARAMETER);
    MakeTrustSid(Sid, 3, 512, 8192);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, Sid, 0x14, 0x20000), STATUS_INVALID_PARAMETER);
    MakeTrustSid(Sid, 2, 7, 8192);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, Sid, 0x14, 0x20000), STATUS_SUCCESS);
    MakeTrustSid(Sid, 2, 512, 7);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, Sid, 0x14, 0x20000), STATUS_SUCCESS);
    MakeTrustSid(Sid, 2, 1024, 4096);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, Sid, 0x14, 0x20000), STATUS_SUCCESS);
    MakeTrustSid(Sid, 2, 512, 8192);
    ok_eq_hex(Add(Acl, 5, 0, Sid, 0x14, 0x20000), STATUS_REVISION_MISMATCH);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0x20, Sid, 0x14, 0x20000), STATUS_INVALID_PARAMETER);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0x40, Sid, 0x14, 0x20000), STATUS_INVALID_PARAMETER);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, Sid, 0x14, 0x01000000), STATUS_INVALID_PARAMETER);
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, Sid, 0x14, 0x00FFFFFF), STATUS_SUCCESS);
    RtlCreateAcl((PACL)Small, sizeof(Small), ACL_REVISION);
    ok_eq_hex(Add((PACL)Small, ACL_REVISION, 0, Sid, 0x14, 0x20000), STATUS_ALLOTTED_SPACE_EXCEEDED);

    RtlCreateAcl(Acl, sizeof(Buffer), ACL_REVISION);
    ok_eq_hex(Add(Acl, ACL_REVISION4, 0x13, Sid, 0x14, 0x20019), STATUS_SUCCESS);
    Ace = (PACE_HEADER)(Acl + 1);
    ok_eq_uint(Acl->AceCount, 1);
    ok_eq_uint(Acl->AclRevision, ACL_REVISION4);
    ok_eq_uint(Ace->AceType, 0x14);
    ok_eq_uint(Ace->AceFlags, 0x13);
    ok_eq_uint(Ace->AceSize, 24);
    ok_eq_hex(((PACCESS_ALLOWED_ACE)Ace)->Mask, 0x20019UL);
    ok(RtlEqualSid(&((PACCESS_ALLOWED_ACE)Ace)->SidStart, Sid), "SID differs\n");
    ok_eq_hex(Add(Acl, ACL_REVISION, 0, Sid, 0x14, 0x1), STATUS_SUCCESS);
    ok_eq_uint(Acl->AceCount, 2);
}
