/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whose privileges count for a thread that wears the token of a client, by the level it wears it at
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/seprivilege.c"
#include "ntos/se/sesubject.c"
#include "ntos/se/sesd.c"
#include "ntos/se/seacl.c"
#include <hostrt.h>

#define ALL_PRIVILEGES (~0ull)
#define UNTOUCHED 0x5

POBJECT_TYPE SeTokenObjectType;
SID_IDENTIFIER_AUTHORITY SeMandatoryLabelAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
PSID SeWorldSid;
PACL SePublicDefaultDacl, SePublicDefaultUnrestrictedDacl, SePublicOpenDacl, SePublicOpenUnrestrictedDacl;
PACL SeSystemDefaultDacl, SeUnrestrictedDacl;

static SID Self = {SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_LOCAL_SERVICE_RID}};
static SID Other = {SID_REVISION, 1, {SECURITY_WORLD_SID_AUTHORITY}, {SECURITY_WORLD_RID}};
static SID Server = {SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_NETWORK_SERVICE_RID}};
static SID_AND_ATTRIBUTES ClientUser = {&Self, 0}, ServerUser = {&Server, 0};
static ULONG ClientList[] = {ACL_REVISION | (sizeof(ACL) + 20) << 16, 1, 20 << 16, SYNCHRONIZE, 0x101, 0x01000000, 0};
static ULONG ServerList[] = {ACL_REVISION | sizeof(ACL) << 16, 0};
static TOKEN Primary, Client;
static ULONG64 ThreadBuffer[(sizeof(ETHREAD) + 7) / 8], ProcessBuffer[(sizeof(EPROCESS) + 7) / 8];
static BOOLEAN IsWearing;
static SECURITY_IMPERSONATION_LEVEL Level;
static KPROCESSOR_MODE Mode = UserMode;
static LONG References, Locks;

VOID NTAPI CHECK_PAGED_CODE_RTL(char *File, int Line) { }
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return Mode; }
PEPROCESS NTAPI PsGetCurrentProcess(VOID) { return (PEPROCESS)ProcessBuffer; }
HANDLE NTAPI PsGetProcessId(PEPROCESS Process) { return NULL; }
PACCESS_TOKEN NTAPI PsReferencePrimaryToken(PEPROCESS Process) { References++; return &Primary; }
VOID NTAPI PsDereferencePrimaryToken(PACCESS_TOKEN Token) { HOST_CHECK(Token == &Primary); References--; }
BOOLEAN NTAPI ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait) { Locks++; return TRUE; }
VOID FASTCALL ExReleaseResourceLite(PERESOURCE Resource) { HOST_CHECK(Locks > 0); Locks--; }
VOID SepAcquireTokenLockShared(PTOKEN Token) { Locks++; }
VOID SepReleaseTokenLock(PTOKEN Token) { HOST_CHECK(Locks > 0); Locks--; }
ULONG NTAPI SepGetTokenIntegrityRid(PACCESS_TOKEN Token) { return SECURITY_MANDATORY_SYSTEM_RID; }

PACCESS_TOKEN NTAPI PsReferenceImpersonationToken(PETHREAD Thread, PBOOLEAN CopyOnOpen, PBOOLEAN EffectiveOnly,
                                                  PSECURITY_IMPERSONATION_LEVEL ImpersonationLevel)
{
    if (!IsWearing)
        return NULL;
    *CopyOnOpen = *EffectiveOnly = FALSE;
    *ImpersonationLevel = Level;
    References++;
    return &Client;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    HOST_CHECK(DesiredAccess == TOKEN_QUERY && AccessMode == Mode);
    References++;
    *Object = &Client;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &Client);
    References--;
    return 1;
}

static VOID Wear(ULONG64 ProcessHas, ULONG64 ClientHas, LONG WornLevel)
{
    Primary.TokenType = TokenPrimary;
    Primary.Privileges.Present = Primary.Privileges.Enabled = ProcessHas;
    Client.TokenType = TokenImpersonation;
    Client.Privileges.Present = Client.Privileges.Enabled = ClientHas;
    Primary.UserAndGroups = &ServerUser;
    Client.UserAndGroups = &ClientUser;
    Primary.UserAndGroupCount = Client.UserAndGroupCount = 1;
    Primary.PrimaryGroup = &Server;
    Client.PrimaryGroup = &Self;
    Primary.DefaultDacl = (PACL)ServerList;
    Client.DefaultDacl = (PACL)ClientList;
    IsWearing = WornLevel >= 0;
    Level = Client.ImpersonationLevel = IsWearing ? (SECURITY_IMPERSONATION_LEVEL)WornLevel : SecurityAnonymous;
}

static BOOLEAN CheckSet(KPROCESSOR_MODE AccessMode, ULONG Control, PULONG Attributes)
{
    PRIVILEGE_SET Set = {1, Control, {{SeDebugPrivilege, UNTOUCHED}}};
    SECURITY_SUBJECT_CONTEXT Subject;
    BOOLEAN Holds;

    SeCaptureSubjectContext(&Subject);
    Holds = SePrivilegeCheck(&Set, &Subject, AccessMode);
    SeReleaseSubjectContext(&Subject);
    *Attributes = Set.Privilege[0].Attributes;
    return Holds;
}

/* Every check for the running thread: which token is asked, and whether the caller's set says what was used */
static VOID TestLevels(VOID)
{
    static const ULONG64 Has[] = {0, ALL_PRIVILEGES};
    ULONG Process, Lent, Attributes;
    BOOLEAN Expected;
    LONG Worn;

    for (Worn = -1; Worn <= SecurityDelegation; Worn++)
    {
        for (Process = 0; Process < 2; Process++)
        {
            for (Lent = 0; Lent < 2; Lent++)
            {
                Wear(Has[Process], Has[Lent], Worn);
                Expected = (Worn < 0) ? Process : (Worn >= SecurityImpersonation && Lent);

                HOST_CHECK_MSG(SeSinglePrivilegeCheck(SeDebugPrivilege, UserMode) == Expected,
                               "level %d, process %u, client %u", (int)Worn, (unsigned)Process, (unsigned)Lent);
                HOST_CHECK(SeCheckPrivilegedObject(SeDebugPrivilege, NULL, 0, UserMode) == Expected);
                HOST_CHECK(CheckSet(UserMode, PRIVILEGE_SET_ALL_NECESSARY, &Attributes) == Expected);

                /* A level that is too low ends the check before the set is looked at */
                if (Worn == SecurityAnonymous || Worn == SecurityIdentification)
                    HOST_CHECK_MSG(Attributes == UNTOUCHED, "attributes 0x%x", (unsigned)Attributes);
                else
                    HOST_CHECK(Attributes == (UNTOUCHED | (Expected ? SE_PRIVILEGE_USED_FOR_ACCESS : 0)));
                HOST_CHECK(CheckSet(UserMode, 0, &Attributes) == Expected);

                /* The kernel has every privilege, and needs none of those in the set */
                HOST_CHECK(SeSinglePrivilegeCheck(SeDebugPrivilege, KernelMode));
                HOST_CHECK(CheckSet(KernelMode, PRIVILEGE_SET_ALL_NECESSARY, &Attributes));
                HOST_CHECK_MSG(Attributes == UNTOUCHED, "kernel: attributes 0x%x", (unsigned)Attributes);
                HOST_CHECK(!References && !Locks);
            }
        }
    }
}

/* A server writes the audit log with its own privilege while it acts for a client */
static VOID TestAuditPrivilege(VOID)
{
    SECURITY_SUBJECT_CONTEXT Subject;
    ULONG Process;
    LONG Worn;

    for (Worn = -1; Worn <= SecurityDelegation; Worn++)
    {
        for (Process = 0; Process < 2; Process++)
        {
            Wear(Process ? ALL_PRIVILEGES : 0, Process ? 0 : ALL_PRIVILEGES, Worn);
            SeCaptureSubjectContext(&Subject);
            HOST_CHECK_MSG(SeCheckAuditPrivilege(&Subject, UserMode) == Process, "level %d, process %u", (int)Worn,
                           (unsigned)Process);
            SeReleaseSubjectContext(&Subject);
        }
    }
}

/* A token that is named instead of worn can be asked from the identification level on */
static VOID TestNamedToken(VOID)
{
    static const NTSTATUS Expected[] =
    {
        STATUS_BAD_IMPERSONATION_LEVEL, STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS
    };
    LONG Named;

    for (Named = SecurityAnonymous; Named <= SecurityDelegation; Named++)
    {
        PRIVILEGE_SET Set = {1, PRIVILEGE_SET_ALL_NECESSARY, {{SeDebugPrivilege, 0}}};
        BOOLEAN Holds = 0x55;

        Wear(0, ALL_PRIVILEGES, Named);
        HOST_CHECK(NtPrivilegeCheck(NULL, &Set, &Holds) == Expected[Named]);
        HOST_CHECK(Holds == (Expected[Named] ? 0x55 : TRUE));
        HOST_CHECK(Set.Privilege[0].Attributes == (Expected[Named] ? 0 : SE_PRIVILEGE_USED_FOR_ACCESS));
        HOST_CHECK(!References && !Locks);
    }
}

/* Either of two privileges gives the right to take an object, and the answer names those that were used */
static VOID TestPolicy(VOID)
{
    static const struct
    {
        ULONG64 Has;
        ACCESS_MASK Desired, Granted;
        NTSTATUS Status;
        ULONG Used[2];
    } Cases[] =
    {
        {0, WRITE_OWNER, 0, STATUS_SUCCESS, {0}},
        {SEP_PRIVILEGE_BIT(SE_TAKE_OWNERSHIP_PRIVILEGE), WRITE_OWNER, WRITE_OWNER, STATUS_SUCCESS,
         {SE_TAKE_OWNERSHIP_PRIVILEGE}},
        {SEP_PRIVILEGE_BIT(SE_RELABEL_PRIVILEGE), WRITE_OWNER, WRITE_OWNER, STATUS_SUCCESS, {SE_RELABEL_PRIVILEGE}},
        {ALL_PRIVILEGES, WRITE_OWNER, WRITE_OWNER, STATUS_SUCCESS, {SE_TAKE_OWNERSHIP_PRIVILEGE}},
        {ALL_PRIVILEGES, READ_CONTROL, 0, STATUS_SUCCESS, {0}},
        {0, ACCESS_SYSTEM_SECURITY, 0, STATUS_PRIVILEGE_NOT_HELD, {0}},
        {SEP_PRIVILEGE_BIT(SE_SECURITY_PRIVILEGE), ACCESS_SYSTEM_SECURITY, ACCESS_SYSTEM_SECURITY, STATUS_SUCCESS,
         {SE_SECURITY_PRIVILEGE}},
        {ALL_PRIVILEGES, ACCESS_SYSTEM_SECURITY | WRITE_OWNER | READ_CONTROL, ACCESS_SYSTEM_SECURITY | WRITE_OWNER,
         STATUS_SUCCESS, {SE_TAKE_OWNERSHIP_PRIVILEGE, SE_SECURITY_PRIVILEGE}},
        {SEP_PRIVILEGE_BIT(SE_SECURITY_PRIVILEGE) | SEP_PRIVILEGE_BIT(SE_RELABEL_PRIVILEGE),
         ACCESS_SYSTEM_SECURITY | WRITE_OWNER, ACCESS_SYSTEM_SECURITY | WRITE_OWNER, STATUS_SUCCESS,
         {SE_SECURITY_PRIVILEGE, SE_RELABEL_PRIVILEGE}},
    };
    SECURITY_SUBJECT_CONTEXT Subject;
    ACCESS_MASK Desired, Granted;
    PPRIVILEGE_SET Set;
    ULONG i, k, Count;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Wear(Cases[i].Has, 0, -1);
        SeCaptureSubjectContext(&Subject);
        Desired = Cases[i].Desired;
        Granted = 0;
        HOST_CHECK(SePrivilegePolicyCheck(&Desired, &Granted, &Subject, NULL, &Set, UserMode) == Cases[i].Status);
        HOST_CHECK_MSG(Granted == Cases[i].Granted, "case %u: 0x%x is granted", (unsigned)i, (unsigned)Granted);
        HOST_CHECK(Desired == (Cases[i].Desired & ~Cases[i].Granted));

        Count = (Cases[i].Used[0] != 0) + (Cases[i].Used[1] != 0);
        HOST_CHECK_MSG((Set ? Set->PrivilegeCount : 0) == Count, "case %u: %u privileges are used", (unsigned)i,
                       (unsigned)(Set ? Set->PrivilegeCount : 0));
        for (k = 0; Set && k < Set->PrivilegeCount && k < Count; k++)
        {
            HOST_CHECK_MSG(Set->Privilege[k].Luid.LowPart == Cases[i].Used[k], "case %u: privilege %u is %u", (unsigned)i,
                           (unsigned)k, (unsigned)Set->Privilege[k].Luid.LowPart);
            HOST_CHECK(Set->Privilege[k].Attributes == SE_PRIVILEGE_USED_FOR_ACCESS);
        }
        SeFreePrivileges(Set);
        SeReleaseSubjectContext(&Subject);
    }
}

static NTSTATUS CreateOwned(PSID Owner)
{
    static GENERIC_MAPPING Mapping = {READ_CONTROL, WRITE_DAC, SYNCHRONIZE, STANDARD_RIGHTS_ALL};
    SECURITY_DESCRIPTOR Asked = {SECURITY_DESCRIPTOR_REVISION, 0, 0, Owner, NULL};
    PSID Default = (!IsWearing || Level == SecurityIdentification) ? &Server : &Self;
    PSECURITY_DESCRIPTOR New = NULL;
    BOOLEAN Flag, Present;
    PSID Named;
    PACL List;
    SECURITY_SUBJECT_CONTEXT Subject;
    NTSTATUS Status;

    SeCaptureSubjectContext(&Subject);
    Status = SeAssignSecurity(NULL, &Asked, &New, FALSE, &Subject, &Mapping, PagedPool);
    SeReleaseSubjectContext(&Subject);
    HOST_CHECK(NT_SUCCESS(Status) == (New != NULL));
    if (New != NULL)
    {
        HOST_CHECK(NT_SUCCESS(RtlGetOwnerSecurityDescriptor(New, &Named, &Flag)));
        HOST_CHECK_MSG(RtlEqualSid(Named, Owner ? Owner : Default), "level %d: owner", IsWearing ? (int)Level : -1);
        HOST_CHECK(NT_SUCCESS(RtlGetGroupSecurityDescriptor(New, &Named, &Flag)));
        HOST_CHECK_MSG(RtlEqualSid(Named, Default), "level %d: group", IsWearing ? (int)Level : -1);
        HOST_CHECK(NT_SUCCESS(RtlGetDaclSecurityDescriptor(New, &Present, &List, &Flag)) && Present);
        HOST_CHECK_MSG(List->AceCount == (IsWearing ? 1 : 0), "level %d: list", IsWearing ? (int)Level : -1);
    }
    SeDeassignSecurity(&New);
    return Status;
}

static NTSTATUS ChangeOwner(PSID Owner, ULONG Flags)
{
    static GENERIC_MAPPING Mapping = {READ_CONTROL, WRITE_DAC, SYNCHRONIZE, STANDARD_RIGHTS_ALL};
    SECURITY_DESCRIPTOR Asked = {SECURITY_DESCRIPTOR_REVISION, 0, 0, Owner, NULL};
    SECURITY_DESCRIPTOR First = {SECURITY_DESCRIPTOR_REVISION, 0, 0, &Self, &Self};
    SECURITY_INFORMATION Information = OWNER_SECURITY_INFORMATION;
    PSECURITY_DESCRIPTOR Before = &First, Object = Before;
    NTSTATUS Status;

    Status = Flags ? SeSetSecurityDescriptorInfoEx(NULL, &Information, &Asked, &Object, Flags, PagedPool, &Mapping) :
                     SeSetSecurityDescriptorInfo(NULL, &Information, &Asked, &Object, PagedPool, &Mapping);
    HOST_CHECK(NT_SUCCESS(Status) == (Object != Before));
    if (Object != Before)
        ExFreePoolWithTag(Object, TAG_SD);
    return Status;
}

/*
 * What a thread creates for a client that may only be identified belongs to the process. The client itself owns what is
 * created from the impersonation level on, and below it nobody can be made the owner of an object that exists.
 */
static VOID TestOwner(VOID)
{
    static PSID const Owners[] = {&Self, &Server, &Other};
    static const ULONG64 Has[] = {0, ALL_PRIVILEGES};
    BOOLEAN Restores, Creates, Changes;
    ULONG Process, Lent, i;
    LONG Worn;

    for (Worn = -1; Worn <= SecurityDelegation; Worn++)
    {
        for (i = 0; i < 4 * RTL_NUMBER_OF(Owners); i++)
        {
            PSID Owner = Owners[i / 4];

            Process = i & 1;
            Lent = (i >> 1) & 1;
            Wear(Has[Process], Has[Lent], Worn);
            Restores = (Worn < 0) ? Process : (Worn >= SecurityImpersonation && Lent);
            Creates = Restores || (Worn != SecurityAnonymous &&
                                   Owner == ((Worn < 0 || Worn == SecurityIdentification) ? &Server : &Self));
            Changes = Restores || (Worn < 0 ? Owner == &Server : (Worn >= SecurityImpersonation && Owner == &Self));

            HOST_CHECK_MSG(CreateOwned(Owner) == (Creates ? STATUS_SUCCESS : STATUS_INVALID_OWNER),
                           "level %d: create, owner %u, process %u, client %u", (int)Worn, (unsigned)i / 4,
                           (unsigned)Process, (unsigned)Lent);
            HOST_CHECK_MSG(ChangeOwner(Owner, 0) == (Changes ? STATUS_SUCCESS : STATUS_INVALID_OWNER),
                           "level %d: change, owner %u, process %u, client %u", (int)Worn, (unsigned)i / 4,
                           (unsigned)Process, (unsigned)Lent);
            HOST_CHECK(CreateOwned(NULL) == STATUS_SUCCESS);

            HOST_CHECK(ChangeOwner(Owner, SEF_AVOID_PRIVILEGE_CHECK) == STATUS_SUCCESS);

            /* The kernel names whom it wants for a new object, and has to ask for it when it changes one that exists */
            Mode = KernelMode;
            HOST_CHECK(CreateOwned(Owner) == STATUS_SUCCESS);
            HOST_CHECK_MSG(ChangeOwner(Owner, 0) == (Changes ? STATUS_SUCCESS : STATUS_INVALID_OWNER),
                           "level %d: change by the kernel, owner %u, process %u, client %u", (int)Worn, (unsigned)i / 4,
                           (unsigned)Process, (unsigned)Lent);
            HOST_CHECK(ChangeOwner(Owner, SEF_AVOID_PRIVILEGE_CHECK) == STATUS_SUCCESS);
            Mode = UserMode;
            HOST_CHECK(!References && !Locks);
        }
    }
}

int main(void)
{
    const ULONG64 Outstanding = HostPoolAllocations - HostPoolFrees;

    TestLevels();
    TestAuditPrivilege();
    TestNamedToken();
    TestPolicy();
    TestOwner();
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return HOST_CHECK_DONE();
}
