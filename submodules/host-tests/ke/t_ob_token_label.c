/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A creator may make a token above itself, but not name a label above itself, for a token or anything else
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
static OBJECT_TYPE Types[3];
POBJECT_TYPE SeTokenObjectType = &Types[0], IoDeviceObjectType = &Types[1], ObpDirectoryObjectType;
static KPROCESSOR_MODE Mode = UserMode;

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

static ULONG LabelOf(PSECURITY_DESCRIPTOR Descriptor)
{
    BOOLEAN Present, Defaulted;
    PACE_HEADER Ace;
    PACL Sacl;

    if (!NT_SUCCESS(RtlGetSaclSecurityDescriptor(Descriptor, &Present, &Sacl, &Defaulted)) || !Present || !Sacl ||
        Sacl->AceCount != 1 || !NT_SUCCESS(RtlGetAce(Sacl, 0, (PVOID *)&Ace)) ||
        Ace->AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE)
    {
        return 0;
    }
    return *RtlSubAuthoritySid(&((PSYSTEM_MANDATORY_LABEL_ACE)Ace)->SidStart, 0);
}

/* Creator makes an object of a type, with a label of its own choice and an owner that is not itself if it asks for them */
static NTSTATUS Create(ULONG Creator, POBJECT_TYPE Type, ULONG Made, LONG Asked, PSID Owner, ULONG Expected)
{
    ULONG64 Buffer[8] = {0};
    SECURITY_DESCRIPTOR Explicit = {SECURITY_DESCRIPTOR_REVISION, 0, 0, Owner};
    PSECURITY_DESCRIPTOR New = NULL;
    ACCESS_STATE State = {0};
    NTSTATUS Status;

    if (Asked >= 0)
    {
        HOST_CHECK(NT_SUCCESS(RtlCreateAcl((PACL)Buffer, sizeof(Buffer), ACL_REVISION)));
        HOST_CHECK(NT_SUCCESS(RtlAddMandatoryAce((PACL)Buffer, ACL_REVISION, 0, &Labels[Asked],
                                                 SYSTEM_MANDATORY_LABEL_ACE_TYPE, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP)));
        Explicit.Control = SE_SACL_PRESENT;
        Explicit.Sacl = (PACL)Buffer;
    }
    State.SecurityDescriptor = &Explicit;
    State.SubjectSecurityContext.ClientToken = &Tokens[Creator];
    State.SubjectSecurityContext.ImpersonationLevel = SecurityImpersonation;
    State.SubjectSecurityContext.PrimaryToken = &Process;

    Status = ObpBuildAssignedDescriptor(&State, NULL, &Tokens[Made], Type, &New);
    HOST_CHECK(NT_SUCCESS(Status) == (New != NULL));
    if (New != NULL && Expected != 0)
        HOST_CHECK_MSG(LabelOf(New) == Expected, "label 0x%x, not 0x%x", (unsigned)LabelOf(New), (unsigned)Expected);
    SeDeassignSecurity(&New);
    return Status;
}

int main(void)
{
    static const ULONG Levels[] = {SECURITY_MANDATORY_MEDIUM_RID, SECURITY_MANDATORY_HIGH_RID, SECURITY_MANDATORY_SYSTEM_RID};
    const ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG Creator, Made, i;
    LONG Asked;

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

    for (Creator = 0; Creator < RTL_NUMBER_OF(Tokens); Creator++)
    {
        for (Made = 0; Made < RTL_NUMBER_OF(Tokens); Made++)
        {
            for (Asked = -1; Asked < (LONG)RTL_NUMBER_OF(Tokens); Asked++)
            {
                /* FIXME: only looked at where the level of the token is also the label that is due */
                const LONG Due = (Asked < 0) ? (LONG)Creator : Asked;
                const BOOLEAN TooHigh = (Asked > (LONG)Creator);
                NTSTATUS Status = Create(Creator, SeTokenObjectType, Made, Asked, NULL, (Due == (LONG)Made) ? Levels[Made] : 0);

                HOST_CHECK_MSG(Status == (TooHigh ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS),
                               "level %u makes a token of level %u, asks for %d: 0x%x",
                               (unsigned)Creator, (unsigned)Made, (int)Asked, (unsigned)Status);
                HOST_CHECK(Create(Creator, SeTokenObjectType, Made, Asked, &Other, 0) ==
                           (TooHigh ? STATUS_PRIVILEGE_NOT_HELD : STATUS_INVALID_OWNER));
            }
        }

        /* Nothing else is put above its creator, the owner of a device being the only thing its creator is not asked about */
        for (Asked = 0; Asked < (LONG)RTL_NUMBER_OF(Tokens); Asked++)
        {
            const NTSTATUS Expected = (Asked > (LONG)Creator) ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS;

            HOST_CHECK(Create(Creator, &Types[2], 0, Asked, NULL, Levels[Asked]) == Expected);
            HOST_CHECK(Create(Creator, IoDeviceObjectType, 0, Asked, &Other, Levels[Asked]) == Expected);
        }
    }
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return HOST_CHECK_DONE();
}
