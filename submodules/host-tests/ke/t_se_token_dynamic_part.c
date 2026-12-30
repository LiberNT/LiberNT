/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A primary group or default DACL that cannot be stored leaves the token as it was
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
static struct { SID Sid; ULONG More[4]; } Group = {{SID_REVISION, 5, {SECURITY_NT_AUTHORITY}, {SECURITY_NT_NON_UNIQUE}}, {1, 2, 3, 4}};
static SID_AND_ATTRIBUTES Groups[2] = {{&User, 0}, {&Group, SE_GROUP_ENABLED}};
static ERESOURCE Resource;
static TOKEN Token;
static ULONG Locked, Identities;
static union { ACL Acl; ULONG Room[1024]; } Small = {{ACL_REVISION, 0, 64}}, Large = {{ACL_REVISION, 0, 2000}};

PULONG NTAPI RtlSubAuthoritySid(PSID Sid, ULONG Index) { return &((PISID)Sid)->SubAuthority[Index]; }
PUCHAR NTAPI RtlSubAuthorityCountSid(PSID Sid) { return &((PISID)Sid)->SubAuthorityCount; }
PSID_IDENTIFIER_AUTHORITY NTAPI RtlIdentifierAuthoritySid(PSID Sid) { return &((PISID)Sid)->IdentifierAuthority; }
ULONG NTAPI RtlLengthSid(PSID Sid) { return (ULONG)FIELD_OFFSET(SID, SubAuthority[((PISID)Sid)->SubAuthorityCount]); }
BOOLEAN NTAPI RtlValidSid(PSID Sid) { return ((PISID)Sid)->Revision == SID_REVISION; }
BOOLEAN NTAPI RtlEqualSid(PSID First, PSID Second) { return RtlLengthSid(First) == RtlLengthSid(Second) && RtlEqualMemory(First, Second, RtlLengthSid(First)); }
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

VOID NTAPI SepReleaseAcl(PACL CapturedAcl, KPROCESSOR_MODE AccessMode, BOOLEAN CaptureIfKernel) { }
BOOLEAN NTAPI RtlValidAcl(PACL Acl) { return Acl->AclRevision == ACL_REVISION; }

NTSTATUS NTAPI SepCaptureAcl(PACL InputAcl, KPROCESSOR_MODE AccessMode, POOL_TYPE PoolType, BOOLEAN CaptureIfKernel, PACL *CapturedAcl)
{
    *CapturedAcl = InputAcl;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID PrivilegeValue, KPROCESSOR_MODE PreviousMode)
{
    HOST_CHECK(FALSE);
    return FALSE;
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
    return SECURITY_MANDATORY_HIGH_RID;
}

static VOID Set(TOKEN_INFORMATION_CLASS Class, PVOID Pointer, NTSTATUS Expected)
{
    TOKEN Before = Token;
    ULONG64 Outstanding = HostPoolAllocations - HostPoolFrees;
    NTSTATUS Status = NtSetInformationToken(NULL, Class, &Pointer, sizeof(Pointer));

    HOST_CHECK_MSG(Status == Expected, "class %u: status 0x%x, expected 0x%x", Class, Status, Expected);
    HOST_CHECK(Locked == 0);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Outstanding, "class %u: %d blocks more", Class, (int)(HostPoolAllocations - HostPoolFrees - Outstanding));
    if (!NT_SUCCESS(Status)) HOST_CHECK_MSG(RtlEqualMemory(&Before, &Token, sizeof(Token)), "class %u: a failed call changed the token", Class);
}

static VOID Holds(PSID PrimaryGroup, PACL Dacl)
{
    HOST_CHECK(Token.PrimaryGroup != NULL && RtlEqualSid(Token.PrimaryGroup, PrimaryGroup));
    HOST_CHECK((Token.DefaultDacl != NULL) == (Dacl != NULL));
    if (Token.DefaultDacl != NULL && Dacl != NULL)
        HOST_CHECK(Token.DefaultDacl->AclSize == Dacl->AclSize && RtlEqualMemory(Token.DefaultDacl, Dacl, Dacl->AclSize));
}

int main(void)
{
    LONG Fail;

    Token.UserAndGroups = Groups;
    Token.UserAndGroupCount = RTL_NUMBER_OF(Groups);
    Token.IntegrityLevelIndex = MAXULONG;
    Token.TokenLock = &Resource;
    Token.DynamicCharged = 2000 + 12;

    Token.DynamicPart = ExAllocatePoolWithTag(PagedPool, 12, TAG_SE);
    RtlCopyMemory(Token.DynamicPart, &User, 12);
    Token.PrimaryGroup = Token.DynamicPart;

    Set(TokenDefaultDacl, &Small, STATUS_SUCCESS);
    Holds(&User, &Small.Acl);
    Set(TokenPrimaryGroup, &Group, STATUS_SUCCESS);
    Holds(&Group, &Small.Acl);

    for (Fail = 0; Fail < 2; Fail++)
    {
        HostPoolFailAfter = Fail;
        Set(TokenDefaultDacl, NULL, STATUS_INSUFFICIENT_RESOURCES);
        HostPoolFailAfter = Fail;
        Set(TokenPrimaryGroup, &User, STATUS_INSUFFICIENT_RESOURCES);
        HostPoolFailAfter = -1;
        Holds(&Group, &Small.Acl);
    }

    Set(TokenDefaultDacl, &Large, STATUS_ALLOTTED_SPACE_EXCEEDED);
    Holds(&Group, &Small.Acl);
    Set(TokenPrimaryGroup, &User, STATUS_SUCCESS);
    Set(TokenDefaultDacl, &Large, STATUS_SUCCESS);
    Holds(&User, &Large.Acl);
    Set(TokenPrimaryGroup, &Group, STATUS_ALLOTTED_SPACE_EXCEEDED);
    Holds(&User, &Large.Acl);
    Set(TokenDefaultDacl, NULL, STATUS_SUCCESS);
    Holds(&User, NULL);
    HOST_CHECK(Token.DynamicCharged == 2000 + 12);
    ExFreePoolWithTag(Token.DynamicPart, TAG_SE);
    return HOST_CHECK_DONE();
}
