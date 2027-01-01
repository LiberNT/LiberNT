/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The integrity level and the UI access of a process come from its primary token
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/msgfilter.c"
#include "subsystems/win/win32k/win32kfull/ptrtarget.c"
#include <hostrt.h>
#include <string.h>

static int FakeToken;
static int FakeProcess;
static ULONG LabelRid;
static ULONG UndocumentedQueries;
static ULONG UiAccess;
static SID EveryoneSid = { SID_REVISION, 1, SECURITY_WORLD_SID_AUTHORITY, { SECURITY_WORLD_RID } };
static SID LabelSid = { SID_REVISION, 1, SECURITY_MANDATORY_LABEL_AUTHORITY, { 0 } };

PACCESS_TOKEN NTAPI PsReferencePrimaryToken(PEPROCESS Process)
{
    HOST_CHECK(Process == (PEPROCESS)&FakeProcess);
    return &FakeToken;
}

VOID NTAPI PsDereferencePrimaryToken(PACCESS_TOKEN Token)
{
    HOST_CHECK(Token == &FakeToken);
}

NTSTATUS NTAPI SeQueryInformationToken(PACCESS_TOKEN Token, TOKEN_INFORMATION_CLASS Class, PVOID *Information)
{
    PTOKEN_GROUPS Groups;

    HOST_CHECK(Token == &FakeToken);
    /* A flag comes back in place of the pointer, only as wide as it is */
    if (Class == TokenUIAccess)
    {
        *(PULONG)Information = UiAccess;
        return STATUS_SUCCESS;
    }
    *Information = NULL;
    if (Class != TokenGroups)
    {
        UndocumentedQueries++;
        return STATUS_INVALID_INFO_CLASS;
    }
    Groups = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(TOKEN_GROUPS, Groups[2]), 'tseT');
    HOST_CHECK(Groups != NULL);
    Groups->GroupCount = 2;
    Groups->Groups[0].Sid = &EveryoneSid;
    Groups->Groups[0].Attributes = SE_GROUP_MANDATORY | SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED;
    LabelSid.SubAuthority[0] = LabelRid;
    Groups->Groups[1].Sid = &LabelSid;
    Groups->Groups[1].Attributes = SE_GROUP_INTEGRITY | SE_GROUP_INTEGRITY_ENABLED;
    *Information = Groups;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI RtlValidSid(PSID Sid)
{
    return ((PISID)Sid)->Revision == SID_REVISION && ((PISID)Sid)->SubAuthorityCount <= SID_MAX_SUB_AUTHORITIES;
}

PUCHAR NTAPI RtlSubAuthorityCountSid(PSID Sid)
{
    return &((PISID)Sid)->SubAuthorityCount;
}

PULONG NTAPI RtlSubAuthoritySid(PSID Sid, ULONG SubAuthority)
{
    return &((PISID)Sid)->SubAuthority[SubAuthority];
}

static VOID TestLabelGroup(ULONG Rid)
{
    ULONG Integrity;

    LabelRid = Rid;
    UndocumentedQueries = 0;
    Integrity = W32kQueryProcessIntegrity((PEPROCESS)&FakeProcess);
    HOST_CHECK_MSG(UndocumentedQueries == 0, "%lu queries used a class SeQueryInformationToken does not document", (unsigned long)UndocumentedQueries);
    HOST_CHECK_MSG(Integrity == Rid, "the label group holds 0x%lx, the process integrity is 0x%lx", (unsigned long)Rid, (unsigned long)Integrity);
}

int main(void)
{
    TestLabelGroup(SECURITY_MANDATORY_SYSTEM_RID);
    TestLabelGroup(SECURITY_MANDATORY_HIGH_RID);
    TestLabelGroup(SECURITY_MANDATORY_LOW_RID);
    UiAccess = 0;
    HOST_CHECK(!W32kProcessHasUIAccess((PEPROCESS)&FakeProcess));
    UiAccess = 1;
    HOST_CHECK(W32kProcessHasUIAccess((PEPROCESS)&FakeProcess));
    return HOST_CHECK_DONE();
}
