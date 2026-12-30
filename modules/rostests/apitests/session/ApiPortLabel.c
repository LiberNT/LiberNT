/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check the session manager API port mandatory label and cleanup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <ndk/ntndk.h>
#include <debug.h>

static SECURITY_DESCRIPTOR SmpApiPortSDBody;
static PISECURITY_DESCRIPTOR SmpApiPortSecurityDescriptor;
static PACL SmpApiPortSacl;

static PVOID
Allocate(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    SmpApiPortSacl = RtlAllocateHeap(Heap, Flags, Size);
    return SmpApiPortSacl;
}

static VOID
Release(PVOID Heap, ULONG Flags, PVOID Block)
{
    ok_ptr(Block, SmpApiPortSacl);
    if (RtlFreeHeap(Heap, Flags, Block))
        SmpApiPortSacl = NULL;
}

static NTSTATUS
CreatePortDescriptor(BOOLEAN ShortAcl)
{
    NTSTATUS Status;
    PVOID SmpHeap = RtlGetProcessHeap();

#define RtlAllocateHeap Allocate
#define RtlFreeHeap Release
#define RtlCreateAcl(Acl, Size, Revision) RtlCreateAcl(Acl, ShortAcl ? sizeof(ACL) : (Size), Revision)
#include "port-label.h"
#undef RtlCreateAcl
#undef RtlFreeHeap
#undef RtlAllocateHeap
    return Status;
}

START_TEST(ApiPortLabel)
{
    SID Label = {SID_REVISION, 1, {SECURITY_MANDATORY_LABEL_AUTHORITY}, {SECURITY_MANDATORY_UNTRUSTED_RID}};
    SYSTEM_MANDATORY_LABEL_ACE *Ace;
    BOOLEAN Present = FALSE, Defaulted = FALSE;
    PACL Sacl = NULL;
    NTSTATUS Status;

    Status = CreatePortDescriptor(TRUE);
    ok_ntstatus(Status, STATUS_ALLOTTED_SPACE_EXCEEDED);
    ok_ptr(SmpApiPortSacl, NULL);
    if (SmpApiPortSacl)
    {
        Release(RtlGetProcessHeap(), 0, SmpApiPortSacl);
        return;
    }
    Status = RtlGetSaclSecurityDescriptor(SmpApiPortSecurityDescriptor, &Present, &Sacl, &Defaulted);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(!Present, "Failed label installation published a SACL\n");

    Status = CreatePortDescriptor(FALSE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = RtlGetSaclSecurityDescriptor(SmpApiPortSecurityDescriptor, &Present, &Sacl, &Defaulted);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Present && !Defaulted, "SACL absent or defaulted\n");
    ok_ptr(Sacl, SmpApiPortSacl);
    if (NT_SUCCESS(Status) && Present && Sacl)
    {
        ok_int(Sacl->AceCount, 1);
        Status = RtlGetAce(Sacl, 0, (PVOID *)&Ace);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok_int(Ace->Header.AceType, SYSTEM_MANDATORY_LABEL_ACE_TYPE);
            ok_hex(Ace->Mask, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP);
            ok(RtlEqualSid(&Ace->SidStart, &Label), "Wrong integrity label\n");
        }
    }
    Release(RtlGetProcessHeap(), 0, SmpApiPortSacl);
    ok_ptr(SmpApiPortSacl, NULL);
}
