/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Setting a token checks the caller's privilege, which locks the caller's token, before it locks the token it changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/setokenquery.c"
#include <hostrt.h>

POBJECT_TYPE SeTokenObjectType;
SID_IDENTIFIER_AUTHORITY SeMandatoryLabelAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
const LUID SeTcbPrivilege = {SE_TCB_PRIVILEGE, 0};
const LUID SeRelabelPrivilege = {SE_RELABEL_PRIVILEGE, 0};
const LUID SeCreateTokenPrivilege = {SE_CREATE_TOKEN_PRIVILEGE, 0};
const LUID SeSecurityPrivilege = {SE_SECURITY_PRIVILEGE, 0};
static struct { SID Sid; } User = {{SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_LOCAL_SYSTEM_RID}}};
static struct { SID Sid; } Low;
static SID_AND_ATTRIBUTES Groups[2];
static ERESOURCE Resource;
static TOKEN Token;
static ULONG Locked, Asked, Identities;
static LUID Wanted;
static BOOLEAN Holds;

PULONG NTAPI RtlSubAuthoritySid(PSID Sid, ULONG Index) { return &((PISID)Sid)->SubAuthority[Index]; }
PUCHAR NTAPI RtlSubAuthorityCountSid(PSID Sid) { return &((PISID)Sid)->SubAuthorityCount; }
PSID_IDENTIFIER_AUTHORITY NTAPI RtlIdentifierAuthoritySid(PSID Sid) { return &((PISID)Sid)->IdentifierAuthority; }
ULONG NTAPI RtlLengthSid(PSID Sid) { return (ULONG)FIELD_OFFSET(SID, SubAuthority[((PISID)Sid)->SubAuthorityCount]); }
BOOLEAN NTAPI RtlValidSid(PSID Sid) { return ((PISID)Sid)->Revision == SID_REVISION; }
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return UserMode; }
VOID NTAPI ExAllocateLocallyUniqueId(PLUID Luid) { Luid->LowPart = ++Identities; }
VOID SepAcquireTokenLockShared(PTOKEN Subject) { HOST_CHECK(Locked++ == 0); }
VOID SepAcquireTokenLockExclusive(PTOKEN Subject) { HOST_CHECK(Locked++ == 0); }
VOID SepReleaseTokenLock(PTOKEN Subject) { HOST_CHECK(Locked-- == 1); }
VOID SepLimitPrivilegesToIntegrity(PTOKEN Subject) { HOST_CHECK(Subject == &Token && Locked == 1); }
VOID SepRenewSidHash(PTOKEN Subject) { HOST_CHECK(Subject == &Token && Locked == 1); }

BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Lock) { return Lock == &Resource && Locked == 1; }
VOID NTAPI SepReleaseSid(PSID CapturedSid, KPROCESSOR_MODE AccessMode, BOOLEAN CaptureIfKernel) { }

NTSTATUS NTAPI SepCaptureSid(PSID InputSid, KPROCESSOR_MODE AccessMode, POOL_TYPE PoolType, BOOLEAN CaptureIfKernel, PSID *CapturedSid)
{
    *CapturedSid = InputSid;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID PrivilegeValue, KPROCESSOR_MODE PreviousMode)
{
    HOST_CHECK_MSG(Locked == 0, "privilege %u is checked with the changed token locked", PrivilegeValue.LowPart);
    HOST_CHECK(PreviousMode == UserMode);
    Wanted = PrivilegeValue;
    Asked++;
    return Holds;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType, KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION HandleInformation)
{
    *Object = &Token;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Locked == 0);
    return 1;
}

ULONG NTAPI SepGetTokenIntegrityRid(PACCESS_TOKEN Subject)
{
    return *RtlSubAuthoritySid(Groups[1].Sid, 0);
}

static VOID Check(TOKEN_INFORMATION_CLASS Class, PVOID Data, ULONG Length, ULONG Privilege)
{
    ULONG64 Outstanding = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Status;

    for (Holds = FALSE; ; Holds = TRUE)
    {
        *RtlSubAuthoritySid(Groups[1].Sid, 0) = SECURITY_MANDATORY_LOW_RID;
        Asked = 0;
        Status = NtSetInformationToken(NULL, Class, Data, Length);
        HOST_CHECK_MSG(Status == (Holds ? STATUS_SUCCESS : STATUS_PRIVILEGE_NOT_HELD), "class %u, held %u: status 0x%x", Class, Holds, Status);
        HOST_CHECK_MSG(Asked == 1 && Wanted.LowPart == Privilege, "class %u: %u checks, the last for %u", Class, Asked, Wanted.LowPart);
        HOST_CHECK(Locked == 0);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
        if (Holds) break;
    }
}

int main(void)
{
    static const struct { TOKEN_INFORMATION_CLASS Class; ULONG Privilege; } Values[] =
    {
        {TokenSessionId, SE_TCB_PRIVILEGE},
        {TokenSessionReference, SE_TCB_PRIVILEGE},
        {TokenMandatoryPolicy, SE_RELABEL_PRIVILEGE},
        {TokenVirtualizationAllowed, SE_CREATE_TOKEN_PRIVILEGE},
        {TokenUIAccess, SE_TCB_PRIVILEGE},
        {TokenPrivateNameSpace, SE_TCB_PRIVILEGE},
        {TokenChildProcessFlags, SE_TCB_PRIVILEGE},
    };
    struct { SID Sid; } Medium = {{SID_REVISION, 1, {SECURITY_MANDATORY_LABEL_AUTHORITY}, {SECURITY_MANDATORY_MEDIUM_RID}}};
    TOKEN_MANDATORY_LABEL Label = {{&Medium, SE_GROUP_INTEGRITY}};
    TOKEN_ORIGIN Origin = {{1, 0}};
    ULONG Value = 1, i;

    Low.Sid = Medium.Sid;
    Groups[0].Sid = &User;
    Groups[1].Sid = &Low;
    Token.UserAndGroups = Groups;
    Token.UserAndGroupCount = RTL_NUMBER_OF(Groups);
    Token.IntegrityLevelIndex = 1;
    Token.TokenLock = &Resource;

    for (i = 0; i < RTL_NUMBER_OF(Values); i++)
        Check(Values[i].Class, &Value, sizeof(Value), Values[i].Privilege);
    Check(TokenOrigin, &Origin, sizeof(Origin), SE_TCB_PRIVILEGE);
    Check(TokenIntegrityLevel, &Label, sizeof(Label), SE_TCB_PRIVILEGE);
    return HOST_CHECK_DONE();
}
