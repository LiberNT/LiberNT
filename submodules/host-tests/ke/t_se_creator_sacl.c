/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The privileges a creator needs to name the system list of a new object, or to put it above itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/seprivilege.c"
#include "ntos/se/sesubject.c"
#include "ntos/se/sesd.c"
#include "ntos/se/seacl.c"
#include <hostrt.h>

#define OWN_LEVEL SECURITY_MANDATORY_HIGH_RID
#define ABOVE SECURITY_MANDATORY_SYSTEM_RID
#define SACL_PRIVILEGE 1
#define LABEL_PRIVILEGE 2

SID_IDENTIFIER_AUTHORITY SeMandatoryLabelAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
PSID SeWorldSid, SeCreatorOwnerSid, SeCreatorGroupSid;
PACL SePublicDefaultDacl, SePublicDefaultUnrestrictedDacl, SePublicOpenDacl, SePublicOpenUnrestrictedDacl;
PACL SeSystemDefaultDacl, SeUnrestrictedDacl;

static SID Self = {SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_LOCAL_SERVICE_RID}};
static SID Other = {SID_REVISION, 1, {SECURITY_WORLD_SID_AUTHORITY}, {SECURITY_WORLD_RID}};
static SID CreatorOwner = {SID_REVISION, 1, {SECURITY_CREATOR_SID_AUTHORITY}, {SECURITY_CREATOR_OWNER_RID}};
static SID CreatorGroup = {SID_REVISION, 1, {SECURITY_CREATOR_SID_AUTHORITY}, {SECURITY_CREATOR_GROUP_RID}};
static SID_AND_ATTRIBUTES User = {&Self, 0};
static TOKEN Primary, Client;
static ULONG64 ThreadBuffer[(sizeof(ETHREAD) + 7) / 8], ProcessBuffer[(sizeof(EPROCESS) + 7) / 8];
static SECURITY_IMPERSONATION_LEVEL Level;
static BOOLEAN IsWearing;
static KPROCESSOR_MODE Mode = UserMode;
static ULONG64 Buffers[2][32];

VOID NTAPI CHECK_PAGED_CODE_RTL(char *File, int Line) { }
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return Mode; }
PEPROCESS NTAPI PsGetCurrentProcess(VOID) { return (PEPROCESS)ProcessBuffer; }
HANDLE NTAPI PsGetProcessId(PEPROCESS Process) { return NULL; }
PACCESS_TOKEN NTAPI PsReferencePrimaryToken(PEPROCESS Process) { return &Primary; }
VOID NTAPI PsDereferencePrimaryToken(PACCESS_TOKEN Token) { }
BOOLEAN NTAPI ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait) { return TRUE; }
VOID FASTCALL ExReleaseResourceLite(PERESOURCE Resource) { }
VOID SepAcquireTokenLockShared(PTOKEN Token) { }
VOID SepReleaseTokenLock(PTOKEN Token) { }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return 1; }

/* The process is above every object of the test, so that only the client can be too low */
ULONG NTAPI SepGetTokenIntegrityRid(PACCESS_TOKEN Token)
{
    return (Token == &Client || !IsWearing) ? OWN_LEVEL : SECURITY_MANDATORY_PROTECTED_PROCESS_RID;
}

PACCESS_TOKEN NTAPI PsReferenceImpersonationToken(PETHREAD Thread, PBOOLEAN CopyOnOpen, PBOOLEAN EffectiveOnly,
                                                  PSECURITY_IMPERSONATION_LEVEL ImpersonationLevel)
{
    *CopyOnOpen = *EffectiveOnly = FALSE;
    *ImpersonationLevel = Level;
    return IsWearing ? &Client : NULL;
}

static VOID Put(PACL Acl, UCHAR Type, UCHAR Flags, UCHAR Authority, ULONG Rid)
{
    ULONG *Entry = (ULONG *)((PUCHAR)Acl + Acl->AclSize);

    Entry[0] = Type | Flags << 8 | 20 << 16;
    Entry[1] = SYSTEM_MANDATORY_LABEL_NO_WRITE_UP;
    Entry[2] = 0x101;
    Entry[3] = (ULONG)Authority << 24;
    Entry[4] = Rid;
    Acl->AclSize += 20;
    Acl->AceCount++;
}

static PACL Begin(ULONG Which)
{
    PACL Acl = (PACL)Buffers[Which];

    RtlZeroMemory(Buffers[Which], sizeof(Buffers[Which]));
    Acl->AclRevision = ACL_REVISION;
    Acl->AclSize = sizeof(ACL);
    return Acl;
}

/* What the caller names, what the container above hands down, and the privileges it takes */
static const struct
{
    const char *Name;
    SECURITY_DESCRIPTOR_CONTROL Control;
    struct { UCHAR Type, Flags, Authority; ULONG Rid; } Named[2], Above;
    BOOLEAN IsNull;
    ULONG Needs;
} Cases[] =
{
    {"nothing", 0, {{0}}, {0}, FALSE, 0},
    {"empty", SE_SACL_PRESENT, {{0}}, {0}, FALSE, SACL_PRIVILEGE},
    {"null", SE_SACL_PRESENT, {{0}}, {0}, TRUE, SACL_PRIVILEGE},
    {"audit", SE_SACL_PRESENT, {{SYSTEM_AUDIT_ACE_TYPE, SUCCESSFUL_ACCESS_ACE_FLAG, 1, 0}}, {0}, FALSE, SACL_PRIVILEGE},
    {"lower label", SE_SACL_PRESENT, {{SYSTEM_MANDATORY_LABEL_ACE_TYPE, 0, 16, OWN_LEVEL - 1}}, {0}, FALSE, 0},
    {"own label", SE_SACL_PRESENT, {{SYSTEM_MANDATORY_LABEL_ACE_TYPE, 0, 16, OWN_LEVEL}}, {0}, FALSE, 0},
    {"higher label", SE_SACL_PRESENT, {{SYSTEM_MANDATORY_LABEL_ACE_TYPE, 0, 16, ABOVE}}, {0}, FALSE, LABEL_PRIVILEGE},
    {"policy", SE_SACL_PRESENT, {{SYSTEM_SCOPED_POLICY_ID_ACE_TYPE, 0, 17, 1}}, {0}, FALSE, SACL_PRIVILEGE},
    {"audit and higher label", SE_SACL_PRESENT, {{SYSTEM_AUDIT_ACE_TYPE, SUCCESSFUL_ACCESS_ACE_FLAG, 1, 0},
     {SYSTEM_MANDATORY_LABEL_ACE_TYPE, 0, 16, ABOVE}}, {0}, FALSE, SACL_PRIVILEGE | LABEL_PRIVILEGE},
    {"defaulted audit", SE_SACL_PRESENT | SE_SACL_DEFAULTED,
     {{SYSTEM_AUDIT_ACE_TYPE, SUCCESSFUL_ACCESS_ACE_FLAG, 1, 0}}, {0}, FALSE, SACL_PRIVILEGE},
    {"defaulted null", SE_SACL_PRESENT | SE_SACL_DEFAULTED, {{0}}, {0}, TRUE, SACL_PRIVILEGE},
    {"defaulted higher label", SE_SACL_PRESENT | SE_SACL_DEFAULTED, {{SYSTEM_MANDATORY_LABEL_ACE_TYPE, 0, 16, ABOVE}},
     {0}, FALSE, LABEL_PRIVILEGE},
    {"higher label for others", SE_SACL_PRESENT, {{SYSTEM_MANDATORY_LABEL_ACE_TYPE,
     INHERIT_ONLY_ACE | CONTAINER_INHERIT_ACE, 16, ABOVE}}, {0}, FALSE, LABEL_PRIVILEGE},
    {"two labels", SE_SACL_PRESENT, {{SYSTEM_MANDATORY_LABEL_ACE_TYPE, 0, 16, OWN_LEVEL},
     {SYSTEM_MANDATORY_LABEL_ACE_TYPE, 0, 16, ABOVE}}, {0}, FALSE, 0},
    {"container with higher label", 0, {{0}}, {SYSTEM_MANDATORY_LABEL_ACE_TYPE, CONTAINER_INHERIT_ACE, 16, ABOVE},
     FALSE, LABEL_PRIVILEGE},
    {"container with own label", 0, {{0}}, {SYSTEM_MANDATORY_LABEL_ACE_TYPE, CONTAINER_INHERIT_ACE, 16, OWN_LEVEL},
     FALSE, 0},
    {"container with audit", 0, {{0}}, {SYSTEM_AUDIT_ACE_TYPE, SUCCESSFUL_ACCESS_ACE_FLAG | CONTAINER_INHERIT_ACE, 1, 0},
     FALSE, 0},
};

static NTSTATUS Create(ULONG Case, PSID Owner, ULONG Flags)
{
    static GENERIC_MAPPING Mapping = {READ_CONTROL, WRITE_DAC, SYNCHRONIZE, STANDARD_RIGHTS_ALL};
    SECURITY_DESCRIPTOR Asked = {SECURITY_DESCRIPTOR_REVISION, 0, Cases[Case].Control, Owner, &Self};
    SECURITY_DESCRIPTOR Above = {SECURITY_DESCRIPTOR_REVISION, 0, SE_SACL_PRESENT, &Self, &Self};
    SECURITY_SUBJECT_CONTEXT Subject;
    PSECURITY_DESCRIPTOR New = NULL;
    NTSTATUS Status;
    ULONG i;

    Asked.Sacl = Cases[Case].IsNull ? NULL : Begin(0);
    for (i = 0; i < 2 && Cases[Case].Named[i].Type; i++)
        Put(Asked.Sacl, Cases[Case].Named[i].Type, Cases[Case].Named[i].Flags, Cases[Case].Named[i].Authority,
            Cases[Case].Named[i].Rid);
    if (!(Cases[Case].Control & SE_SACL_PRESENT))
        Asked.Sacl = NULL;
    Above.Sacl = Begin(1);
    if (Cases[Case].Above.Type)
        Put(Above.Sacl, Cases[Case].Above.Type, Cases[Case].Above.Flags, Cases[Case].Above.Authority, Cases[Case].Above.Rid);

    SeCaptureSubjectContext(&Subject);
    Status = SeAssignSecurityEx(&Above, &Asked, &New, NULL, TRUE, Flags, &Subject, &Mapping, PagedPool);
    SeReleaseSubjectContext(&Subject);
    HOST_CHECK(NT_SUCCESS(Status) == (New != NULL));
    SeDeassignSecurity(&New);
    return Status;
}

int main(void)
{
    const ULONG64 Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG Case, Has;
    LONG Worn;

    SeCreatorOwnerSid = &CreatorOwner;
    SeCreatorGroupSid = &CreatorGroup;
    Primary.TokenType = TokenPrimary;
    Client.TokenType = TokenImpersonation;
    Primary.UserAndGroups = Client.UserAndGroups = &User;
    Primary.UserAndGroupCount = Client.UserAndGroupCount = 1;
    Primary.PrimaryGroup = Client.PrimaryGroup = &Self;

    for (Worn = -1; Worn <= SecurityDelegation; Worn++)
    {
        IsWearing = Worn >= 0;
        Level = Client.ImpersonationLevel = IsWearing ? Worn : 0;
        for (Has = 0; Has < 4; Has++)
        {
            ULONG64 Held = ((Has & SACL_PRIVILEGE) ? SEP_PRIVILEGE_BIT(SE_SECURITY_PRIVILEGE) : 0) |
                           ((Has & LABEL_PRIVILEGE) ? SEP_PRIVILEGE_BIT(SE_RELABEL_PRIVILEGE) : 0);
            const ULONG Lent = (IsWearing && Worn < SecurityImpersonation) ? 0 : Has;

            /* Whoever is not asked has every privilege */
            Primary.Privileges.Present = Primary.Privileges.Enabled = IsWearing ? ~0ull : Held;
            Client.Privileges.Present = Client.Privileges.Enabled = Held;

            for (Case = 0; Case < RTL_NUMBER_OF(Cases); Case++)
            {
                const BOOLEAN IsAllowed = !(Cases[Case].Needs & ~Lent);
                NTSTATUS Status = Create(Case, NULL, 0);

                HOST_CHECK_MSG(Status == (IsAllowed ? STATUS_SUCCESS : STATUS_PRIVILEGE_NOT_HELD),
                               "%s, level %d, privileges %u: 0x%x", Cases[Case].Name, (int)Worn, (unsigned)Has,
                               (unsigned)Status);

                /* The list is looked at before the owner, and either check can be left out without the other */
                Status = Create(Case, &Other, 0);
                HOST_CHECK_MSG(Status == (IsAllowed ? STATUS_INVALID_OWNER : STATUS_PRIVILEGE_NOT_HELD),
                               "%s, level %d, privileges %u, foreign owner: 0x%x", Cases[Case].Name, (int)Worn,
                               (unsigned)Has, (unsigned)Status);
                HOST_CHECK(Create(Case, NULL, SEF_AVOID_PRIVILEGE_CHECK) == STATUS_SUCCESS);
                HOST_CHECK(Create(Case, &Other, SEF_AVOID_PRIVILEGE_CHECK) == STATUS_INVALID_OWNER);
                HOST_CHECK(Create(Case, &Other, SEF_AVOID_OWNER_CHECK) ==
                           (IsAllowed ? STATUS_SUCCESS : STATUS_PRIVILEGE_NOT_HELD));

                Mode = KernelMode;
                HOST_CHECK(Create(Case, &Other, 0) == STATUS_SUCCESS);
                Mode = UserMode;
            }
        }
    }
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return HOST_CHECK_DONE();
}
