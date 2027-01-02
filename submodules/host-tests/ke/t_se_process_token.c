/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The token of a new process is protected as its creator's, or as its own if the process was given it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/setoken.c"
#include "ntos/se/setokenquery.c"
#include "ntos/se/seprivilege.c"
#include "ntos/se/sesubject.c"
#include "ntos/se/sesd.c"
#include "ntos/se/seacl.c"
#include "ntos/se/sesid.c"
#include <hostrt.h>

static const ULONG Levels[] = {SECURITY_MANDATORY_LOW_RID, SECURITY_MANDATORY_MEDIUM_RID, SECURITY_MANDATORY_HIGH_RID,
                               SECURITY_MANDATORY_SYSTEM_RID};
static struct { SID Sid; ULONG Rid; } Users[4], Labels[4];
static SID_AND_ATTRIBUTES Entries[4][2];
static union { ACL Acl; ULONG Room[16]; } Lists[4];
static TOKEN Tokens[4];
static ERESOURCE Lock;
static ULONG64 ThreadBuffer[(sizeof(ETHREAD) + 7) / 8], ProcessBuffer[(sizeof(EPROCESS) + 7) / 8];
static ULONG Creator;
static LONG Worn;
static PSECURITY_DESCRIPTOR Assigned;
static ULONG Objects, Identities, References;
static NTSTATUS AssignStatus;

VOID NTAPI CHECK_PAGED_CODE_RTL(char *File, int Line) { }
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return UserMode; }
PEPROCESS NTAPI PsGetCurrentProcess(VOID) { return (PEPROCESS)ProcessBuffer; }
HANDLE NTAPI PsGetProcessId(PEPROCESS Process) { return NULL; }
PACCESS_TOKEN NTAPI PsReferencePrimaryToken(PEPROCESS Process) { References++; return &Tokens[Creator]; }
VOID NTAPI PsDereferencePrimaryToken(PACCESS_TOKEN Token) { References--; }
BOOLEAN NTAPI ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait) { return TRUE; }
ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return TRUE; }
VOID FASTCALL ExReleaseResourceLite(PERESOURCE Resource) { }
NTSTATUS NTAPI ExInitializeResourceLite(PERESOURCE Resource) { return STATUS_SUCCESS; }
NTSTATUS NTAPI ExDeleteResourceLite(PERESOURCE Resource) { return STATUS_SUCCESS; }
VOID NTAPI ExAllocateLocallyUniqueId(PLUID Luid) { Luid->LowPart = ++Identities; }
VOID SepLimitPrivilegesToIntegrity(PTOKEN Token) { }
NTSTATUS NTAPI SepRmInsertLogonSessionIntoToken(PTOKEN Token) { return STATUS_SUCCESS; }
NTSTATUS SepMakeSecurityAttributes(PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Source, PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION *Copy) { *Copy = NULL; return STATUS_SUCCESS; }
NTSTATUS SepInheritSecurityAttributes(PTOKEN Token) { return STATUS_SUCCESS; }
VOID NTAPI ObDeleteCapturedInsertInfo(PVOID Object) { }
NTSTATUS NTAPI RtlSidHashInitialize(PSID_AND_ATTRIBUTES Sids, ULONG Count, PSID_AND_ATTRIBUTES_HASH Hash) { return STATUS_SUCCESS; }

PACCESS_TOKEN NTAPI PsReferenceImpersonationToken(PETHREAD Thread, PBOOLEAN CopyOnOpen, PBOOLEAN EffectiveOnly,
                                                  PSECURITY_IMPERSONATION_LEVEL ImpersonationLevel)
{
    *CopyOnOpen = *EffectiveOnly = FALSE;
    *ImpersonationLevel = SecurityImpersonation;
    if (Worn < 0) return NULL;
    References++;
    return &Tokens[Worn];
}

NTSTATUS NTAPI ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES Attributes, KPROCESSOR_MODE AccessMode,
                              PVOID ParseContext, ULONG Size, ULONG PagedCharge, ULONG NonPagedCharge, PVOID *Object)
{
    *Object = malloc(Size);
    Objects++;
    return STATUS_SUCCESS;
}

/* The only object of the test is the new token, whose worn counterpart is given back in here as well */
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    PTOKEN Token = Object;

    if (Token >= Tokens && Token < Tokens + RTL_NUMBER_OF(Tokens))
    {
        References--;
        return 1;
    }
    ExFreePoolWithTag(Token->DynamicPart, TAG_SE);
    ExFreePoolWithTag(Token->TokenLock, TAG_SE_TOKEN_LOCK);
    free(Token);
    Objects--;
    return 0;
}

NTSTATUS NTAPI ObAssignObjectSecurityDescriptor(PVOID Object, PSECURITY_DESCRIPTOR Descriptor, POOL_TYPE PoolType)
{
    if (NT_SUCCESS(AssignStatus)) Assigned = Descriptor;
    return AssignStatus;
}

/* The new token is owned, listed and labelled as Due would have it */
static VOID Check(NTSTATUS Status, PTOKEN New, ULONG Parent, ULONG Due, const char *What)
{
    PISECURITY_DESCRIPTOR Descriptor = Assigned;
    PSYSTEM_MANDATORY_LABEL_ACE Label;
    PACCESS_ALLOWED_ACE Ace;
    PACL Sacl, Dacl;

    HOST_CHECK_MSG(Status == AssignStatus && References == 0 && Objects == NT_SUCCESS(Status), "%s: 0x%x", What, (unsigned)Status);
    if (!NT_SUCCESS(Status)) return;

    HOST_CHECK(SepGetTokenIntegrityRid(New) == Levels[Parent] && RtlEqualSid(New->UserAndGroups[0].Sid, &Users[Parent]));
    HOST_CHECK(Descriptor != NULL);
    if (Descriptor != NULL)
    {
        Sacl = SepGetSaclFromDescriptor(Descriptor);
        Dacl = SepGetDaclFromDescriptor(Descriptor);
        HOST_CHECK(Descriptor->Control == (SE_SELF_RELATIVE | SE_DACL_PRESENT | SE_SACL_PRESENT | SE_SACL_AUTO_INHERITED));
        HOST_CHECK(RtlEqualSid(SepGetOwnerFromDescriptor(Descriptor), &Users[Due]));
        HOST_CHECK(RtlEqualSid(SepGetGroupFromDescriptor(Descriptor), &Users[Due]));
        HOST_CHECK(Sacl != NULL && Sacl->AceCount == 1 && NT_SUCCESS(RtlGetAce(Sacl, 0, (PVOID *)&Label)) &&
                   Label->Header.AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE && Label->Mask == SYSTEM_MANDATORY_LABEL_NO_WRITE_UP);
        HOST_CHECK_MSG(((PISID)&Label->SidStart)->SubAuthority[0] == Levels[Due], "%s, creator %u, client %d, token %u: label 0x%x",
                       What, (unsigned)Creator, (int)Worn, (unsigned)Parent, (unsigned)((PISID)&Label->SidStart)->SubAuthority[0]);
        HOST_CHECK(Dacl != NULL && Dacl->AceCount == 1 && NT_SUCCESS(RtlGetAce(Dacl, 0, (PVOID *)&Ace)) &&
                   Ace->Mask == TOKEN_ALL_ACCESS && RtlEqualSid(&Ace->SidStart, &Users[Due]));
    }
    SeDeassignSecurity(&Assigned);
    ObDereferenceObject(New);
}

int main(void)
{
    const ULONG64 Outstanding = HostPoolAllocations - HostPoolFrees;
    PACCESS_TOKEN Copy;
    PTOKEN New;
    ULONG i, Parent;
    NTSTATUS Status;

    HOST_CHECK(SepInitSecurityIDs());
    for (i = 0; i < RTL_NUMBER_OF(Tokens); i++)
    {
        Users[i].Sid = (SID){SID_REVISION, 2, {SECURITY_NT_AUTHORITY}, {SECURITY_NT_NON_UNIQUE}};
        Users[i].Rid = i;
        Labels[i].Sid = (SID){SID_REVISION, 1, {SECURITY_MANDATORY_LABEL_AUTHORITY}, {Levels[i]}};
        Entries[i][0].Sid = &Users[i];
        Entries[i][1].Sid = &Labels[i];
        Entries[i][1].Attributes = SE_GROUP_INTEGRITY | SE_GROUP_INTEGRITY_ENABLED;
        HOST_CHECK(NT_SUCCESS(RtlCreateAcl(&Lists[i].Acl, sizeof(Lists[i]), ACL_REVISION)));
        HOST_CHECK(NT_SUCCESS(RtlAddAccessAllowedAce(&Lists[i].Acl, ACL_REVISION, GENERIC_ALL, &Users[i])));
        Tokens[i].TokenType = TokenPrimary;
        Tokens[i].TokenLock = &Lock;
        Tokens[i].UserAndGroups = Entries[i];
        Tokens[i].UserAndGroupCount = 2;
        Tokens[i].IntegrityLevelIndex = 1;
        Tokens[i].PrimaryGroup = &Users[i];
        Tokens[i].DefaultDacl = &Lists[i].Acl;
    }

    for (Creator = 0; Creator < RTL_NUMBER_OF(Tokens); Creator++)
    {
        for (Worn = -1; Worn < (LONG)RTL_NUMBER_OF(Tokens); Worn++)
        {
            for (Parent = 0; Parent < RTL_NUMBER_OF(Tokens); Parent++)
            {
                for (i = 0; i < 2; i++)
                {
                    AssignStatus = i ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
                    Status = SeSubProcessToken(&Tokens[Parent], &New, TRUE, 1);
                    Check(Status, New, Parent, (Worn < 0) ? Creator : (ULONG)Worn, "inherited");
                    Status = SepCopyPrimaryToken(&Tokens[Parent], &Copy);
                    Check(Status, Copy, Parent, Parent, "given");
                }
            }
        }
    }
    FreeInitializedSids();
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return HOST_CHECK_DONE();
}
