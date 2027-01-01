/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Security of private objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#define NDEBUG
#include <debug.h>

#define TAG_SECURITY 'eSlR'
#define RTLP_SACL_PARTS \
    (SACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION | ATTRIBUTE_SECURITY_INFORMATION | \
     SCOPE_SECURITY_INFORMATION | PROCESS_TRUST_LABEL_SECURITY_INFORMATION | ACCESS_FILTER_SECURITY_INFORMATION)

/* security.c */
NTSTATUS
NTAPI
RtlpNewSecurityObject(
    _In_opt_ PSECURITY_DESCRIPTOR ParentDescriptor,
    _In_opt_ PSECURITY_DESCRIPTOR CreatorDescriptor,
    _Outptr_ PSECURITY_DESCRIPTOR *NewDescriptor,
    _In_reads_opt_(GuidCount) LPGUID *ObjectTypes,
    _In_ ULONG GuidCount,
    _In_ BOOLEAN IsDirectoryObject,
    _In_ ULONG AutoInheritFlags,
    _In_opt_ HANDLE Token,
    _In_ PGENERIC_MAPPING GenericMapping);

NTSTATUS
NTAPI
RtlpSetSecurityObject(
    _In_opt_ PVOID Object,
    _In_ SECURITY_INFORMATION SecurityInformation,
    _In_ PSECURITY_DESCRIPTOR ModificationDescriptor,
    _Inout_ PSECURITY_DESCRIPTOR *ObjectsSecurityDescriptor,
    _In_ ULONG AutoInheritFlags,
    _In_ ULONG PoolType,
    _In_ PGENERIC_MAPPING GenericMapping,
    _In_opt_ HANDLE Token);

NTSTATUS
NTAPI
RtlpConvertToAutoInheritSecurityObject(
    _In_opt_ PSECURITY_DESCRIPTOR ParentDescriptor,
    _In_ PSECURITY_DESCRIPTOR CreatorDescriptor,
    _Outptr_ PSECURITY_DESCRIPTOR *NewDescriptor,
    _In_opt_ LPGUID ObjectType,
    _In_ BOOLEAN IsDirectoryObject,
    _In_ PGENERIC_MAPPING GenericMapping);

NTSTATUS
NTAPI
RtlNewSecurityObjectWithMultipleInheritance(
    _In_opt_ PSECURITY_DESCRIPTOR ParentDescriptor,
    _In_opt_ PSECURITY_DESCRIPTOR CreatorDescriptor,
    _Outptr_ PSECURITY_DESCRIPTOR *NewDescriptor,
    _In_reads_opt_(GuidCount) LPGUID *ObjectTypes,
    _In_ ULONG GuidCount,
    _In_ BOOLEAN IsDirectoryObject,
    _In_ ULONG AutoInheritFlags,
    _In_opt_ HANDLE Token,
    _In_ PGENERIC_MAPPING GenericMapping)
{
    return RtlpNewSecurityObject(ParentDescriptor, CreatorDescriptor, NewDescriptor, ObjectTypes, GuidCount,
                                 IsDirectoryObject, AutoInheritFlags, Token, GenericMapping);
}

NTSTATUS
NTAPI
RtlNewSecurityObjectEx(
    _In_opt_ PSECURITY_DESCRIPTOR ParentDescriptor,
    _In_opt_ PSECURITY_DESCRIPTOR CreatorDescriptor,
    _Outptr_ PSECURITY_DESCRIPTOR *NewDescriptor,
    _In_opt_ LPGUID ObjectType,
    _In_ BOOLEAN IsDirectoryObject,
    _In_ ULONG AutoInheritFlags,
    _In_opt_ HANDLE Token,
    _In_ PGENERIC_MAPPING GenericMapping)
{
    return RtlNewSecurityObjectWithMultipleInheritance(ParentDescriptor, CreatorDescriptor, NewDescriptor,
                                                       ObjectType ? &ObjectType : NULL, ObjectType != NULL, IsDirectoryObject,
                                                       AutoInheritFlags, Token, GenericMapping);
}

NTSTATUS
NTAPI
RtlNewSecurityObject(
    _In_opt_ PSECURITY_DESCRIPTOR ParentDescriptor,
    _In_opt_ PSECURITY_DESCRIPTOR CreatorDescriptor,
    _Outptr_ PSECURITY_DESCRIPTOR *NewDescriptor,
    _In_ BOOLEAN IsDirectoryObject,
    _In_opt_ HANDLE Token,
    _In_ PGENERIC_MAPPING GenericMapping)
{
    return RtlpNewSecurityObject(ParentDescriptor, CreatorDescriptor, NewDescriptor, NULL, 0, IsDirectoryObject, 0, Token,
                                 GenericMapping);
}

NTSTATUS
NTAPI
RtlSetSecurityObjectEx(
    _In_ SECURITY_INFORMATION SecurityInformation,
    _In_ PSECURITY_DESCRIPTOR ModificationDescriptor,
    _Inout_ PSECURITY_DESCRIPTOR *ObjectsSecurityDescriptor,
    _In_ ULONG AutoInheritFlags,
    _In_ PGENERIC_MAPPING GenericMapping,
    _In_opt_ HANDLE Token)
{
    return RtlpSetSecurityObject(NULL, SecurityInformation, ModificationDescriptor, ObjectsSecurityDescriptor,
                                 AutoInheritFlags, PagedPool, GenericMapping, Token);
}

NTSTATUS
NTAPI
RtlSetSecurityObject(
    _In_ SECURITY_INFORMATION SecurityInformation,
    _In_ PSECURITY_DESCRIPTOR ModificationDescriptor,
    _Inout_ PSECURITY_DESCRIPTOR *ObjectsSecurityDescriptor,
    _In_ PGENERIC_MAPPING GenericMapping,
    _In_opt_ HANDLE Token)
{
    return RtlSetSecurityObjectEx(SecurityInformation, ModificationDescriptor, ObjectsSecurityDescriptor, 0, GenericMapping,
                                  Token);
}

NTSTATUS
NTAPI
RtlConvertToAutoInheritSecurityObject(
    _In_opt_ PSECURITY_DESCRIPTOR ParentDescriptor,
    _In_ PSECURITY_DESCRIPTOR CreatorDescriptor,
    _Outptr_ PSECURITY_DESCRIPTOR *NewDescriptor,
    _In_opt_ LPGUID ObjectType,
    _In_ BOOLEAN IsDirectoryObject,
    _In_ PGENERIC_MAPPING GenericMapping)
{
    return RtlpConvertToAutoInheritSecurityObject(ParentDescriptor, CreatorDescriptor, NewDescriptor, ObjectType,
                                                  IsDirectoryObject, GenericMapping);
}

NTSTATUS
NTAPI
RtlDeleteSecurityObject(
    _In_ PSECURITY_DESCRIPTOR *ObjectDescriptor)
{
    RtlpFreeMemory(*ObjectDescriptor, TAG_SECURITY);
    return STATUS_SUCCESS;
}

static
SECURITY_INFORMATION
RtlpSaclPartOfAce(
    _In_ UCHAR AceType)
{
    switch (AceType)
    {
        case SYSTEM_MANDATORY_LABEL_ACE_TYPE: return LABEL_SECURITY_INFORMATION;
        case SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE: return ATTRIBUTE_SECURITY_INFORMATION;
        case SYSTEM_SCOPED_POLICY_ID_ACE_TYPE: return SCOPE_SECURITY_INFORMATION;
        case SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE: return PROCESS_TRUST_LABEL_SECURITY_INFORMATION;
        case SYSTEM_ACCESS_FILTER_ACE_TYPE: return ACCESS_FILTER_SECURITY_INFORMATION;
        default: return SACL_SECURITY_INFORMATION;
    }
}

/* Measures the list when there is no target */
static
ULONG
RtlpSelectSacl(
    _In_ PACL Source,
    _In_ SECURITY_INFORMATION Parts,
    _Out_opt_ PACL Target)
{
    ULONG Index, Size = sizeof(ACL);
    PACE_HEADER Ace;

    if (Target != NULL)
    {
        *Target = *Source;
        Target->AceCount = 0;
    }
    for (Index = 0; NT_SUCCESS(RtlGetAce(Source, Index, (PVOID *)&Ace)); Index++)
    {
        if (!(RtlpSaclPartOfAce(Ace->AceType) & Parts))
            continue;
        if (Target != NULL)
        {
            RtlCopyMemory((PUCHAR)Target + Size, Ace, Ace->AceSize);
            Target->AceCount++;
        }
        Size += Ace->AceSize;
    }
    if (Target != NULL)
        Target->AclSize = (USHORT)Size;
    ASSERT(Size <= MAXUSHORT);
    return Size;
}

NTSTATUS
NTAPI
RtlQuerySecurityObject(
    _In_ PSECURITY_DESCRIPTOR ObjectDescriptor,
    _In_ SECURITY_INFORMATION SecurityInformation,
    _Out_writes_bytes_opt_(DescriptorLength) PSECURITY_DESCRIPTOR ResultantDescriptor,
    _In_ ULONG DescriptorLength,
    _Out_ PULONG ReturnLength)
{
    PISECURITY_DESCRIPTOR_RELATIVE Relative = ObjectDescriptor, Target = ResultantDescriptor;
    PISECURITY_DESCRIPTOR Absolute = ObjectDescriptor;
    SECURITY_DESCRIPTOR_CONTROL Source = Absolute->Control, Control = SE_SELF_RELATIVE;
    ULONG Size = sizeof(*Target), OwnerSize = 0, GroupSize = 0, SaclSize = 0, DaclSize = 0;
    PSID Owner, Group;
    PACL Sacl, Dacl;

    if (Source & SE_SELF_RELATIVE)
    {
        Owner = Relative->Owner ? RVA(Relative, Relative->Owner) : NULL;
        Group = Relative->Group ? RVA(Relative, Relative->Group) : NULL;
        Sacl = Relative->Sacl ? RVA(Relative, Relative->Sacl) : NULL;
        Dacl = Relative->Dacl ? RVA(Relative, Relative->Dacl) : NULL;
    }
    else
    {
        Owner = Absolute->Owner;
        Group = Absolute->Group;
        Sacl = Absolute->Sacl;
        Dacl = Absolute->Dacl;
    }

    if (SecurityInformation & OWNER_SECURITY_INFORMATION)
    {
        Control |= Source & SE_OWNER_DEFAULTED;
        if (Owner != NULL)
            OwnerSize = RtlLengthSid(Owner);
    }
    if (SecurityInformation & GROUP_SECURITY_INFORMATION)
    {
        Control |= Source & SE_GROUP_DEFAULTED;
        if (Group != NULL)
            GroupSize = RtlLengthSid(Group);
    }
    if (SecurityInformation & DACL_SECURITY_INFORMATION)
    {
        Control |= Source & (SE_DACL_PRESENT | SE_DACL_DEFAULTED | SE_DACL_PROTECTED | SE_DACL_AUTO_INHERITED);
        if ((Source & SE_DACL_PRESENT) && Dacl != NULL)
            DaclSize = (ULONG)ROUND_UP(Dacl->AclSize, sizeof(ULONG));
    }
    if (SecurityInformation & RTLP_SACL_PARTS)
    {
        Control |= Source & (SE_SACL_PRESENT | SE_SACL_DEFAULTED | SE_SACL_PROTECTED | SE_SACL_AUTO_INHERITED);
        if ((Source & SE_SACL_PRESENT) && Sacl != NULL)
            SaclSize = RtlpSelectSacl(Sacl, SecurityInformation, NULL);
    }

    Size += OwnerSize + GroupSize + SaclSize + DaclSize;
    *ReturnLength = Size;
    if (Size > DescriptorLength)
        return STATUS_BUFFER_TOO_SMALL;

    RtlZeroMemory(Target, Size);
    Target->Revision = SECURITY_DESCRIPTOR_REVISION;
    Target->Control = Control;
    Size = sizeof(*Target);
    if (SaclSize != 0)
    {
        Target->Sacl = Size;
        RtlpSelectSacl(Sacl, SecurityInformation, RVA(Target, Size));
        Size += SaclSize;
    }
    if (DaclSize != 0)
    {
        Target->Dacl = Size;
        RtlCopyMemory(RVA(Target, Size), Dacl, Dacl->AclSize);
        Size += DaclSize;
    }
    if (OwnerSize != 0)
    {
        Target->Owner = Size;
        RtlCopyMemory(RVA(Target, Size), Owner, OwnerSize);
        Size += OwnerSize;
    }
    if (GroupSize != 0)
    {
        Target->Group = Size;
        RtlCopyMemory(RVA(Target, Size), Group, GroupSize);
        Size += GroupSize;
    }
    ASSERT(Size == *ReturnLength);
    return STATUS_SUCCESS;
}

/* The entries have the size of the whole structure plus the SID, four bytes more than they need */
static
ULONG
RtlpAceDataSize(
    _In_ const RTL_ACE_DATA *Data)
{
    return sizeof(ACCESS_ALLOWED_ACE) + RtlLengthSid(*Data->Sid);
}

static
VOID
RtlpAppendAceData(
    _Inout_ PACL Acl,
    _In_ const RTL_ACE_DATA *Data)
{
    PACCESS_ALLOWED_ACE Ace = (PACCESS_ALLOWED_ACE)((PUCHAR)Acl + Acl->AclSize);

    Ace->Header.AceType = Data->AceType;
    Ace->Header.AceFlags = Data->InheritFlags | Data->AceFlags;
    Ace->Header.AceSize = (USHORT)RtlpAceDataSize(Data);
    Ace->Mask = Data->Mask;
    RtlZeroMemory((PUCHAR)Ace + Ace->Header.AceSize - sizeof(ULONG), sizeof(ULONG));
    RtlCopyMemory(&Ace->SidStart, *Data->Sid, RtlLengthSid(*Data->Sid));
    Acl->AclSize += Ace->Header.AceSize;
    Acl->AceCount++;
}

static
VOID
RtlpStartAceDataList(
    _Out_ PACL Acl)
{
    RtlZeroMemory(Acl, sizeof(*Acl));
    Acl->AclRevision = ACL_REVISION;
    Acl->AclSize = sizeof(*Acl);
}

/* The lists follow the descriptor in one block, the SIDs stay where the caller has them */
NTSTATUS
NTAPI
RtlCreateAndSetSD(
    _In_reads_(AceCount) PRTL_ACE_DATA AceData,
    _In_ ULONG AceCount,
    _In_opt_ PSID OwnerSid,
    _In_opt_ PSID GroupSid,
    _Outptr_ PSECURITY_DESCRIPTOR *NewDescriptor)
{
    ULONG Index, DaclSize = 0, SaclSize = 0;
    PISECURITY_DESCRIPTOR Descriptor;

    for (Index = 0; Index < AceCount; Index++)
    {
        switch (AceData[Index].AceType)
        {
            case ACCESS_ALLOWED_ACE_TYPE:
            case ACCESS_DENIED_ACE_TYPE:
                DaclSize += RtlpAceDataSize(&AceData[Index]) + (DaclSize ? 0 : sizeof(ACL));
                break;
            case SYSTEM_AUDIT_ACE_TYPE:
                SaclSize += RtlpAceDataSize(&AceData[Index]) + (SaclSize ? 0 : sizeof(ACL));
                break;
            default:
                return STATUS_INVALID_PARAMETER;
        }
        if (DaclSize > MAXUSHORT || SaclSize > MAXUSHORT)
            return STATUS_INVALID_PARAMETER;
    }

    Descriptor = RtlpAllocateMemory(sizeof(*Descriptor) + DaclSize + SaclSize, TAG_SECURITY);
    if (Descriptor == NULL)
        return STATUS_NO_MEMORY;

    RtlCreateSecurityDescriptor(Descriptor, SECURITY_DESCRIPTOR_REVISION);
    Descriptor->Control = SE_DACL_PRESENT | (SaclSize ? SE_SACL_PRESENT : 0);
    Descriptor->Owner = OwnerSid;
    Descriptor->Group = GroupSid;
    if (DaclSize != 0)
    {
        Descriptor->Dacl = (PACL)(Descriptor + 1);
        RtlpStartAceDataList(Descriptor->Dacl);
    }
    if (SaclSize != 0)
    {
        Descriptor->Sacl = (PACL)((PUCHAR)(Descriptor + 1) + DaclSize);
        RtlpStartAceDataList(Descriptor->Sacl);
    }

    for (Index = 0; Index < AceCount; Index++)
        RtlpAppendAceData(AceData[Index].AceType == SYSTEM_AUDIT_ACE_TYPE ? Descriptor->Sacl : Descriptor->Dacl, &AceData[Index]);
    ASSERT(Descriptor->Dacl == NULL || Descriptor->Dacl->AclSize == DaclSize);
    ASSERT(Descriptor->Sacl == NULL || Descriptor->Sacl->AclSize == SaclSize);

    *NewDescriptor = Descriptor;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlCreateUserSecurityObject(
    _In_reads_(AceCount) PRTL_ACE_DATA AceData,
    _In_ ULONG AceCount,
    _In_opt_ PSID OwnerSid,
    _In_opt_ PSID GroupSid,
    _In_ BOOLEAN IsDirectoryObject,
    _In_ PGENERIC_MAPPING GenericMapping,
    _Outptr_ PSECURITY_DESCRIPTOR *NewDescriptor)
{
    PSECURITY_DESCRIPTOR Creator;
    HANDLE Token = NULL;
    NTSTATUS Status = RtlCreateAndSetSD(AceData, AceCount, OwnerSid, GroupSid, &Creator);

    if (NT_SUCCESS(Status))
    {
        Status = ZwOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &Token);
        if (NT_SUCCESS(Status))
        {
            Status = RtlNewSecurityObject(NULL, Creator, NewDescriptor, IsDirectoryObject, Token, GenericMapping);
            ZwClose(Token);
        }
        RtlpFreeMemory(Creator, TAG_SECURITY);
    }
    return Status;
}

NTSTATUS
NTAPI
RtlNewInstanceSecurityObject(
    _In_ BOOLEAN ParentDescriptorChanged,
    _In_ BOOLEAN CreatorDescriptorChanged,
    _In_ PLUID OldClientTokenModifiedId,
    _Out_ PLUID NewClientTokenModifiedId,
    _In_opt_ PSECURITY_DESCRIPTOR ParentDescriptor,
    _In_opt_ PSECURITY_DESCRIPTOR CreatorDescriptor,
    _Outptr_result_maybenull_ PSECURITY_DESCRIPTOR *NewDescriptor,
    _In_ BOOLEAN IsDirectoryObject,
    _In_ HANDLE Token,
    _In_ PGENERIC_MAPPING GenericMapping)
{
    BOOLEAN Changed = ParentDescriptorChanged || CreatorDescriptorChanged;
    TOKEN_STATISTICS Statistics;
    ULONG Length;
    NTSTATUS Status = ZwQueryInformationToken(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Length);

    if (!NT_SUCCESS(Status))
        return Status;

    /* The caller may pass one variable for both identifiers */
    *NewClientTokenModifiedId = Statistics.ModifiedId;
    if (Changed || !RtlEqualLuid(OldClientTokenModifiedId, &Statistics.ModifiedId))
        return RtlNewSecurityObject(ParentDescriptor, CreatorDescriptor, NewDescriptor, IsDirectoryObject, Token, GenericMapping);
    *NewDescriptor = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlNewSecurityGrantedAccess(
    _In_ ACCESS_MASK DesiredAccess,
    _Out_writes_bytes_opt_(*Length) PPRIVILEGE_SET Privileges,
    _Inout_ PULONG Length,
    _In_opt_ HANDLE Token,
    _In_ PGENERIC_MAPPING GenericMapping,
    _Out_ PACCESS_MASK RemainingDesiredAccess)
{
    PRIVILEGE_SET Set = { 0 };
    BOOLEAN Granted = FALSE;
    NTSTATUS Status;

    RtlMapGenericMask(&DesiredAccess, GenericMapping);
    *RemainingDesiredAccess = DesiredAccess;

    if (DesiredAccess & ACCESS_SYSTEM_SECURITY)
    {
        Set.PrivilegeCount = 1;
        Set.Privilege[0].Luid = RtlConvertUlongToLuid(SE_SECURITY_PRIVILEGE);
        if (Token != NULL)
        {
            Status = ZwPrivilegeCheck(Token, &Set, &Granted);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        if (!Granted)
            return STATUS_PRIVILEGE_NOT_HELD;
        *RemainingDesiredAccess &= ~ACCESS_SYSTEM_SECURITY;
    }

    if (*Length < sizeof(Set))
    {
        *Length = sizeof(Set);
        return STATUS_BUFFER_TOO_SMALL;
    }
    RtlCopyMemory(Privileges, &Set, Set.PrivilegeCount ? sizeof(Set) : FIELD_OFFSET(PRIVILEGE_SET, Privilege));
    return STATUS_SUCCESS;
}

/* The default for named pipes: full access for the system, administrators and the owner, read for everyone else */
NTSTATUS
NTAPI
RtlDefaultNpAcl(
    _Outptr_ PACL *Acl)
{
    ULONGLONG OwnerBuffer[(sizeof(TOKEN_OWNER) + SECURITY_MAX_SID_SIZE + sizeof(ULONGLONG) - 1) / sizeof(ULONGLONG)];
    SID_IDENTIFIER_AUTHORITY NtAuthority = { SECURITY_NT_AUTHORITY }, WorldAuthority = { SECURITY_WORLD_SID_AUTHORITY };
    ULONG Buffers[4][SECURITY_MAX_SID_SIZE / sizeof(ULONG)];
    PSID Sids[] = { Buffers[0], Buffers[1], NULL, Buffers[2], Buffers[3] };
    ULONG Index, Size = sizeof(ACL), Length;
    HANDLE Token;
    PACL Result;
    NTSTATUS Status;

    Status = ZwOpenThreadToken(NtCurrentThread(), TOKEN_QUERY, TRUE, &Token);
    if (Status == STATUS_NO_TOKEN)
        Status = ZwOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &Token);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwQueryInformationToken(Token, TokenOwner, OwnerBuffer, sizeof(OwnerBuffer), &Length);
    ZwClose(Token);
    if (!NT_SUCCESS(Status))
        return Status;
    Sids[2] = ((PTOKEN_OWNER)OwnerBuffer)->Owner;

    RtlInitializeSid(Sids[0], &NtAuthority, 1);
    *RtlSubAuthoritySid(Sids[0], 0) = SECURITY_LOCAL_SYSTEM_RID;
    RtlInitializeSid(Sids[1], &NtAuthority, 2);
    *RtlSubAuthoritySid(Sids[1], 0) = SECURITY_BUILTIN_DOMAIN_RID;
    *RtlSubAuthoritySid(Sids[1], 1) = DOMAIN_ALIAS_RID_ADMINS;
    RtlInitializeSid(Sids[3], &WorldAuthority, 1);
    *RtlSubAuthoritySid(Sids[3], 0) = SECURITY_WORLD_RID;
    RtlInitializeSid(Sids[4], &NtAuthority, 1);
    *RtlSubAuthoritySid(Sids[4], 0) = SECURITY_ANONYMOUS_LOGON_RID;

    for (Index = 0; Index < RTL_NUMBER_OF(Sids); Index++)
        Size += FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + RtlLengthSid(Sids[Index]);
    Result = RtlpAllocateMemory(Size, TAG_SECURITY);
    if (Result == NULL)
        return STATUS_NO_MEMORY;

    Status = RtlCreateAcl(Result, Size, ACL_REVISION);
    for (Index = 0; NT_SUCCESS(Status) && Index < RTL_NUMBER_OF(Sids); Index++)
        Status = RtlAddAccessAllowedAce(Result, ACL_REVISION, Index < 3 ? GENERIC_ALL : GENERIC_READ, Sids[Index]);
    if (!NT_SUCCESS(Status))
    {
        RtlpFreeMemory(Result, TAG_SECURITY);
        return Status;
    }
    *Acl = Result;
    return STATUS_SUCCESS;
}
