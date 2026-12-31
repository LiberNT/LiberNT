/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A new token has the label its creator names, or one of its creator's level, whatever its own level is
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/seprivilege.c"
#include "ntos/se/sesubject.c"
#include "ntos/se/sesd.c"
#include "ntos/se/seacl.c"
#include "ntos/ob/obsecurity.c"
#include <hostrt.h>

SID_IDENTIFIER_AUTHORITY SeMandatoryLabelAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
PSID SeWorldSid, SeCreatorOwnerSid, SeCreatorGroupSid, SeMediumMandatorySid;
PACL SePublicDefaultDacl, SePublicDefaultUnrestrictedDacl, SePublicOpenDacl, SePublicOpenUnrestrictedDacl;
PACL SeSystemDefaultDacl, SeUnrestrictedDacl;

static SID Self = {SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_LOCAL_SERVICE_RID}};
static SID Other = {SID_REVISION, 1, {SECURITY_WORLD_SID_AUTHORITY}, {SECURITY_WORLD_RID}};
static SID CreatorOwner = {SID_REVISION, 1, {SECURITY_CREATOR_SID_AUTHORITY}, {SECURITY_CREATOR_OWNER_RID}};
static SID CreatorGroup = {SID_REVISION, 1, {SECURITY_CREATOR_SID_AUTHORITY}, {SECURITY_CREATOR_GROUP_RID}};
static SID Labels[3];
static SID_AND_ATTRIBUTES Users[3][2];
static TOKEN Tokens[3], Process;
static struct
{
    DECLSPEC_ALIGN(16) OBJECT_HEADER Header;
    TOKEN Body;
} Object;
C_ASSERT(FIELD_OFFSET(OBJECT_HEADER, Body) % 16 == 0);
static OBJECT_TYPE Types[4];
POBJECT_TYPE ObTypeIndexTable[256];
UCHAR ObHeaderCookie;
POBJECT_TYPE SeTokenObjectType = &Types[0], IoDeviceObjectType = &Types[1], ObpDirectoryObjectType;
static KPROCESSOR_MODE Mode = UserMode;
static PSECURITY_DESCRIPTOR Assigned;

VOID NTAPI CHECK_PAGED_CODE_RTL(char *File, int Line) { }
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return Mode; }
BOOLEAN NTAPI ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait) { return TRUE; }
VOID FASTCALL ExReleaseResourceLite(PERESOURCE Resource) { }
VOID SepAcquireTokenLockShared(PTOKEN Token) { }
VOID SepReleaseTokenLock(PTOKEN Token) { }

ULONG NTAPI SepGetTokenIntegrityRid(PACCESS_TOKEN _Token)
{
    PTOKEN Token = _Token;

    return ((PISID)Token->UserAndGroups[Token->IntegrityLevelIndex].Sid)->SubAuthority[0];
}

static NTSTATUS NTAPI Assign(PVOID Body, SECURITY_OPERATION_CODE Operation, PSECURITY_INFORMATION Information,
                             PSECURITY_DESCRIPTOR Descriptor, PULONG Length, PSECURITY_DESCRIPTOR *Held, POOL_TYPE Pool,
                             PGENERIC_MAPPING Mapping, KPROCESSOR_MODE AccessMode)
{
    HOST_CHECK(Body == &Object.Header.Body && Operation == AssignSecurityDescriptor && Assigned == NULL);
    Assigned = Descriptor;
    return STATUS_SUCCESS;
}

/* The level of the only label of the assigned descriptor and the policy in it, and how many other entries come before it */
static ULONG AssignedLabel(ULONG *Policy, ULONG *Before)
{
    BOOLEAN Present, Defaulted;
    PSYSTEM_MANDATORY_LABEL_ACE Ace;
    PACL Sacl;

    *Policy = *Before = 0;
    if (!NT_SUCCESS(RtlGetSaclSecurityDescriptor(Assigned, &Present, &Sacl, &Defaulted)) || !Present || !Sacl) return 0;
    for (; *Before < Sacl->AceCount; ++*Before)
    {
        if (!NT_SUCCESS(RtlGetAce(Sacl, *Before, (PVOID *)&Ace)) ||
            Ace->Header.AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE) continue;
        HOST_CHECK(*Before == Sacl->AceCount - 1u && Ace->Header.AceFlags == 0);
        *Policy = Ace->Mask;
        return *RtlSubAuthoritySid(&Ace->SidStart, 0);
    }
    return 0;
}

typedef enum { Nothing, Null, Empty, Audit, Label } LIST;

/* Creator makes an object of a type, with a list of its own choice and an owner that is not itself if it asks for them */
static NTSTATUS Create(ULONG Creator, POBJECT_TYPE Type, ULONG Made, LIST List, ULONG Asked, PSID Owner, ULONG Expected)
{
    ULONG64 Buffer[12] = {0};
    SECURITY_DESCRIPTOR Explicit = {SECURITY_DESCRIPTOR_REVISION, 0, 0, Owner};
    const ULONG TypePolicy = Type->SeMandatoryLabelMask;
    ACCESS_STATE State = {0};
    ULONG Policy, Before;
    NTSTATUS Status;

    if (List != Nothing) Explicit.Control = SE_SACL_PRESENT;
    if (List > Null)
    {
        HOST_CHECK(NT_SUCCESS(RtlCreateAcl((PACL)Buffer, sizeof(Buffer), ACL_REVISION)));
        Explicit.Sacl = (PACL)Buffer;
    }
    if (List == Audit) HOST_CHECK(NT_SUCCESS(RtlAddAuditAccessAce((PACL)Buffer, ACL_REVISION, 1, &Other, TRUE, FALSE)));
    if (List == Label)
        HOST_CHECK(NT_SUCCESS(RtlAddMandatoryAce((PACL)Buffer, ACL_REVISION, 0, &Labels[Asked],
                                                 SYSTEM_MANDATORY_LABEL_ACE_TYPE, SYSTEM_MANDATORY_LABEL_NO_EXECUTE_UP)));
    State.SecurityDescriptor = &Explicit;
    State.SubjectSecurityContext.ClientToken = &Tokens[Creator];
    State.SubjectSecurityContext.ImpersonationLevel = SecurityImpersonation;
    State.SubjectSecurityContext.PrimaryToken = &Process;

    Object.Body = Tokens[Made];
    ObpEncodeObjectTypeIndex(&Object.Header, Type);
    Assigned = NULL;
    Status = ObAssignSecurity(&State, NULL, &Object.Header.Body, Type);
    HOST_CHECK(NT_SUCCESS(Status) == (Assigned != NULL));
    if (Assigned != NULL)
    {
        const ULONG Found = AssignedLabel(&Policy, &Before);

        HOST_CHECK_MSG(Found == Expected, "creator %u, token %u, list %d: label 0x%x, not 0x%x", (unsigned)Creator,
                       (unsigned)Made, List, (unsigned)Found, (unsigned)Expected);
        HOST_CHECK_MSG(Policy == (TypePolicy | (List == Label ? SYSTEM_MANDATORY_LABEL_NO_EXECUTE_UP : 0)),
                       "creator %u, token %u, list %d: policy 0x%x", (unsigned)Creator, (unsigned)Made, List, (unsigned)Policy);
        HOST_CHECK(Before == (List == Audit));
        HOST_CHECK(!(((PISECURITY_DESCRIPTOR)Assigned)->Control & (SE_OWNER_DEFAULTED | SE_GROUP_DEFAULTED | SE_DACL_DEFAULTED)));
    }
    SeDeassignSecurity(&Assigned);
    return Status;
}

int main(void)
{
    static const ULONG Levels[] = {SECURITY_MANDATORY_MEDIUM_RID, SECURITY_MANDATORY_HIGH_RID, SECURITY_MANDATORY_SYSTEM_RID};
    const ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG Creator, Made, Asked, i;
    LIST List;

    SeCreatorOwnerSid = &CreatorOwner;
    SeCreatorGroupSid = &CreatorGroup;
    for (i = 0; i < RTL_NUMBER_OF(Tokens); i++)
    {
        Labels[i].Revision = SID_REVISION;
        Labels[i].SubAuthorityCount = 1;
        Labels[i].IdentifierAuthority = SeMandatoryLabelAuthority;
        Labels[i].SubAuthority[0] = Levels[i];
        Users[i][0].Sid = &Self;
        Users[i][1].Sid = &Labels[i];
        Tokens[i].TokenType = TokenImpersonation;
        Tokens[i].ImpersonationLevel = SecurityImpersonation;
        Tokens[i].UserAndGroups = Users[i];
        Tokens[i].UserAndGroupCount = 2;
        Tokens[i].IntegrityLevelIndex = 1;
        Tokens[i].PrimaryGroup = &Self;
    }
    SeMediumMandatorySid = &Labels[0];
    Process = Tokens[2];

    for (i = 0; i < RTL_NUMBER_OF(Types); i++)
    {
        ObTypeIndexTable[i + 2] = &Types[i];
        Types[i].Index = i + 2;
        Types[i].TypeInfo.SecurityProcedure = Assign;
    }
    Types[0].SeMandatoryLabelMask = SYSTEM_MANDATORY_LABEL_NO_WRITE_UP;
    Types[3].SeMandatoryLabelMask = SYSTEM_MANDATORY_LABEL_NO_WRITE_UP | SYSTEM_MANDATORY_LABEL_NO_READ_UP;

    for (Creator = 0; Creator < RTL_NUMBER_OF(Tokens); Creator++)
    {
        /* The creator holds the privilege for the audit list, not the one for a label above itself */
        Tokens[Creator].Privileges.Present = Tokens[Creator].Privileges.Enabled = SEP_PRIVILEGE_BIT(SE_SECURITY_PRIVILEGE);
        for (Made = 0; Made < RTL_NUMBER_OF(Tokens); Made++)
        {
            for (List = Nothing; List < Label; List++)
            {
                HOST_CHECK(Create(Creator, SeTokenObjectType, Made, List, 0, NULL, Levels[Creator]) == STATUS_SUCCESS);
                HOST_CHECK(Create(Creator, SeTokenObjectType, Made, List, 0, &Other, 0) == STATUS_INVALID_OWNER);
            }
            for (Asked = 0; Asked < RTL_NUMBER_OF(Tokens); Asked++)
            {
                const NTSTATUS Status = Create(Creator, SeTokenObjectType, Made, Label, Asked, NULL, Levels[Asked]);

                HOST_CHECK_MSG(Status == (Asked > Creator ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS),
                               "level %u makes a token of level %u, asks for %u: 0x%x",
                               (unsigned)Creator, (unsigned)Made, (unsigned)Asked, (unsigned)Status);
                HOST_CHECK(Create(Creator, SeTokenObjectType, Made, Label, Asked, &Other, 0) ==
                           (Asked > Creator ? STATUS_PRIVILEGE_NOT_HELD : STATUS_INVALID_OWNER));
            }
        }

        /* Nothing else is put above its creator, the owner of a device being the only thing its creator is not asked about */
        for (Asked = 0; Asked < RTL_NUMBER_OF(Tokens); Asked++)
        {
            const NTSTATUS Expected = (Asked > Creator) ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS;

            HOST_CHECK(Create(Creator, &Types[2], 0, Label, Asked, NULL, Levels[Asked]) == Expected);
            HOST_CHECK(Create(Creator, &Types[3], 0, Label, Asked, NULL, Levels[Asked]) == Expected);
            HOST_CHECK(Create(Creator, IoDeviceObjectType, 0, Label, Asked, &Other, Levels[Asked]) == Expected);
        }
        HOST_CHECK(Create(Creator, &Types[2], 0, Nothing, 0, NULL, 0) == STATUS_SUCCESS);
        HOST_CHECK(Create(Creator, &Types[3], 0, Nothing, 0, NULL, Levels[Creator]) == STATUS_SUCCESS);
    }
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return HOST_CHECK_DONE();
}
