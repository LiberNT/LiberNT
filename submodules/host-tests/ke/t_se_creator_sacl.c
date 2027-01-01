/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a creator needs to name the system list of a new object, and which entries setting it changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/seprivilege.c"
#include "ntos/se/sesubject.c"
#include "ntos/se/seaccesschk.c"
#include "ntos/se/sesd.c"
#include "ntos/se/seacl.c"
#include "ntos/se/sesid.c"
#include <hostrt.h>

#define OWN_LEVEL SECURITY_MANDATORY_HIGH_RID
#define ABOVE SECURITY_MANDATORY_SYSTEM_RID
#define SACL_PRIVILEGE 1
#define LABEL_PRIVILEGE 2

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
    if (Type == SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE)
    {
        /* An attribute with the name "A" and one number, each named by its offset */
        Entry[0] += 32 << 16;
        Entry[5] = 20;
        Entry[6] = CLAIM_SECURITY_ATTRIBUTE_TYPE_INT64;
        Entry[8] = 1;
        Entry[9] = 24;
        Entry[10] = L'A';
    }
    Acl->AclSize += Entry[0] >> 16;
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

/* A list is written with one digit for each entry, the place of its type in here */
static const UCHAR Types[] = {0, SYSTEM_AUDIT_ACE_TYPE, SYSTEM_MANDATORY_LABEL_ACE_TYPE, SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE,
                              SYSTEM_SCOPED_POLICY_ID_ACE_TYPE, SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE};

static ULONG ListOf(PSECURITY_DESCRIPTOR Descriptor)
{
    BOOLEAN Present, Defaulted;
    PACE_HEADER Ace;
    ULONG i, Type, List = 0;
    PACL Sacl;

    if (!NT_SUCCESS(RtlGetSaclSecurityDescriptor(Descriptor, &Present, &Sacl, &Defaulted)) || !Present || !Sacl) return 0;
    for (i = 0; i < Sacl->AceCount; i++)
    {
        HOST_CHECK(NT_SUCCESS(RtlGetAce(Sacl, i, (PVOID *)&Ace)));
        for (Type = RTL_NUMBER_OF(Types) - 1; Type && Types[Type] != Ace->AceType; Type--);
        List = List << 4 | Type;
    }
    return List;
}

static VOID PutList(PACL Acl, ULONG List)
{
    LONG Shift;

    for (Shift = 28; Shift >= 0; Shift -= 4)
    {
        const ULONG Type = List >> Shift & 0xF;

        if (Type) Put(Acl, Types[Type], Type == 1 ? SUCCESSFUL_ACCESS_ACE_FLAG : 0, Type == 2 ? 16 : 1, Type == 2 ? OWN_LEVEL : 0);
    }
}

/* A part of the list is changed by whoever names that part, and stays as it was held otherwise */
static VOID TestParts(void)
{
    static GENERIC_MAPPING Mapping = {READ_CONTROL, WRITE_DAC, SYNCHRONIZE, STANDARD_RIGHTS_ALL};
    static const struct { SECURITY_INFORMATION Information; ULONG Held, Given, Due; } Sets[] =
    {
        {SACL_SECURITY_INFORMATION, 0x0, 0x12, 0x1},
        {SACL_SECURITY_INFORMATION, 0x0, 0x31, 0x1},
        {SACL_SECURITY_INFORMATION, 0x0, 0x2, 0x0},
        {SACL_SECURITY_INFORMATION, 0x1, 0x5, 0x0},
        {SACL_SECURITY_INFORMATION, 0x12, 0x1, 0x12},
        {SACL_SECURITY_INFORMATION, 0x12, 0x4, 0x2},
        {SACL_SECURITY_INFORMATION, 0x14, 0x12, 0x14},
        {SACL_SECURITY_INFORMATION, 0x123, 0x0, 0x23},
        {SACL_SECURITY_INFORMATION, 0x32, 0x11, 0x1123},
        {SACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION, 0x0, 0x213, 0x12},
        {SACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION, 0x23, 0x1, 0x13},
        {LABEL_SECURITY_INFORMATION, 0x1, 0x123, 0x12},
        {LABEL_SECURITY_INFORMATION, 0x13, 0x2, 0x123},
        {LABEL_SECURITY_INFORMATION, 0x12, 0x1, 0x1},
        {ATTRIBUTE_SECURITY_INFORMATION, 0x12, 0x3, 0x123},
        {SCOPE_SECURITY_INFORMATION, 0x12, 0x43, 0x124},
    };
    SECURITY_DESCRIPTOR Descriptors[2];
    PSECURITY_DESCRIPTOR Object;
    NTSTATUS Status;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Sets); i++)
    {
        for (j = 0; j < 2; j++)
        {
            RtlCreateSecurityDescriptor(&Descriptors[j], SECURITY_DESCRIPTOR_REVISION);
            Descriptors[j].Sacl = Begin(j);
            Descriptors[j].Control |= (j && !Sets[i].Held) ? 0 : SE_SACL_PRESENT;
            Descriptors[j].Owner = Descriptors[j].Group = &Self;
            PutList(Descriptors[j].Sacl, j ? Sets[i].Held : Sets[i].Given);
        }
        Object = &Descriptors[1];
        Status = SeSetSecurityDescriptorInfo(NULL, (PSECURITY_INFORMATION)&Sets[i].Information, &Descriptors[0], &Object,
                                             PagedPool, &Mapping);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && ListOf(Object) == Sets[i].Due, "set %u: 0x%x, list 0x%x, not 0x%x",
                       (unsigned)i, (unsigned)Status, (unsigned)ListOf(Object), (unsigned)Sets[i].Due);
        if (Object != &Descriptors[1]) ExFreePoolWithTag(Object, 0);
    }
}

/* A trust label is named by whoever is trusted at least as far, whatever its privileges are */
static VOID TestTrust(void)
{
    static GENERIC_MAPPING Mapping = {READ_CONTROL, WRITE_DAC, SYNCHRONIZE, STANDARD_RIGHTS_ALL};
    static SID Levels[4][2];
    static const ULONG Rids[4][2] = {{0, 0}, {0, 0}, {512, 1024}, {1024, 8192}};
    const SECURITY_INFORMATION Set[] = {PROCESS_TRUST_LABEL_SECURITY_INFORMATION,
                                        PROCESS_TRUST_LABEL_SECURITY_INFORMATION | SACL_SECURITY_INFORMATION,
                                        SACL_SECURITY_INFORMATION};
    SECURITY_DESCRIPTOR Asked = {SECURITY_DESCRIPTOR_REVISION, 0, SE_SACL_PRESENT, &Self, &Self};
    SECURITY_DESCRIPTOR Plain = {SECURITY_DESCRIPTOR_REVISION, 0, 0, &Self, &Self};
    SECURITY_SUBJECT_CONTEXT Subject;
    PSECURITY_DESCRIPTOR New;
    ULONG Mine, Worn, Named, Flags, i;
    PSYSTEM_PROCESS_TRUST_LABEL_ACE Ace;
    NTSTATUS Status, Expected;

    for (i = 0; i < RTL_NUMBER_OF(Levels); i++)
    {
        PISID Sid = (PISID)Levels[i];

        Sid->Revision = SID_REVISION;
        Sid->SubAuthorityCount = 2;
        Sid->IdentifierAuthority.Value[5] = 19;
        Sid->SubAuthority[0] = Rids[i][0];
        Sid->SubAuthority[1] = Rids[i][1];
    }
    Level = Client.ImpersonationLevel = SecurityImpersonation;
    Client.Privileges.Present = Client.Privileges.Enabled = Primary.Privileges.Present = Primary.Privileges.Enabled = ~0ull;

    /* The first level is none for the process, no client at all, and a label of another authority; a client's second is none */
    for (i = 0; i < 4 * 4 * 4 * 2; i++)
    {
        Mine = i % 4;
        Worn = i / 4 % 4;
        Named = i / 16 % 4;
        Flags = i / 64 ? SEF_AVOID_PRIVILEGE_CHECK | SEF_AVOID_OWNER_CHECK : 0;
        Mode = i / 64 ? KernelMode : UserMode;
        IsWearing = Worn != 0;
        Primary.TrustLevelSid = Mine ? Levels[Mine] : NULL;
        Client.TrustLevelSid = Worn > 1 ? Levels[Worn] : NULL;
        Expected = (Named && Named <= Mine && (!Worn || (Worn > 1 && Named <= Worn))) ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;

        Asked.Sacl = Begin(0);
        Asked.Sacl->AclSize = sizeof(ACL) + 24;
        Asked.Sacl->AceCount = 1;
        Ace = (PSYSTEM_PROCESS_TRUST_LABEL_ACE)(Asked.Sacl + 1);
        Ace->Header.AceType = SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE;
        Ace->Header.AceSize = 24;
        Ace->Mask = READ_CONTROL;
        RtlCopyMemory(&Ace->SidStart, Levels[Named], 16);
        if (!Named) ((PISID)&Ace->SidStart)->IdentifierAuthority.Value[5] = 1;

        SeCaptureSubjectContext(&Subject);
        New = NULL;
        Status = SeAssignSecurityEx(NULL, &Asked, &New, NULL, FALSE, Flags, &Subject, &Mapping, PagedPool);
        SeReleaseSubjectContext(&Subject);
        HOST_CHECK_MSG(Status == Expected && (New ? ListOf(New) : 0x5) == 0x5, "process %u, client %u, label %u: 0x%x, not 0x%x",
                       (unsigned)Mine, (unsigned)Worn, (unsigned)Named, (unsigned)Status, (unsigned)Expected);
        SeDeassignSecurity(&New);

        for (Flags = 0; Flags < RTL_NUMBER_OF(Set); Flags++)
        {
            const NTSTATUS Due = Flags < 2 ? Expected : STATUS_SUCCESS;

            New = &Plain;
            Status = SeSetSecurityDescriptorInfo(NULL, (PSECURITY_INFORMATION)&Set[Flags], &Asked, &New, PagedPool, &Mapping);
            HOST_CHECK_MSG(Status == Due && ListOf(New) == (NT_SUCCESS(Due) && Flags < 2 ? 0x5 : 0),
                           "process %u, client %u, label %u, set %u: 0x%x, list 0x%x", (unsigned)Mine, (unsigned)Worn,
                           (unsigned)Named, (unsigned)Flags, (unsigned)Status, (unsigned)ListOf(New));
            if (New != &Plain) ExFreePoolWithTag(New, 0);
        }
    }
    Mode = UserMode;
    Primary.TrustLevelSid = Client.TrustLevelSid = NULL;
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
    TestParts();
    TestTrust();
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return HOST_CHECK_DONE();
}
