/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the control bits of security descriptors that RtlSetSecurityObject and RtlQuerySecurityObject return
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define BASE (SE_SELF_RELATIVE | SE_DACL_PRESENT | SE_SACL_PRESENT)
#define DACL_BITS (SE_DACL_AUTO_INHERITED | SE_DACL_PROTECTED)
#define SACL_BITS (SE_SACL_AUTO_INHERITED | SE_SACL_PROTECTED)

static const SECURITY_DESCRIPTOR_CONTROL Controls[] =
{
    0,
    SE_DACL_AUTO_INHERIT_REQ, SE_DACL_AUTO_INHERITED, SE_DACL_AUTO_INHERIT_REQ | SE_DACL_AUTO_INHERITED,
    SE_SACL_AUTO_INHERIT_REQ, SE_SACL_AUTO_INHERITED, SE_SACL_AUTO_INHERIT_REQ | SE_SACL_AUTO_INHERITED,
    SE_DACL_PROTECTED, SE_SACL_PROTECTED,
    SE_DACL_AUTO_INHERIT_REQ | SE_DACL_AUTO_INHERITED | SE_DACL_PROTECTED |
    SE_SACL_AUTO_INHERIT_REQ | SE_SACL_AUTO_INHERITED | SE_SACL_PROTECTED
};

static PSECURITY_DESCRIPTOR
MakeDescriptor(SECURITY_DESCRIPTOR_CONTROL Control)
{
    static SID Owner = { SID_REVISION, 1, { SECURITY_NT_AUTHORITY }, { SECURITY_LOCAL_SYSTEM_RID } };
    ULONG AclBuffer[2][16], Length = 0;
    PACL Dacl = (PACL)AclBuffer[0], Sacl = (PACL)AclBuffer[1];
    PSECURITY_DESCRIPTOR Descriptor;
    SECURITY_DESCRIPTOR Absolute;

    RtlCreateAcl(Dacl, sizeof(AclBuffer[0]), ACL_REVISION);
    RtlAddAccessAllowedAce(Dacl, ACL_REVISION, KEY_ALL_ACCESS, &Owner);
    RtlCreateAcl(Sacl, sizeof(AclBuffer[1]), ACL_REVISION);
    RtlAddAuditAccessAce(Sacl, ACL_REVISION, KEY_ALL_ACCESS, &Owner, FALSE, TRUE);
    RtlCreateSecurityDescriptor(&Absolute, SECURITY_DESCRIPTOR_REVISION);
    RtlSetOwnerSecurityDescriptor(&Absolute, &Owner, FALSE);
    RtlSetGroupSecurityDescriptor(&Absolute, &Owner, FALSE);
    RtlSetDaclSecurityDescriptor(&Absolute, TRUE, Dacl, FALSE);
    RtlSetSaclSecurityDescriptor(&Absolute, TRUE, Sacl, FALSE);
    Absolute.Control |= Control;

    RtlMakeSelfRelativeSD(&Absolute, NULL, &Length);
    /* RtlSetSecurityObject replaces the descriptor and frees the old one */
    Descriptor = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
    if (Descriptor && !NT_SUCCESS(RtlMakeSelfRelativeSD(&Absolute, Descriptor, &Length)))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Descriptor);
        Descriptor = NULL;
    }
    return Descriptor;
}

static SECURITY_DESCRIPTOR_CONTROL
Kept(SECURITY_DESCRIPTOR_CONTROL Control)
{
    SECURITY_DESCRIPTOR_CONTROL Result = Control & (SE_DACL_PROTECTED | SE_SACL_PROTECTED);

    if ((Control & SE_DACL_AUTO_INHERIT_REQ) && (Control & SE_DACL_AUTO_INHERITED))
        Result |= SE_DACL_AUTO_INHERITED;
    if ((Control & SE_SACL_AUTO_INHERIT_REQ) && (Control & SE_SACL_AUTO_INHERITED))
        Result |= SE_SACL_AUTO_INHERITED;
    return Result;
}

static VOID
CheckQuery(SECURITY_DESCRIPTOR_CONTROL Control)
{
    PSECURITY_DESCRIPTOR Object = MakeDescriptor(Control);
    SECURITY_DESCRIPTOR_CONTROL Expected;
    SECURITY_INFORMATION Parts;
    BYTE Buffer[512];
    NTSTATUS Status;
    ULONG Length;

    ok(Object != NULL, "No descriptor\n");
    if (!Object) return;
    for (Parts = 0; Parts < 16; Parts++)
    {
        Expected = SE_SELF_RELATIVE;
        if (Parts & DACL_SECURITY_INFORMATION) Expected |= SE_DACL_PRESENT | (Control & DACL_BITS);
        if (Parts & SACL_SECURITY_INFORMATION) Expected |= SE_SACL_PRESENT | (Control & SACL_BITS);
        RtlFillMemory(Buffer, sizeof(Buffer), 0xcc);
        Status = RtlQuerySecurityObject(Object, Parts, Buffer, sizeof(Buffer), &Length);
        ok(Status == STATUS_SUCCESS, "Control 0x%x, parts 0x%lx: status 0x%lx\n", Control, Parts, Status);
        ok(((PISECURITY_DESCRIPTOR_RELATIVE)Buffer)->Control == Expected,
           "Control 0x%x, parts 0x%lx: got 0x%x, expected 0x%x\n", Control, Parts,
           ((PISECURITY_DESCRIPTOR_RELATIVE)Buffer)->Control, Expected);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Object);
}

static VOID
CheckQueryWithoutLists(BOOLEAN Present)
{
    static SID Owner = { SID_REVISION, 1, { SECURITY_NT_AUTHORITY }, { SECURITY_LOCAL_SYSTEM_RID } };
    SECURITY_DESCRIPTOR_CONTROL Expected = SE_SELF_RELATIVE | DACL_BITS | SACL_BITS;
    SECURITY_DESCRIPTOR Object;
    BYTE Buffer[512];
    NTSTATUS Status;
    ULONG Length;

    if (Present) Expected |= SE_DACL_PRESENT | SE_SACL_PRESENT;
    RtlCreateSecurityDescriptor(&Object, SECURITY_DESCRIPTOR_REVISION);
    RtlSetOwnerSecurityDescriptor(&Object, &Owner, FALSE);
    RtlSetGroupSecurityDescriptor(&Object, &Owner, FALSE);
    RtlSetDaclSecurityDescriptor(&Object, Present, NULL, FALSE);
    RtlSetSaclSecurityDescriptor(&Object, Present, NULL, FALSE);
    Object.Control |= DACL_BITS | SACL_BITS;
    Status = RtlQuerySecurityObject(&Object, DACL_SECURITY_INFORMATION | SACL_SECURITY_INFORMATION,
                                    Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_SUCCESS, "Present %d: status 0x%lx\n", Present, Status);
    ok(((PISECURITY_DESCRIPTOR_RELATIVE)Buffer)->Control == Expected, "Present %d: got 0x%x, expected 0x%x\n",
       Present, ((PISECURITY_DESCRIPTOR_RELATIVE)Buffer)->Control, Expected);
}

static VOID
CheckSet(SECURITY_DESCRIPTOR_CONTROL Before, SECURITY_DESCRIPTOR_CONTROL Control,
         SECURITY_INFORMATION Parts, SECURITY_DESCRIPTOR_CONTROL Bits)
{
    GENERIC_MAPPING Mapping = { KEY_READ, KEY_WRITE, KEY_EXECUTE, KEY_ALL_ACCESS };
    PSECURITY_DESCRIPTOR Object = MakeDescriptor(Before), Change = MakeDescriptor(Control);
    SECURITY_DESCRIPTOR_CONTROL Got, Expected = BASE | (Kept(Control) & Bits) | (Before & ~Bits);
    NTSTATUS Status;

    ok(Object && Change, "No descriptor\n");
    if (Object && Change)
    {
        Status = RtlSetSecurityObject(Parts, Change, &Object, &Mapping, NULL);
        ok(Status == STATUS_SUCCESS, "Control 0x%x, parts 0x%lx: status 0x%lx\n", Control, Parts, Status);
        Got = ((PISECURITY_DESCRIPTOR_RELATIVE)Object)->Control;
        ok(Got == Expected, "Before 0x%x, control 0x%x, parts 0x%lx: got 0x%x, expected 0x%x\n",
           Before, Control, Parts, Got, Expected);
    }
    if (Object) RtlFreeHeap(RtlGetProcessHeap(), 0, Object);
    if (Change) RtlFreeHeap(RtlGetProcessHeap(), 0, Change);
}

START_TEST(RtlSecurityObjectControl)
{
    static const SECURITY_DESCRIPTOR_CONTROL Before[] = { 0, DACL_BITS | SACL_BITS };
    DWORD i, j;

    for (i = 0; i < ARRAYSIZE(Controls); i++)
    {
        CheckQuery(Controls[i]);
        for (j = 0; j < ARRAYSIZE(Before); j++)
        {
            CheckSet(Before[j], Controls[i], DACL_SECURITY_INFORMATION, DACL_BITS);
            CheckSet(Before[j], Controls[i], SACL_SECURITY_INFORMATION, SACL_BITS);
            CheckSet(Before[j], Controls[i], DACL_SECURITY_INFORMATION | SACL_SECURITY_INFORMATION,
                     DACL_BITS | SACL_BITS);
        }
    }
    CheckQueryWithoutLists(TRUE);
    CheckQueryWithoutLists(FALSE);
}
