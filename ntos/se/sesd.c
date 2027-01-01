/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The security descriptors the system keeps and the ones it assigns
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

/* Everything a descriptor says, read out of whichever form it is kept in */
typedef struct _SEP_SD_PARTS
{
    SECURITY_DESCRIPTOR_CONTROL Control;
    PSID Owner;
    PSID Group;
    PACL Dacl;
    PACL Sacl;
    BOOLEAN OwnerDefaulted;
    BOOLEAN GroupDefaulted;
    BOOLEAN DaclPresent;
    BOOLEAN DaclDefaulted;
    BOOLEAN SaclPresent;
    BOOLEAN SaclDefaulted;
} SEP_SD_PARTS, *PSEP_SD_PARTS;

/* The order the parts are written in, and where each one's offset is kept */
#define SEP_PART_SACL  0
#define SEP_PART_DACL  1
#define SEP_PART_OWNER 2
#define SEP_PART_GROUP 3
#define SEP_PART_COUNT 4

static SECURITY_DESCRIPTOR SepPublicDefaultSd;
static SECURITY_DESCRIPTOR SepPublicDefaultUnrestrictedSd;
static SECURITY_DESCRIPTOR SepPublicOpenSd;
static SECURITY_DESCRIPTOR SepPublicOpenUnrestrictedSd;
static SECURITY_DESCRIPTOR SepSystemDefaultSd;

/* GLOBALS ********************************************************************/

PSECURITY_DESCRIPTOR SeSystemDefaultSd = &SepSystemDefaultSd;
PSECURITY_DESCRIPTOR SePublicDefaultSd = &SepPublicDefaultSd;
PSECURITY_DESCRIPTOR SePublicOpenSd = &SepPublicOpenSd;
PSECURITY_DESCRIPTOR SePublicDefaultUnrestrictedSd = &SepPublicDefaultUnrestrictedSd;
PSECURITY_DESCRIPTOR SePublicOpenUnrestrictedSd = &SepPublicOpenUnrestrictedSd;

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * Reads out what a descriptor says. One that was handed to us keeps offsets
 * and one we built keeps pointers, and only the published readers know which.
 */
static
VOID
SepReadParts(
    _In_opt_ PSECURITY_DESCRIPTOR Descriptor,
    _Out_ PSEP_SD_PARTS Parts)
{
    ULONG Revision;

    RtlZeroMemory(Parts, sizeof(*Parts));

    if (Descriptor == NULL) return;

    RtlGetControlSecurityDescriptor(Descriptor, &Parts->Control, &Revision);
    RtlGetOwnerSecurityDescriptor(Descriptor, &Parts->Owner, &Parts->OwnerDefaulted);
    RtlGetGroupSecurityDescriptor(Descriptor, &Parts->Group, &Parts->GroupDefaulted);
    RtlGetDaclSecurityDescriptor(Descriptor,
                                 &Parts->DaclPresent,
                                 &Parts->Dacl,
                                 &Parts->DaclDefaulted);
    RtlGetSaclSecurityDescriptor(Descriptor,
                                 &Parts->SaclPresent,
                                 &Parts->Sacl,
                                 &Parts->SaclDefaulted);
}

/* The room one part takes where it is written */
static
VOID
SepMeasureParts(
    _In_ const SEP_SD_PARTS *Parts,
    _Out_writes_(SEP_PART_COUNT) PVOID *Part,
    _Out_writes_(SEP_PART_COUNT) PULONG Size)
{
    Part[SEP_PART_SACL] = Parts->SaclPresent ? Parts->Sacl : NULL;
    Part[SEP_PART_DACL] = Parts->DaclPresent ? Parts->Dacl : NULL;
    Part[SEP_PART_OWNER] = Parts->Owner;
    Part[SEP_PART_GROUP] = Parts->Group;

    Size[SEP_PART_SACL] =
        (Part[SEP_PART_SACL] != NULL) ? ((PACL)Part[SEP_PART_SACL])->AclSize : 0;
    Size[SEP_PART_DACL] =
        (Part[SEP_PART_DACL] != NULL) ? ((PACL)Part[SEP_PART_DACL])->AclSize : 0;
    Size[SEP_PART_OWNER] =
        (Part[SEP_PART_OWNER] != NULL) ? RtlLengthSid(Part[SEP_PART_OWNER]) : 0;
    Size[SEP_PART_GROUP] =
        (Part[SEP_PART_GROUP] != NULL) ? RtlLengthSid(Part[SEP_PART_GROUP]) : 0;
}

/*
 * Writes a descriptor as one block that keeps offsets, the only form that can
 * be stored or handed on. With no block to write into it only measures.
 */
static
NTSTATUS
SepWriteParts(
    _Out_writes_bytes_opt_(*Length) PSECURITY_DESCRIPTOR Buffer,
    _Inout_ PULONG Length,
    _In_ SECURITY_DESCRIPTOR_CONTROL Control,
    _In_ const SEP_SD_PARTS *Parts)
{
    PISECURITY_DESCRIPTOR_RELATIVE Flat;
    PVOID Part[SEP_PART_COUNT];
    ULONG Size[SEP_PART_COUNT];
    ULONG Total = sizeof(SECURITY_DESCRIPTOR_RELATIVE);
    PULONG Field;
    ULONG Where;
    ULONG i;

    SepMeasureParts(Parts, Part, Size);

    for (i = 0; i < SEP_PART_COUNT; i++) Total += Size[i];

    if (Buffer == NULL)
    {
        *Length = Total;
        return STATUS_SUCCESS;
    }

    if (*Length < Total)
    {
        *Length = Total;
        return STATUS_BUFFER_TOO_SMALL;
    }

    Flat = Buffer;
    RtlZeroMemory(Flat, sizeof(*Flat));
    Flat->Revision = SECURITY_DESCRIPTOR_REVISION;
    Flat->Control = Control | SE_SELF_RELATIVE;

    Where = sizeof(SECURITY_DESCRIPTOR_RELATIVE);

    for (i = 0; i < SEP_PART_COUNT; i++)
    {
        if (Size[i] == 0) continue;

        switch (i)
        {
            case SEP_PART_SACL: Field = &Flat->Sacl; break;
            case SEP_PART_DACL: Field = &Flat->Dacl; break;
            case SEP_PART_OWNER: Field = &Flat->Owner; break;
            default: Field = &Flat->Group; break;
        }

        RtlCopyMemory((PUCHAR)Flat + Where, Part[i], Size[i]);
        *Field = Where;
        Where += Size[i];
    }

    *Length = Total;
    return STATUS_SUCCESS;
}

static
NTSTATUS
SepCheckParts(
    _In_ const SEP_SD_PARTS *Parts);

static
NTSTATUS
SepCheckWrittenParts(
    _In_ PSECURITY_DESCRIPTOR Block,
    _In_ ULONG Length)
{
    SEP_SD_PARTS Written;
    PVOID Part[SEP_PART_COUNT];
    ULONG Size[SEP_PART_COUNT];
    ULONG Offset;
    ULONG i;

    SepReadParts(Block, &Written);
    SepMeasureParts(&Written, Part, Size);

    for (i = 0; i < SEP_PART_COUNT; i++)
    {
        if (Part[i] == NULL) continue;

        Offset = (ULONG)((PUCHAR)Part[i] - (PUCHAR)Block);
        if (Offset > Length || Size[i] > Length - Offset)
            return STATUS_INVALID_SECURITY_DESCR;
    }

    return SepCheckParts(&Written);
}

static
NTSTATUS
SepNewDescriptor(
    _In_ SECURITY_DESCRIPTOR_CONTROL Control,
    _In_ const SEP_SD_PARTS *Parts,
    _In_ POOL_TYPE PoolType,
    _Outptr_ PSECURITY_DESCRIPTOR *Descriptor)
{
    ULONG Length = 0;
    PVOID Block;
    NTSTATUS Status;

    *Descriptor = NULL;

    SepWriteParts(NULL, &Length, Control, Parts);

    Block = ExAllocatePoolWithTag(PoolType, Length, TAG_SD);
    if (Block == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = SepWriteParts(Block, &Length, Control, Parts);
    if (NT_SUCCESS(Status))
        Status = SepCheckWrittenParts(Block, Length);
    if (NT_SUCCESS(Status))
    {
        *Descriptor = Block;
        return STATUS_SUCCESS;
    }

    ExFreePoolWithTag(Block, TAG_SD);
    return Status;
}

/* Every part a descriptor names has to be a part of its kind */
static
NTSTATUS
SepCheckParts(
    _In_ const SEP_SD_PARTS *Parts)
{
    if (Parts->SaclPresent && Parts->Sacl != NULL && !RtlValidAcl(Parts->Sacl))
        return STATUS_INVALID_ACL;
    if (Parts->DaclPresent && Parts->Dacl != NULL && !RtlValidAcl(Parts->Dacl))
        return STATUS_INVALID_ACL;
    if (Parts->Owner != NULL && !RtlValidSid(Parts->Owner)) return STATUS_INVALID_SID;
    if (Parts->Group != NULL && !RtlValidSid(Parts->Group)) return STATUS_INVALID_SID;

    return STATUS_SUCCESS;
}

/* A part that lives in the caller's own memory is read where it stands */
static
VOID
SepProbeParts(
    _In_ const SEP_SD_PARTS *Parts)
{
    if (Parts->Owner != NULL)
    {
        ProbeForRead(Parts->Owner, sizeof(SID), sizeof(ULONG));
        ProbeForRead(Parts->Owner, RtlLengthSid(Parts->Owner), sizeof(ULONG));
    }

    if (Parts->Group != NULL)
    {
        ProbeForRead(Parts->Group, sizeof(SID), sizeof(ULONG));
        ProbeForRead(Parts->Group, RtlLengthSid(Parts->Group), sizeof(ULONG));
    }

    if (Parts->Dacl != NULL)
    {
        ProbeForRead(Parts->Dacl, sizeof(ACL), sizeof(ULONG));
        ProbeForRead(Parts->Dacl, Parts->Dacl->AclSize, sizeof(ULONG));
    }

    if (Parts->Sacl != NULL)
    {
        ProbeForRead(Parts->Sacl, sizeof(ACL), sizeof(ULONG));
        ProbeForRead(Parts->Sacl, Parts->Sacl->AclSize, sizeof(ULONG));
    }
}

/*
 * One list of a new object, settled and copied. The caller says where the
 * candidates come from; what comes back is the caller's to free.
 */
static
NTSTATUS
SepInheritAcl(
    _In_ BOOLEAN IsDirectoryObject,
    _In_ PGENERIC_MAPPING Mapping,
    _In_opt_ GUID *ObjectType,
    _In_ PSID Holder,
    _In_opt_ PSID Team,
    _In_opt_ PACL Named,
    _In_ BOOLEAN NamedPresent,
    _In_ BOOLEAN NamedDefaulted,
    _In_opt_ PACL FromAbove,
    _In_opt_ PACL Carried,
    _In_ BOOLEAN AutoInherit,
    _Out_ PACL *Result,
    _Out_ PBOOLEAN Present,
    _Out_ PBOOLEAN Inherited,
    _Out_ PBOOLEAN Defaulted)
{
    PACL Chosen = NULL;
    PACL Built = NULL;
    ULONG Length = 0;
    NTSTATUS Status;

    *Result = NULL;
    *Defaulted = FALSE;

    Status = SepSelectAcl(Named,
                          NamedPresent,
                          NamedDefaulted,
                          FromAbove,
                          Carried,
                          &Length,
                          Holder,
                          Team,
                          Present,
                          Inherited,
                          IsDirectoryObject,
                          ObjectType,
                          Mapping,
                          &Chosen);
    if (!NT_SUCCESS(Status) || !*Present || Chosen == NULL) return Status;

    /* Only the caller can say its own list was never really chosen */
    *Defaulted = (BOOLEAN)(NamedDefaulted && Chosen == Named);

    if (Length <= sizeof(ACL)) Length = sizeof(ACL);

    Built = ExAllocatePoolWithTag(PagedPool, Length, TAG_ACL);
    if (Built == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    /* Only automatic inheritance marks what came from the container as inherited */
    Status = SepPropagateAcl(Built,
                             &Length,
                             Chosen,
                             Holder,
                             Team,
                             *Inherited,
                             (BOOLEAN)(*Inherited && AutoInherit),
                             IsDirectoryObject,
                             ObjectType,
                             Mapping);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Built, TAG_ACL);
        return Status;
    }

    *Result = Built;
    return STATUS_SUCCESS;
}

/* The parts of a SACL that are read and set on their own, apart from its audit entries */
#define SEP_SACL_PARTS (LABEL_SECURITY_INFORMATION | ATTRIBUTE_SECURITY_INFORMATION | \
                        SCOPE_SECURITY_INFORMATION | PROCESS_TRUST_LABEL_SECURITY_INFORMATION)

/* Which part of a SACL an entry belongs to */
static
SECURITY_INFORMATION
SepSaclPartOf(
    _In_ UCHAR AceType)
{
    switch (AceType)
    {
        case SYSTEM_MANDATORY_LABEL_ACE_TYPE: return LABEL_SECURITY_INFORMATION;
        case SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE: return ATTRIBUTE_SECURITY_INFORMATION;
        case SYSTEM_SCOPED_POLICY_ID_ACE_TYPE: return SCOPE_SECURITY_INFORMATION;
        case SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE: return PROCESS_TRUST_LABEL_SECURITY_INFORMATION;
        default: return SACL_SECURITY_INFORMATION;
    }
}

/* Whether a SACL holds an entry of the named parts */
static
BOOLEAN
SepAclHasParts(
    _In_opt_ PACL Acl,
    _In_ SECURITY_INFORMATION Parts)
{
    PACE_HEADER Ace;
    ULONG Index;

    if (Acl == NULL) return FALSE;

    for (Index = 0; Index < Acl->AceCount; Index++)
    {
        if (!NT_SUCCESS(RtlGetAce(Acl, Index, (PVOID *)&Ace))) return FALSE;
        if (SepSaclPartOf(Ace->AceType) & Parts) return TRUE;
    }

    return FALSE;
}

/* An ACL holding the entries of the named parts of one list and every other entry of another, each part behind the audit entries */
static
NTSTATUS
SepBuildPartSacl(
    _In_opt_ PACL Parts,
    _In_ SECURITY_INFORMATION Which,
    _In_opt_ PACL Others,
    _Out_ PACL *NewSacl)
{
    static const SECURITY_INFORMATION Order[] =
    {
        SACL_SECURITY_INFORMATION,
        LABEL_SECURITY_INFORMATION,
        ATTRIBUTE_SECURITY_INFORMATION,
        SCOPE_SECURITY_INFORMATION,
        PROCESS_TRUST_LABEL_SECURITY_INFORMATION,
    };
    UCHAR Revision = Parts ? max(Parts->AclRevision, ACL_REVISION) : ACL_REVISION;
    ULONG Length = sizeof(ACL);
    PACE_HEADER Ace;
    NTSTATUS Status;
    PACL Source;
    PACL Sacl;
    ULONG Part;
    ULONG Index;

    *NewSacl = NULL;

    for (Part = 0; Part < RTL_NUMBER_OF(Order); Part++)
    {
        Source = (Which & Order[Part]) ? Parts : Others;
        for (Index = 0; Source != NULL && Index < Source->AceCount; Index++)
        {
            if (!NT_SUCCESS(RtlGetAce(Source, Index, (PVOID *)&Ace))) return STATUS_INVALID_ACL;
            if (SepSaclPartOf(Ace->AceType) != Order[Part]) continue;

            Length += Ace->AceSize;
            Revision = max(Revision, Source->AclRevision);
        }
    }

    if (Length > MAXUSHORT) return STATUS_ALLOTTED_SPACE_EXCEEDED;

    Sacl = ExAllocatePoolWithTag(PagedPool, Length, TAG_ACL);
    if (Sacl == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = RtlCreateAcl(Sacl, Length, Revision);

    for (Part = 0; Part < RTL_NUMBER_OF(Order); Part++)
    {
        Source = (Which & Order[Part]) ? Parts : Others;
        for (Index = 0; NT_SUCCESS(Status) && Source != NULL && Index < Source->AceCount; Index++)
        {
            Status = RtlGetAce(Source, Index, (PVOID *)&Ace);
            if (NT_SUCCESS(Status) && SepSaclPartOf(Ace->AceType) == Order[Part])
                Status = RtlAddAce(Sacl, Revision, MAXULONG, Ace, Ace->AceSize);
        }
    }

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Sacl, TAG_ACL);
        return Status;
    }

    *NewSacl = Sacl;
    return STATUS_SUCCESS;
}

static
BOOLEAN
SepTokenCanOwn(
    _In_ PTOKEN Token,
    _In_ PSID Owner)
{
    PSID_AND_ATTRIBUTES Entry;
    ULONG Index;

    for (Index = 0; Index < Token->UserAndGroupCount; Index++)
    {
        Entry = &Token->UserAndGroups[Index];
        if (!RtlEqualSid(Entry->Sid, Owner)) continue;
        if (Entry->Attributes & SE_GROUP_USE_FOR_DENY_ONLY) return FALSE;
        return Index == 0 || (Entry->Attributes & SE_GROUP_OWNER) != 0;
    }

    return FALSE;
}

/* What is created for a client that may only be identified belongs to the process */
static
PTOKEN
SepTokenOfNewOwner(
    _In_ PSECURITY_SUBJECT_CONTEXT Subject)
{
    /* TODO: SE_SERVER_SECURITY in a given descriptor asks for the process as well */
    if (Subject->ClientToken != NULL && Subject->ImpersonationLevel == SecurityIdentification)
        return (PTOKEN)Subject->PrimaryToken;

    return (PTOKEN)SeQuerySubjectContextToken(Subject);
}

/* Whether the caller holds a privilege, which a client that may only be identified does not lend */
static
BOOLEAN
SepSubjectHolds(
    _In_ PSECURITY_SUBJECT_CONTEXT Subject,
    _In_ const LUID *Privilege)
{
    LUID_AND_ATTRIBUTES Wanted;

    Wanted.Luid = *Privilege;
    Wanted.Attributes = 0;

    /* TODO: write down that the privilege was used */
    return SepCanActForClient(Subject) &&
           SepPrivilegeCheck((PTOKEN)SeQuerySubjectContextToken(Subject),
                             &Wanted,
                             1,
                             PRIVILEGE_SET_ALL_NECESSARY,
                             UserMode);
}

/* A system list says what is audited, unless all it holds are entries that say something else */
static
BOOLEAN
SepIsAuditList(
    _In_opt_ PACL Sacl)
{
    PACE_HEADER Ace;
    ULONG Index;

    if (Sacl == NULL || Sacl->AceCount == 0) return TRUE;

    for (Index = 0; Index < Sacl->AceCount; Index++)
    {
        if (!NT_SUCCESS(RtlGetAce(Sacl, Index, (PVOID *)&Ace))) return TRUE;

        switch (Ace->AceType)
        {
            case SYSTEM_MANDATORY_LABEL_ACE_TYPE:
            case SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE:
            case SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE:
            case SYSTEM_ACCESS_FILTER_ACE_TYPE:
                break;

            default:
                return TRUE;
        }
    }

    return FALSE;
}

/* Whether a caller outside the kernel may give a new object this system list, Asked being what it named itself */
static
NTSTATUS
SepCheckNewSacl(
    _In_ PSECURITY_SUBJECT_CONTEXT Subject,
    _In_ const SEP_SD_PARTS *Asked,
    _In_ const SEP_SD_PARTS *Settled,
    _In_ ULONG AutoInheritFlags)
{
    static const SID_IDENTIFIER_AUTHORITY LabelAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    PTOKEN Token = (PTOKEN)SeQuerySubjectContextToken(Subject);
    PACE_HEADER Ace;
    ULONG Index;
    PISID Label;

    if (AutoInheritFlags & SEF_AVOID_PRIVILEGE_CHECK) return STATUS_SUCCESS;

    if (Asked->SaclPresent && SepIsAuditList(Asked->Sacl) && !SepSubjectHolds(Subject, &SeSecurityPrivilege))
        return STATUS_PRIVILEGE_NOT_HELD;

    if (!Settled->SaclPresent || Settled->Sacl == NULL) return STATUS_SUCCESS;

    /* The first label is the one that counts, whether it was named or handed down */
    for (Index = 0; Index < Settled->Sacl->AceCount; Index++)
    {
        if (!NT_SUCCESS(RtlGetAce(Settled->Sacl, Index, (PVOID *)&Ace))) return STATUS_INVALID_ACL;
        if (Ace->AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE) continue;

        Label = (PISID)&((PSYSTEM_MANDATORY_LABEL_ACE)Ace)->SidStart;
        if (!RtlEqualMemory(&Label->IdentifierAuthority, &LabelAuthority, sizeof(LabelAuthority)))
            return STATUS_INVALID_PARAMETER;
        if (Token == NULL) return STATUS_NO_TOKEN;

        if (Label->SubAuthorityCount != 0 &&
            Label->SubAuthority[Label->SubAuthorityCount - 1] > SepGetTokenIntegrityRid(Token) &&
            !SepSubjectHolds(Subject, &SeRelabelPrivilege))
        {
            return STATUS_PRIVILEGE_NOT_HELD;
        }

        break;
    }

    return STATUS_SUCCESS;
}

/* The process and the client are trusted as far as the lower one of them; whoever has no trust level names none */
static
NTSTATUS
SepCheckTrustLabels(
    _In_ PSECURITY_SUBJECT_CONTEXT Subject,
    _In_opt_ PACL Sacl)
{
    PTOKEN Primary = (PTOKEN)Subject->PrimaryToken;
    PTOKEN Client = (PTOKEN)Subject->ClientToken;
    PSID Own = Primary ? Primary->TrustLevelSid : NULL;
    PACE_HEADER Ace;
    ULONG Index;

    if (Client != NULL && SepTrustSidDominates(Own, Client->TrustLevelSid)) Own = Client->TrustLevelSid;
    if (Own == NULL) return STATUS_ACCESS_DENIED;

    for (Index = 0; Sacl != NULL && Index < Sacl->AceCount; Index++)
    {
        if (!NT_SUCCESS(RtlGetAce(Sacl, Index, (PVOID *)&Ace))) return STATUS_INVALID_ACL;
        if (Ace->AceType == SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE &&
            !SepTrustSidDominates(Own, SepGetSidFromAce((PACE)Ace)))
        {
            return STATUS_ACCESS_DENIED;
        }
    }

    return STATUS_SUCCESS;
}

/* Whether a caller may name this owner, Token being the one that would own by itself */
static
NTSTATUS
SepCheckNewOwner(
    _In_ PSECURITY_SUBJECT_CONTEXT Subject,
    _In_opt_ PTOKEN Token,
    _In_ PSID Owner)
{
    if (Token == NULL) return STATUS_INVALID_OWNER;
    if (Token == Subject->ClientToken && !SepCanActForClient(Subject)) return STATUS_INVALID_OWNER;
    if (SepTokenCanOwn(Token, Owner)) return STATUS_SUCCESS;

    return SepSubjectHolds(Subject, &SeRestorePrivilege) ? STATUS_SUCCESS : STATUS_INVALID_OWNER;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * The descriptors the system starts its own objects from. Each one says
 * nothing but the list that protects it, so whoever creates an object from it
 * becomes its owner, which is what a descriptor without an owner means.
 */
CODE_SEG("INIT")
BOOLEAN
NTAPI
SepInitSystemSds(VOID)
{
    PSECURITY_DESCRIPTOR Descriptor[] =
    {
        &SepSystemDefaultSd,
        &SepPublicDefaultSd,
        &SepPublicOpenSd,
        &SepPublicDefaultUnrestrictedSd,
        &SepPublicOpenUnrestrictedSd,
    };
    PACL *List[] =
    {
        &SeSystemDefaultDacl,
        &SePublicDefaultDacl,
        &SePublicOpenDacl,
        &SePublicDefaultUnrestrictedDacl,
        &SePublicOpenUnrestrictedDacl,
    };
    ULONG i;

    PAGED_CODE();

    for (i = 0; i < RTL_NUMBER_OF(Descriptor); i++)
    {
        if (!NT_SUCCESS(RtlCreateSecurityDescriptor(Descriptor[i],
                                                    SECURITY_DESCRIPTOR_REVISION)) ||
            !NT_SUCCESS(RtlSetDaclSecurityDescriptor(Descriptor[i],
                                                     TRUE,
                                                     *List[i],
                                                     FALSE)))
        {
            DPRINT1("SE: could not settle the descriptors the system starts from\n");
            return FALSE;
        }
    }

    return TRUE;
}

/*
 * Takes a copy of a descriptor the caller handed in, so what it says cannot
 * change once it has been read, and in the one form that stands on its own.
 */
NTSTATUS
NTAPI
SeCaptureSecurityDescriptor(
    _In_ PSECURITY_DESCRIPTOR OriginalSecurityDescriptor,
    _In_ KPROCESSOR_MODE CurrentMode,
    _In_ POOL_TYPE PoolType,
    _In_ BOOLEAN CaptureIfKernel,
    _Out_ PSECURITY_DESCRIPTOR *CapturedSecurityDescriptor)
{
    SEP_SD_PARTS Parts;
    NTSTATUS Status = STATUS_SUCCESS;
    PISECURITY_DESCRIPTOR Given;
    BOOLEAN FromUser;
    ULONG Control;

    PAGED_CODE();

    *CapturedSecurityDescriptor = NULL;

    if (OriginalSecurityDescriptor == NULL) return STATUS_SUCCESS;

    if (CurrentMode == KernelMode && !CaptureIfKernel)
    {
        *CapturedSecurityDescriptor = OriginalSecurityDescriptor;
        return STATUS_SUCCESS;
    }

    Given = OriginalSecurityDescriptor;
    FromUser = (BOOLEAN)(CurrentMode != KernelMode);

    _SEH2_TRY
    {
        if (FromUser)
        {
            ProbeForRead(Given,
                         sizeof(SECURITY_DESCRIPTOR_RELATIVE),
                         sizeof(ULONG));
        }

        if (Given->Revision != SECURITY_DESCRIPTOR_REVISION)
            _SEH2_YIELD(return STATUS_UNKNOWN_REVISION);

        if (FromUser)
        {
            if (Given->Control & SE_SELF_RELATIVE)
            {
                ProbeForRead(Given,
                             RtlLengthSecurityDescriptor(Given),
                             sizeof(ULONG));
            }
            else
            {
                ProbeForRead(Given, sizeof(SECURITY_DESCRIPTOR), sizeof(ULONG));
            }
        }

        SepReadParts(Given, &Parts);

        /* A descriptor of pointers points outside itself, so each part is
         * reached in turn */
        if (FromUser && !(Parts.Control & SE_SELF_RELATIVE))
            SepProbeParts(&Parts);

        Status = SepCheckParts(&Parts);
        if (!NT_SUCCESS(Status))
            _SEH2_YIELD(return Status);

        Control = Parts.Control & ~SE_SELF_RELATIVE;
        if (Parts.DaclPresent) Control |= SE_DACL_PRESENT;
        if (Parts.SaclPresent) Control |= SE_SACL_PRESENT;

        Status = SepNewDescriptor((SECURITY_DESCRIPTOR_CONTROL)Control,
                                  &Parts,
                                  PoolType,
                                  CapturedSecurityDescriptor);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
SeReleaseSecurityDescriptor(
    _In_ PSECURITY_DESCRIPTOR CapturedSecurityDescriptor,
    _In_ KPROCESSOR_MODE CurrentMode,
    _In_ BOOLEAN CaptureIfKernelMode)
{
    PAGED_CODE();

    /* Only a copy is ours to let go of */
    if ((CapturedSecurityDescriptor != NULL) &&
        (CurrentMode != KernelMode || CaptureIfKernelMode))
    {
        ExFreePoolWithTag(CapturedSecurityDescriptor, TAG_SD);
    }

    return STATUS_SUCCESS;
}

/*
 * Says whether a block of the given size holds a descriptor that stands on
 * its own, with every part it names lying inside it.
 */
BOOLEAN
NTAPI
SeValidSecurityDescriptor(
    _In_ ULONG Length,
    _In_ PSECURITY_DESCRIPTOR _SecurityDescriptor)
{
    PISECURITY_DESCRIPTOR_RELATIVE Flat = _SecurityDescriptor;
    ULONG Offset[SEP_PART_COUNT];
    ULONG Least[SEP_PART_COUNT];
    ULONG Measured;
    PVOID Part;
    ULONG i;

    PAGED_CODE();

    if (Length < sizeof(SECURITY_DESCRIPTOR_RELATIVE)) return FALSE;
    if (Flat->Revision != SECURITY_DESCRIPTOR_REVISION) return FALSE;
    if (!(Flat->Control & SE_SELF_RELATIVE)) return FALSE;

    Offset[SEP_PART_SACL] = (Flat->Control & SE_SACL_PRESENT) ? Flat->Sacl : 0;
    Offset[SEP_PART_DACL] = (Flat->Control & SE_DACL_PRESENT) ? Flat->Dacl : 0;
    Offset[SEP_PART_OWNER] = Flat->Owner;
    Offset[SEP_PART_GROUP] = Flat->Group;

    Least[SEP_PART_SACL] = sizeof(ACL);
    Least[SEP_PART_DACL] = sizeof(ACL);
    Least[SEP_PART_OWNER] = sizeof(SID);
    Least[SEP_PART_GROUP] = sizeof(SID);

    for (i = 0; i < SEP_PART_COUNT; i++)
    {
        if (Offset[i] == 0) continue;

        if (Offset[i] < sizeof(SECURITY_DESCRIPTOR_RELATIVE)) return FALSE;
        if (Offset[i] > Length - Least[i]) return FALSE;

        Part = (PUCHAR)Flat + Offset[i];

        if (i == SEP_PART_SACL || i == SEP_PART_DACL)
        {
            Measured = ((PACL)Part)->AclSize;
            if (Offset[i] + Measured > Length) return FALSE;
            if (!RtlValidAcl(Part)) return FALSE;
            continue;
        }

        if (!RtlValidSid(Part)) return FALSE;

        Measured = RtlLengthSid(Part);
        if (Offset[i] + Measured > Length) return FALSE;
    }

    return TRUE;
}

/* A creator below medium integrity marks what it makes with its own level, any other one where a policy is asked for */
static
NTSTATUS
SepAddCreatorLabel(
    _In_opt_ PTOKEN Token,
    _In_ ACCESS_MASK Policy,
    _Inout_ PSEP_SD_PARTS Settled)
{
    ULONG SidBuffer[(FIELD_OFFSET(SID, SubAuthority) + sizeof(ULONG)) / sizeof(ULONG) + 1];
    PSID LabelSid = (PSID)SidBuffer;
    ULONG LabelLength;
    PACL Label;
    PACL Sacl = NULL;
    ULONG Rid;
    NTSTATUS Status;

    if (Token == NULL) return STATUS_SUCCESS;

    Rid = SepGetTokenIntegrityRid(Token);
    if (Policy == 0 && Rid >= SECURITY_MANDATORY_MEDIUM_RID) return STATUS_SUCCESS;
    if (Settled->SaclPresent && SepAclHasParts(Settled->Sacl, LABEL_SECURITY_INFORMATION)) return STATUS_SUCCESS;

    RtlInitializeSid(LabelSid, &SeMandatoryLabelAuthority, 1);
    *RtlSubAuthoritySid(LabelSid, 0) = Rid;

    LabelLength = sizeof(ACL) + FIELD_OFFSET(SYSTEM_MANDATORY_LABEL_ACE, SidStart) + RtlLengthSid(LabelSid);
    Label = ExAllocatePoolWithTag(PagedPool, LabelLength, TAG_ACL);
    if (Label == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = RtlCreateAcl(Label, LabelLength, ACL_REVISION);
    if (NT_SUCCESS(Status))
    {
        Status = RtlAddMandatoryAce(Label,
                                    ACL_REVISION,
                                    0,
                                    LabelSid,
                                    SYSTEM_MANDATORY_LABEL_ACE_TYPE,
                                    Policy ? Policy : SYSTEM_MANDATORY_LABEL_NO_WRITE_UP);
    }

    if (NT_SUCCESS(Status))
        Status = SepBuildPartSacl(Label, LABEL_SECURITY_INFORMATION,
                                  Settled->SaclPresent ? Settled->Sacl : NULL, &Sacl);

    ExFreePoolWithTag(Label, TAG_ACL);
    if (!NT_SUCCESS(Status)) return Status;

    if (Settled->Sacl != NULL) ExFreePoolWithTag(Settled->Sacl, TAG_ACL);
    Settled->Sacl = Sacl;
    Settled->SaclPresent = TRUE;

    return STATUS_SUCCESS;
}

/*
 * Settles what protects a new object: what the caller asked for, then what
 * the container it is made in passes down, then what its token carries. The
 * answer stands on its own and is the caller's to give back.
 */
NTSTATUS
NTAPI
SeAssignSecurityEx(
    _In_opt_ PSECURITY_DESCRIPTOR ParentDescriptor,
    _In_opt_ PSECURITY_DESCRIPTOR ExplicitDescriptor,
    _Out_ PSECURITY_DESCRIPTOR *NewDescriptor,
    _In_opt_ GUID *ObjectType,
    _In_ BOOLEAN IsDirectoryObject,
    _In_ ULONG AutoInheritFlags,
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectContext,
    _In_ PGENERIC_MAPPING GenericMapping,
    _In_ POOL_TYPE PoolType)
{
    SEP_SD_PARTS Asked;
    SEP_SD_PARTS Above;
    SEP_SD_PARTS Settled;
    BOOLEAN DaclInherited = FALSE;
    BOOLEAN SaclInherited = FALSE;
    BOOLEAN DaclDefaulted = FALSE;
    BOOLEAN SaclDefaulted = FALSE;
    BOOLEAN OwnerDefaulted = FALSE;
    ULONG Control = 0;
    PTOKEN Token;
    PTOKEN Owning;
    NTSTATUS Status;

    PAGED_CODE();

    *NewDescriptor = NULL;

    SepReadParts(ExplicitDescriptor, &Asked);
    SepReadParts(ParentDescriptor, &Above);
    RtlZeroMemory(&Settled, sizeof(Settled));

    SeLockSubjectContext(SubjectContext);

    Token = (PTOKEN)SeQuerySubjectContextToken(SubjectContext);
    Owning = SepTokenOfNewOwner(SubjectContext);

    if (Asked.SaclPresent && SepAclHasParts(Asked.Sacl, PROCESS_TRUST_LABEL_SECURITY_INFORMATION))
    {
        Status = SepCheckTrustLabels(SubjectContext, Asked.Sacl);
        if (!NT_SUCCESS(Status))
        {
            SeUnlockSubjectContext(SubjectContext);
            return Status;
        }
    }

    /* Whoever was named, else whoever holds the container, else the caller */
    Settled.Owner = Asked.Owner;

    if (Settled.Owner == NULL && (AutoInheritFlags & SEF_DEFAULT_OWNER_FROM_PARENT))
        Settled.Owner = Above.Owner;

    if (Settled.Owner == NULL)
    {
        if (Owning == NULL)
        {
            SeUnlockSubjectContext(SubjectContext);
            return STATUS_INVALID_OWNER;
        }

        Settled.Owner = Owning->UserAndGroups[Owning->DefaultOwnerIndex].Sid;
        OwnerDefaulted = TRUE;
    }

    Settled.Group = Asked.Group;

    if (Settled.Group == NULL && (AutoInheritFlags & SEF_DEFAULT_GROUP_FROM_PARENT))
        Settled.Group = Above.Group;

    if (Settled.Group == NULL && Owning != NULL) Settled.Group = Owning->PrimaryGroup;

    /* TODO: automatic inheritance does not add the container's ACEs to an explicit list, it only replaces a missing one */
    Status = SepInheritAcl(IsDirectoryObject,
                           GenericMapping,
                           ObjectType,
                           Settled.Owner,
                           Settled.Group,
                           Asked.Dacl,
                           Asked.DaclPresent,
                           Asked.DaclDefaulted,
                           (Above.DaclPresent && !(Asked.Control & SE_DACL_PROTECTED)) ? Above.Dacl : NULL,
                           (Token != NULL) ? Token->DefaultDacl : NULL,
                           (BOOLEAN)((AutoInheritFlags & SEF_DACL_AUTO_INHERIT) != 0),
                           &Settled.Dacl,
                           &Settled.DaclPresent,
                           &DaclInherited,
                           &DaclDefaulted);

    if (NT_SUCCESS(Status))
    {
        Status = SepInheritAcl(IsDirectoryObject,
                               GenericMapping,
                               ObjectType,
                               Settled.Owner,
                               Settled.Group,
                               Asked.Sacl,
                               Asked.SaclPresent,
                               Asked.SaclDefaulted,
                               (Above.SaclPresent && !(Asked.Control & SE_SACL_PROTECTED)) ? Above.Sacl : NULL,
                               NULL,
                               (BOOLEAN)((AutoInheritFlags & SEF_SACL_AUTO_INHERIT) != 0),
                               &Settled.Sacl,
                               &Settled.SaclPresent,
                               &SaclInherited,
                               &SaclDefaulted);
    }

    if (NT_SUCCESS(Status)) Status = SepAddCreatorLabel(Token, (AutoInheritFlags & SEF_MACL_VALID_FLAGS) >> 8, &Settled);

    if (NT_SUCCESS(Status) && ExGetPreviousMode() != KernelMode)
    {
        Status = SepCheckNewSacl(SubjectContext, &Asked, &Settled, AutoInheritFlags);

        if (NT_SUCCESS(Status) && !OwnerDefaulted && !(AutoInheritFlags & SEF_AVOID_OWNER_CHECK))
            Status = SepCheckNewOwner(SubjectContext, Owning, Settled.Owner);
    }

    if (NT_SUCCESS(Status))
    {
        if (Settled.DaclPresent) Control |= SE_DACL_PRESENT;
        if (Settled.SaclPresent) Control |= SE_SACL_PRESENT;
        if (DaclDefaulted) Control |= SE_DACL_DEFAULTED;
        if (SaclDefaulted) Control |= SE_SACL_DEFAULTED;

        /* A list made under automatic inheritance takes part in it, and protection comes from the caller */
        if (Settled.DaclPresent && (AutoInheritFlags & SEF_DACL_AUTO_INHERIT))
            Control |= SE_DACL_AUTO_INHERITED;
        if (AutoInheritFlags & SEF_SACL_AUTO_INHERIT)
            Control |= SE_SACL_AUTO_INHERITED;
        Control |= Asked.Control & (SE_DACL_PROTECTED | SE_SACL_PROTECTED);

        Status = SepNewDescriptor((SECURITY_DESCRIPTOR_CONTROL)Control,
                                  &Settled,
                                  PoolType,
                                  NewDescriptor);
    }

    SeUnlockSubjectContext(SubjectContext);

    if (Settled.Dacl != NULL) ExFreePoolWithTag(Settled.Dacl, TAG_ACL);
    if (Settled.Sacl != NULL) ExFreePoolWithTag(Settled.Sacl, TAG_ACL);

    return Status;
}

NTSTATUS
NTAPI
SeAssignSecurity(
    _In_opt_ PSECURITY_DESCRIPTOR ParentDescriptor,
    _In_opt_ PSECURITY_DESCRIPTOR ExplicitDescriptor,
    _Out_ PSECURITY_DESCRIPTOR *NewDescriptor,
    _In_ BOOLEAN IsDirectoryObject,
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectContext,
    _In_ PGENERIC_MAPPING GenericMapping,
    _In_ POOL_TYPE PoolType)
{
    /* Nothing is said about object types, and nothing is inherited by itself */
    return SeAssignSecurityEx(ParentDescriptor,
                              ExplicitDescriptor,
                              NewDescriptor,
                              NULL,
                              IsDirectoryObject,
                              0,
                              SubjectContext,
                              GenericMapping,
                              PoolType);
}

NTSTATUS
NTAPI
SeDeassignSecurity(
    _Inout_ PSECURITY_DESCRIPTOR *SecurityDescriptor)
{
    PSECURITY_DESCRIPTOR Done = *SecurityDescriptor;

    PAGED_CODE();

    *SecurityDescriptor = NULL;

    if (Done != NULL) ExFreePoolWithTag(Done, TAG_SD);

    return STATUS_SUCCESS;
}

/*
 * Hands back the parts of an object's descriptor that were asked for, in the
 * form that stands on its own, and says how much room they take.
 */
NTSTATUS
NTAPI
SeQuerySecurityDescriptorInfo(
    _In_ PSECURITY_INFORMATION SecurityInformation,
    _Out_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PULONG Length,
    _Inout_ PSECURITY_DESCRIPTOR *ObjectsSecurityDescriptor)
{
    SECURITY_INFORMATION Wanted = *SecurityInformation;
    SEP_SD_PARTS Held;
    SEP_SD_PARTS Told;
    PACL PartSacl = NULL;
    ULONG Control = 0;
    ULONG Needed = 0;
    NTSTATUS Status;

    PAGED_CODE();

    SepReadParts(*ObjectsSecurityDescriptor, &Held);
    RtlZeroMemory(&Told, sizeof(Told));

    if (Wanted & OWNER_SECURITY_INFORMATION) Told.Owner = Held.Owner;
    if (Wanted & GROUP_SECURITY_INFORMATION) Told.Group = Held.Group;

    if (Wanted & DACL_SECURITY_INFORMATION)
    {
        Told.Dacl = Held.Dacl;
        Told.DaclPresent = Held.DaclPresent;

        if (Held.DaclPresent) Control |= SE_DACL_PRESENT;
        Control |= Held.Control & (SE_DACL_DEFAULTED | SE_DACL_AUTO_INHERITED |
                                   SE_DACL_AUTO_INHERIT_REQ | SE_DACL_PROTECTED);
    }

    if (Wanted & SACL_SECURITY_INFORMATION)
    {
        Told.Sacl = Held.Sacl;
        Told.SaclPresent = Held.SaclPresent;

        if (Held.SaclPresent) Control |= SE_SACL_PRESENT;
        Control |= Held.Control & (SE_SACL_DEFAULTED | SE_SACL_AUTO_INHERITED |
                                   SE_SACL_AUTO_INHERIT_REQ | SE_SACL_PROTECTED);
    }
    else if ((Wanted & SEP_SACL_PARTS) && Held.SaclPresent)
    {
        /* Asking for the label, the resource attributes or the scoped policies shows those entries of the SACL and nothing else */
        if (Held.Sacl != NULL)
        {
            Status = SepBuildPartSacl(Held.Sacl, Wanted & SEP_SACL_PARTS, NULL, &PartSacl);
            if (!NT_SUCCESS(Status)) return Status;
        }

        Told.Sacl = PartSacl;
        Told.SaclPresent = TRUE;
        Control |= SE_SACL_PRESENT;
        Control |= Held.Control & (SE_SACL_DEFAULTED | SE_SACL_AUTO_INHERITED);
    }

    /* Asking with no room to write in is asking how much room it takes */
    SepWriteParts(NULL, &Needed, (SECURITY_DESCRIPTOR_CONTROL)Control, &Told);

    if (SecurityDescriptor == NULL || *Length < Needed)
    {
        *Length = Needed;
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    else
    {
        Status = SepWriteParts(SecurityDescriptor,
                               Length,
                               (SECURITY_DESCRIPTOR_CONTROL)Control,
                               &Told);
    }

    if (PartSacl != NULL) ExFreePoolWithTag(PartSacl, TAG_ACL);
    return Status;
}

/* The inheritance bits a list that is being set takes from the caller's descriptor; PROTECTED_* information is the Win32 layer's to turn into that control */
static
SECURITY_DESCRIPTOR_CONTROL
SepSetListControl(
    _In_ SECURITY_DESCRIPTOR_CONTROL Given,
    _In_ ULONG AutoInheritFlags,
    _In_ BOOLEAN Sacl)
{
    SECURITY_DESCRIPTOR_CONTROL Defaulted = Sacl ? SE_SACL_DEFAULTED : SE_DACL_DEFAULTED;
    SECURITY_DESCRIPTOR_CONTROL Protected = Sacl ? SE_SACL_PROTECTED : SE_DACL_PROTECTED;
    SECURITY_DESCRIPTOR_CONTROL Inherited = Sacl ? SE_SACL_AUTO_INHERITED : SE_DACL_AUTO_INHERITED;
    SECURITY_DESCRIPTOR_CONTROL Request = Sacl ? SE_SACL_AUTO_INHERIT_REQ : SE_DACL_AUTO_INHERIT_REQ;
    ULONG Auto = Sacl ? SEF_SACL_AUTO_INHERIT : SEF_DACL_AUTO_INHERIT;
    SECURITY_DESCRIPTOR_CONTROL Control;

    Control = Given & (Defaulted | Protected);

    /* A SACL keeps the caller's bits; a DACL stays auto-inherited without automatic inheritance only on request */
    if (Sacl || (AutoInheritFlags & Auto))
        Control |= Given & (Inherited | Request);
    else if ((Given & (Inherited | Request)) == (Inherited | Request))
        Control |= Inherited;

    return Control;
}

/*
 * Changes the parts of an object's descriptor the caller named and leaves the
 * rest as they stand. What comes back is a new block; what the object held is
 * the caller's to let go of.
 */
NTSTATUS
NTAPI
SeSetSecurityDescriptorInfoEx(
    _In_opt_ PVOID Object,
    _In_ PSECURITY_INFORMATION SecurityInformation,
    _In_ PSECURITY_DESCRIPTOR ModificationDescriptor,
    _Inout_ PSECURITY_DESCRIPTOR *ObjectsSecurityDescriptor,
    _In_ ULONG AutoInheritFlags,
    _In_ POOL_TYPE PoolType,
    _In_ PGENERIC_MAPPING GenericMapping)
{
    SECURITY_INFORMATION Wanted = *SecurityInformation;
    SEP_SD_PARTS Held;
    SEP_SD_PARTS Given;
    SEP_SD_PARTS Next;
    PACL ReadDacl = NULL;
    PACL ReadSacl = NULL;
    ULONG Control;
    ULONG Length;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Object);

    SepReadParts(*ObjectsSecurityDescriptor, &Held);
    SepReadParts(ModificationDescriptor, &Given);

    Next = Held;
    Control = Held.Control &
              (SE_DACL_DEFAULTED | SE_SACL_DEFAULTED |
               SE_DACL_AUTO_INHERITED | SE_SACL_AUTO_INHERITED |
               SE_DACL_AUTO_INHERIT_REQ | SE_SACL_AUTO_INHERIT_REQ |
               SE_DACL_PROTECTED | SE_SACL_PROTECTED);

    if (Wanted & OWNER_SECURITY_INFORMATION)
    {
        if (Given.Owner == NULL) return STATUS_INVALID_OWNER;
        Next.Owner = Given.Owner;
    }

    if (Wanted & GROUP_SECURITY_INFORMATION)
    {
        if (Given.Group == NULL) return STATUS_INVALID_PRIMARY_GROUP;
        Next.Group = Given.Group;
    }

    /* A list that is set is read as this object's own rights from here on */
    if (Wanted & DACL_SECURITY_INFORMATION)
    {
        Next.Dacl = NULL;
        Next.DaclPresent = Given.DaclPresent;
        Control &= ~(SE_DACL_DEFAULTED | SE_DACL_AUTO_INHERITED |
                     SE_DACL_AUTO_INHERIT_REQ | SE_DACL_PROTECTED);
        Control |= SepSetListControl(Given.Control, AutoInheritFlags, FALSE);

        if (Given.DaclPresent && Given.Dacl != NULL)
        {
            Length = 0;
            Status = SepPropagateAcl(NULL, &Length, Given.Dacl, Next.Owner,
                                     Next.Group, FALSE, FALSE, FALSE, NULL,
                                     GenericMapping);
            if (NT_SUCCESS(Status))
            {
                ReadDacl = ExAllocatePoolWithTag(PagedPool, Length, TAG_ACL);
                if (ReadDacl == NULL) Status = STATUS_INSUFFICIENT_RESOURCES;
            }

            if (NT_SUCCESS(Status))
            {
                Status = SepPropagateAcl(ReadDacl, &Length, Given.Dacl,
                                         Next.Owner, Next.Group, FALSE, FALSE,
                                         FALSE, NULL, GenericMapping);
            }

            Next.Dacl = ReadDacl;
        }
    }

    if (NT_SUCCESS(Status) && (Wanted & PROCESS_TRUST_LABEL_SECURITY_INFORMATION))
    {
        SECURITY_SUBJECT_CONTEXT Subject;

        SeCaptureSubjectContext(&Subject);
        Status = SepCheckTrustLabels(&Subject, Given.SaclPresent ? Given.Sacl : NULL);
        SeReleaseSubjectContext(&Subject);
    }

    if (NT_SUCCESS(Status) && (Wanted & SACL_SECURITY_INFORMATION))
    {
        Next.Sacl = NULL;
        Next.SaclPresent = Given.SaclPresent;
        Control &= ~(SE_SACL_DEFAULTED | SE_SACL_AUTO_INHERITED |
                     SE_SACL_AUTO_INHERIT_REQ | SE_SACL_PROTECTED);
        Control |= SepSetListControl(Given.Control, AutoInheritFlags, TRUE);

        if (Given.SaclPresent && Given.Sacl != NULL)
        {
            Length = 0;
            Status = SepPropagateAcl(NULL, &Length, Given.Sacl, Next.Owner,
                                     Next.Group, FALSE, FALSE, FALSE, NULL,
                                     GenericMapping);
            if (NT_SUCCESS(Status))
            {
                ReadSacl = ExAllocatePoolWithTag(PagedPool, Length, TAG_ACL);
                if (ReadSacl == NULL) Status = STATUS_INSUFFICIENT_RESOURCES;
            }

            if (NT_SUCCESS(Status))
            {
                Status = SepPropagateAcl(ReadSacl, &Length, Given.Sacl,
                                         Next.Owner, Next.Group, FALSE, FALSE,
                                         FALSE, NULL, GenericMapping);
            }

            Next.Sacl = ReadSacl;
        }

        /* The parts of the SACL that are not set as well stay as the object holds them, whatever the new list says */
        if (NT_SUCCESS(Status) &&
            (SepAclHasParts(ReadSacl, SEP_SACL_PARTS & ~Wanted) ||
             (Held.SaclPresent && SepAclHasParts(Held.Sacl, SEP_SACL_PARTS & ~Wanted))))
        {
            PACL Merged = NULL;

            Status = SepBuildPartSacl(Held.SaclPresent ? Held.Sacl : NULL, SEP_SACL_PARTS & ~Wanted, ReadSacl, &Merged);
            if (NT_SUCCESS(Status))
            {
                if (ReadSacl != NULL) ExFreePoolWithTag(ReadSacl, TAG_ACL);
                ReadSacl = Merged;
                Next.Sacl = Merged;
                Next.SaclPresent = TRUE;
            }
        }
    }
    else if (NT_SUCCESS(Status) && (Wanted & SEP_SACL_PARTS))
    {
        /* A part is set by replacing its entries of the SACL; whatever else it holds stays */
        Status = SepBuildPartSacl(Given.SaclPresent ? Given.Sacl : NULL,
                                  Wanted & SEP_SACL_PARTS,
                                  Held.SaclPresent ? Held.Sacl : NULL,
                                  &ReadSacl);
        Next.Sacl = ReadSacl;
        Next.SaclPresent = TRUE;
        Control &= ~(SE_SACL_DEFAULTED | SE_SACL_AUTO_INHERITED);

        /* A part set under the inheritance model marks the SACL as converted to it (Automatic Propagation of Inheritable ACEs) */
        if ((Given.Control & (SE_SACL_AUTO_INHERITED | SE_SACL_AUTO_INHERIT_REQ)) ==
            (SE_SACL_AUTO_INHERITED | SE_SACL_AUTO_INHERIT_REQ))
        {
            Control |= SE_SACL_AUTO_INHERITED;
        }
    }

    if (NT_SUCCESS(Status) && (Wanted & OWNER_SECURITY_INFORMATION) &&
        !(AutoInheritFlags & SEF_AVOID_PRIVILEGE_CHECK))
    {
        SECURITY_SUBJECT_CONTEXT Subject;

        SeCaptureSubjectContext(&Subject);
        SeLockSubjectContext(&Subject);
        Status = SepCheckNewOwner(&Subject,
                                  (PTOKEN)SeQuerySubjectContextToken(&Subject),
                                  Next.Owner);
        SeUnlockSubjectContext(&Subject);
        SeReleaseSubjectContext(&Subject);
    }

    if (NT_SUCCESS(Status))
    {
        if (Next.DaclPresent) Control |= SE_DACL_PRESENT;
        if (Next.SaclPresent) Control |= SE_SACL_PRESENT;

        Status = SepNewDescriptor((SECURITY_DESCRIPTOR_CONTROL)Control,
                                  &Next,
                                  PoolType,
                                  ObjectsSecurityDescriptor);
    }

    if (ReadDacl != NULL) ExFreePoolWithTag(ReadDacl, TAG_ACL);
    if (ReadSacl != NULL) ExFreePoolWithTag(ReadSacl, TAG_ACL);

    return Status;
}

NTSTATUS
NTAPI
SeSetSecurityDescriptorInfo(
    _In_opt_ PVOID Object,
    _In_ PSECURITY_INFORMATION SecurityInformation,
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PSECURITY_DESCRIPTOR *ObjectsSecurityDescriptor,
    _In_ POOL_TYPE PoolType,
    _In_ PGENERIC_MAPPING GenericMapping)
{
    /* Nothing is inherited by itself when the caller says nothing about it */
    return SeSetSecurityDescriptorInfoEx(Object,
                                         SecurityInformation,
                                         SecurityDescriptor,
                                         ObjectsSecurityDescriptor,
                                         0,
                                         PoolType,
                                         GenericMapping);
}

/* Writes a descriptor that keeps nothing back from anyone */
NTSTATUS
NTAPI
SeSetWorldSecurityDescriptor(
    _In_ SECURITY_INFORMATION SecurityInformation,
    _In_ PISECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ PULONG BufferLength)
{
    SEP_SD_PARTS Parts;
    ULONG Control = 0;
    ULONG DaclLength;
    NTSTATUS Status;
    ULONG Length;

    PAGED_CODE();

    RtlZeroMemory(&Parts, sizeof(Parts));

    if (SecurityInformation & DACL_SECURITY_INFORMATION)
    {
        DaclLength = (ULONG)(sizeof(ACL) + FIELD_OFFSET(KNOWN_ACE, SidStart) +
                             RtlLengthSid(SeWorldSid));

        Parts.Dacl = ExAllocatePoolWithTag(PagedPool, DaclLength, TAG_ACL);
        if (Parts.Dacl == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        Status = RtlCreateAcl(Parts.Dacl, DaclLength, ACL_REVISION);
        if (NT_SUCCESS(Status))
        {
            Status = RtlAddAccessAllowedAce(Parts.Dacl,
                                            ACL_REVISION,
                                            GENERIC_ALL,
                                            SeWorldSid);
        }

        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Parts.Dacl, TAG_ACL);
            return Status;
        }

        Parts.DaclPresent = TRUE;
        Control |= SE_DACL_PRESENT;
    }

    Length = *BufferLength;

    Status = SepWriteParts(SecurityDescriptor,
                           &Length,
                           (SECURITY_DESCRIPTOR_CONTROL)Control,
                           &Parts);

    *BufferLength = Length;

    if (Parts.Dacl != NULL) ExFreePoolWithTag(Parts.Dacl, TAG_ACL);

    return Status;
}

/* What a descriptor costs the quota it is charged against */
NTSTATUS
NTAPI
SeComputeQuotaInformationSize(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Out_ PULONG QuotaInfoSize)
{
    SEP_SD_PARTS Parts;
    PVOID Part[SEP_PART_COUNT];
    ULONG Size[SEP_PART_COUNT];
    ULONG Charged = 0;
    ULONG i;

    PAGED_CODE();

    SepReadParts(SecurityDescriptor, &Parts);
    SepMeasureParts(&Parts, Part, Size);

    for (i = 0; i < SEP_PART_COUNT; i++)
        Charged += ALIGN_UP(Size[i], ULONG);

    *QuotaInfoSize = Charged;
    return STATUS_SUCCESS;
}
