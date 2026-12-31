/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * PURPOSE:         Security manager
 * FILE:            lib/rtl/acl.c
 * PROGRAMER:       David Welch <welch@cwcom.net>
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <rtl.h>
#define NDEBUG
#include <debug.h>

#define RTLP_MAX_ACL_SIZE (MAXUSHORT & ~(sizeof(ULONG) - 1))
#define RTLP_ALLOWED_ACE_FLAGS (VALID_INHERIT_FLAGS | 0x20)
#define RTLP_AUDIT_ACE_FLAGS (VALID_INHERIT_FLAGS | SUCCESSFUL_ACCESS_ACE_FLAG | FAILED_ACCESS_ACE_FLAG)
#define RTLP_COMPOUND_IMPERSONATION 1
#define RTLP_ATTRIBUTE_FQBN 4
#define RTLP_ATTRIBUTE_VALID_FLAGS 0xFFFF003F

typedef struct _RTLP_COMPOUND_ACE
{
    ACE_HEADER Header;
    ACCESS_MASK Mask;
    USHORT CompoundAceType;
    USHORT Reserved;
    ULONG SidStart;
} RTLP_COMPOUND_ACE;

typedef struct _RTLP_ACE_ATTRIBUTE
{
    ULONG Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG ValueCount;
    ULONG Values[1];
} RTLP_ACE_ATTRIBUTE;

typedef struct _RTLP_ACE_CONDITION
{
    ULONG Signature;
    ULONG Code;
} RTLP_ACE_CONDITION;

C_ASSERT(sizeof(ACL) == 8);
C_ASSERT(FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) == 8);
C_ASSERT(FIELD_OFFSET(ACCESS_ALLOWED_OBJECT_ACE, ObjectType) == 12);
C_ASSERT(FIELD_OFFSET(RTLP_COMPOUND_ACE, SidStart) == 12);
C_ASSERT(FIELD_OFFSET(RTLP_ACE_ATTRIBUTE, Values) == 16);

FORCEINLINE
PUCHAR
RtlpAclEnd(
    _In_ PACL Acl)
{
    return (PUCHAR)Acl + Acl->AclSize;
}

FORCEINLINE
BOOLEAN
RtlpKnownAclRevision(
    _In_ ULONG Revision)
{
    return Revision >= MIN_ACL_REVISION && Revision <= MAX_ACL_REVISION;
}

static
BOOLEAN
RtlpSidFits(
    _In_ PVOID Sid,
    _In_ PUCHAR End,
    _In_ ULONG MinimumSize)
{
    PUCHAR Start = Sid;

    return End >= Start &&
           (SIZE_T)(End - Start) >= MinimumSize &&
           RtlValidSid(Sid) &&
           (SIZE_T)(End - Start) >= RtlLengthSid(Sid);
}

static
BOOLEAN
RtlpStringEndsInside(
    _In_ const UCHAR *Base,
    _In_ ULONG Size,
    _In_ ULONG Offset)
{
    for (; Offset <= Size - sizeof(WCHAR); Offset += sizeof(WCHAR))
    {
        if (*(const WCHAR UNALIGNED *)(Base + Offset) == UNICODE_NULL)
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
RtlpValidAttributeValue(
    _In_ const UCHAR *Base,
    _In_ ULONG Size,
    _In_ USHORT Type,
    _In_ ULONG Offset)
{
    ULONG Left, Length;

    if (Offset >= Size)
        return FALSE;
    Left = Size - Offset;

    switch (Type)
    {
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_INT64:
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64:
            return Left >= sizeof(ULONGLONG);

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_BOOLEAN:
            return Left >= sizeof(ULONGLONG) && *(const ULONGLONG UNALIGNED *)(Base + Offset) <= 1;

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING:
            return RtlpStringEndsInside(Base, Size, Offset);

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_SID:
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_OCTET_STRING:
            if (Left < sizeof(ULONG))
                return FALSE;
            Length = *(const ULONG UNALIGNED *)(Base + Offset);
            if (Length == 0 && Type == CLAIM_SECURITY_ATTRIBUTE_TYPE_SID)
                return FALSE;
            return Length <= Left - sizeof(ULONG);

        default:
            return FALSE;
    }
}

static
BOOLEAN
RtlpValidAceAttribute(
    _In_ const RTLP_ACE_ATTRIBUTE UNALIGNED *Attribute,
    _In_ ULONG Size)
{
    const UCHAR *Base = (const UCHAR *)Attribute;
    ULONG Index, Count;

    if (Size < sizeof(*Attribute) || Attribute->Reserved != 0 || (Attribute->Flags & ~RTLP_ATTRIBUTE_VALID_FLAGS) != 0)
        return FALSE;

    Count = Attribute->ValueCount;
    if (Count == 0 || Count > (Size - FIELD_OFFSET(RTLP_ACE_ATTRIBUTE, Values)) / sizeof(ULONG))
        return FALSE;

    if (Attribute->Name > Size - 2 * sizeof(WCHAR) || !RtlpStringEndsInside(Base, Size, Attribute->Name))
        return FALSE;

    for (Index = 0; Index < Count; Index++)
    {
        if (!RtlpValidAttributeValue(Base, Size, Attribute->ValueType, Attribute->Values[Index]))
            return FALSE;
    }
    return TRUE;
}

static
BOOLEAN
RtlpValidAce(
    _In_ PACL Acl,
    _In_ PACE_HEADER Ace)
{
    PUCHAR End = (PUCHAR)Ace + Ace->AceSize, Data;
    PSID Sid = &((PACCESS_ALLOWED_ACE)Ace)->SidStart;
    RTLP_COMPOUND_ACE *Compound;
    ULONG ObjectFlags;

    if (Ace->AceType > SYSTEM_ACCESS_FILTER_ACE_TYPE)
        return TRUE;
    if (Ace->AceSize % sizeof(ULONG) != 0 || Ace->AceSize < sizeof(ACCESS_ALLOWED_ACE))
        return FALSE;

    switch (Ace->AceType)
    {
        case ACCESS_ALLOWED_COMPOUND_ACE_TYPE:
            Compound = (RTLP_COMPOUND_ACE *)Ace;
            if (Acl->AclRevision < ACL_REVISION3 || Compound->CompoundAceType != RTLP_COMPOUND_IMPERSONATION ||
                !RtlpSidFits(&Compound->SidStart, End, FIELD_OFFSET(SID, SubAuthority)))
            {
                return FALSE;
            }
            return RtlpSidFits((PUCHAR)&Compound->SidStart + RtlLengthSid(&Compound->SidStart), End, sizeof(SID));

        case ACCESS_ALLOWED_OBJECT_ACE_TYPE:
        case ACCESS_DENIED_OBJECT_ACE_TYPE:
        case SYSTEM_AUDIT_OBJECT_ACE_TYPE:
        case SYSTEM_ALARM_OBJECT_ACE_TYPE:
        case ACCESS_ALLOWED_CALLBACK_OBJECT_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE:
        case SYSTEM_AUDIT_CALLBACK_OBJECT_ACE_TYPE:
        case SYSTEM_ALARM_CALLBACK_OBJECT_ACE_TYPE:
            if (Acl->AclRevision < ACL_REVISION4)
                return FALSE;
            ObjectFlags = ((PACCESS_ALLOWED_OBJECT_ACE)Ace)->Flags;
            Data = (PUCHAR)&((PACCESS_ALLOWED_OBJECT_ACE)Ace)->ObjectType;
            if (ObjectFlags & ACE_OBJECT_TYPE_PRESENT)
                Data += sizeof(GUID);
            if (ObjectFlags & ACE_INHERITED_OBJECT_TYPE_PRESENT)
                Data += sizeof(GUID);
            return RtlpSidFits(Data, End, sizeof(SID));

        case SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE:
            if (!RtlpSidFits(Sid, End, FIELD_OFFSET(SID, SubAuthority)))
                return FALSE;
            Data = (PUCHAR)Sid + RtlLengthSid(Sid);
            return RtlpValidAceAttribute((const RTLP_ACE_ATTRIBUTE UNALIGNED *)Data, (ULONG)(End - Data));

        case SYSTEM_ACCESS_FILTER_ACE_TYPE:
            if (!RtlpSidFits(Sid, End, FIELD_OFFSET(SID, SubAuthority)))
                return FALSE;
            Data = (PUCHAR)Sid + RtlLengthSid(Sid);
            return (SIZE_T)(End - Data) >= sizeof(RTLP_ACE_CONDITION) &&
                   ((RTLP_ACE_CONDITION UNALIGNED *)Data)->Signature == 'xtra';

        default:
            return RtlpSidFits(Sid, End, FIELD_OFFSET(SID, SubAuthority));
    }
}

BOOLEAN
NTAPI
RtlValidAcl(
    _In_ PACL Acl)
{
    PACE_HEADER Ace;
    PUCHAR End;
    ULONG Index;

    _SEH2_TRY
    {
        if (!RtlpKnownAclRevision(Acl->AclRevision) || Acl->AclSize < sizeof(ACL) || ((ULONG_PTR)Acl & 1) != 0)
            _SEH2_YIELD(return FALSE);

        End = RtlpAclEnd(Acl);
        Ace = (PACE_HEADER)(Acl + 1);
        for (Index = 0; Index < Acl->AceCount; Index++)
        {
            if ((SIZE_T)(End - (PUCHAR)Ace) < sizeof(*Ace) ||
                Ace->AceSize < sizeof(*Ace) ||
                Ace->AceSize > End - (PUCHAR)Ace ||
                !RtlpValidAce(Acl, Ace))
            {
                _SEH2_YIELD(return FALSE);
            }
            Ace = (PACE_HEADER)((PUCHAR)Ace + Ace->AceSize);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    return TRUE;
}

BOOLEAN
NTAPI
RtlFirstFreeAce(
    _In_ PACL Acl,
    _Out_ PACE *Ace)
{
    PUCHAR Current = (PUCHAR)(Acl + 1), End = RtlpAclEnd(Acl);
    ULONG Index;

    *Ace = NULL;
    for (Index = 0; Index < Acl->AceCount; Index++)
    {
        if (Current >= End)
            return FALSE;
        Current += ((PACE_HEADER)Current)->AceSize;
    }

    if (Current <= End)
        *Ace = (PACE)Current;
    return TRUE;
}

/* The entry that ends the walk is handed back even when it starts behind the end of the list */
NTSTATUS
NTAPI
RtlGetAce(
    _In_ PACL Acl,
    _In_ ULONG AceIndex,
    _Out_ PVOID *Ace)
{
    PUCHAR Current = (PUCHAR)(Acl + 1), End = RtlpAclEnd(Acl);

    if (!RtlpKnownAclRevision(Acl->AclRevision) || AceIndex >= Acl->AceCount)
        return STATUS_INVALID_PARAMETER;

    while (AceIndex != 0 && Current < End)
    {
        Current += ((PACE_HEADER)Current)->AceSize;
        AceIndex--;
    }
    *Ace = Current;
    return Current < End ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS
NTAPI
RtlCreateAcl(
    _Out_writes_bytes_(AclSize) PACL Acl,
    _In_ ULONG AclSize,
    _In_ ULONG AclRevision)
{
    PAGED_CODE_RTL();

    if (AclSize < sizeof(ACL))
        return STATUS_BUFFER_TOO_SMALL;
    if (!RtlpKnownAclRevision(AclRevision) || AclSize > RTLP_MAX_ACL_SIZE)
        return STATUS_INVALID_PARAMETER;

    Acl->AclRevision = (UCHAR)AclRevision;
    Acl->Sbz1 = 0;
    Acl->AclSize = (USHORT)ROUND_DOWN(AclSize, sizeof(ULONG));
    Acl->AceCount = 0;
    Acl->Sbz2 = 0;
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpAddAce(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ UCHAR Type,
    _In_ ULONG Flags,
    _In_ ULONG ValidFlags,
    _In_ ACCESS_MASK AccessMask,
    _In_opt_ const GUID *ObjectType,
    _In_opt_ const GUID *InheritedObjectType,
    _In_ PSID Sid)
{
    BOOLEAN Object = ObjectType != NULL || InheritedObjectType != NULL;
    PACCESS_ALLOWED_OBJECT_ACE ObjectAce;
    ULONG Size, SidSize;
    PACE_HEADER Ace;
    PUCHAR Data;

    PAGED_CODE_RTL();
    if (!RtlValidSid(Sid))
        return STATUS_INVALID_SID;
    if (Acl->AclRevision > MAX_ACL_REVISION || Revision > MAX_ACL_REVISION || (Object && Revision < ACL_REVISION4))
        return STATUS_REVISION_MISMATCH;
    if (Flags & ~ValidFlags)
        return STATUS_INVALID_PARAMETER;
    if (!RtlValidAcl(Acl) || !RtlFirstFreeAce(Acl, (PACE *)&Ace))
        return STATUS_INVALID_ACL;

    SidSize = RtlLengthSid(Sid);
    Size = SidSize;
    Size += Object ? FIELD_OFFSET(ACCESS_ALLOWED_OBJECT_ACE, ObjectType) : FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart);
    Size += ObjectType ? sizeof(GUID) : 0;
    Size += InheritedObjectType ? sizeof(GUID) : 0;
    ASSERT(Size % sizeof(ULONG) == 0);
    if (Ace == NULL || Size > (SIZE_T)(RtlpAclEnd(Acl) - (PUCHAR)Ace))
        return STATUS_ALLOTTED_SPACE_EXCEEDED;

    Ace->AceType = Type;
    Ace->AceFlags = (UCHAR)Flags;
    Ace->AceSize = (USHORT)Size;
    ((PACCESS_ALLOWED_ACE)Ace)->Mask = AccessMask;
    Data = (PUCHAR)&((PACCESS_ALLOWED_ACE)Ace)->SidStart;
    if (Object)
    {
        ObjectAce = (PACCESS_ALLOWED_OBJECT_ACE)Ace;
        ObjectAce->Flags = (ObjectType ? ACE_OBJECT_TYPE_PRESENT : 0) |
                           (InheritedObjectType ? ACE_INHERITED_OBJECT_TYPE_PRESENT : 0);
        Data = (PUCHAR)&ObjectAce->ObjectType;
        if (ObjectType)
        {
            RtlCopyMemory(Data, ObjectType, sizeof(GUID));
            Data += sizeof(GUID);
        }
        if (InheritedObjectType)
        {
            RtlCopyMemory(Data, InheritedObjectType, sizeof(GUID));
            Data += sizeof(GUID);
        }
    }
    RtlCopyMemory(Data, Sid, SidSize);
    ASSERT(Data + SidSize == (PUCHAR)Ace + Size);

    Acl->AceCount++;
    Acl->AclRevision = (UCHAR)max(Acl->AclRevision, Revision);
    ASSERT(RtlpKnownAclRevision(Acl->AclRevision));
    return STATUS_SUCCESS;
}

static
ULONG
RtlpAuditFlags(
    _In_ BOOLEAN Success,
    _In_ BOOLEAN Failure)
{
    return (Success ? SUCCESSFUL_ACCESS_ACE_FLAG : 0) | (Failure ? FAILED_ACCESS_ACE_FLAG : 0);
}

NTSTATUS
NTAPI
RtlAddAccessAllowedAce(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ACCESS_MASK AccessMask,
    _In_ PSID Sid)
{
    return RtlpAddAce(Acl, Revision, ACCESS_ALLOWED_ACE_TYPE, 0, 0, AccessMask, NULL, NULL, Sid);
}

NTSTATUS
NTAPI
RtlAddAccessAllowedAceEx(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ULONG Flags,
    _In_ ACCESS_MASK AccessMask,
    _In_ PSID Sid)
{
    return RtlpAddAce(Acl, Revision, ACCESS_ALLOWED_ACE_TYPE, Flags, RTLP_ALLOWED_ACE_FLAGS, AccessMask, NULL, NULL, Sid);
}

NTSTATUS
NTAPI
RtlAddAccessAllowedObjectAce(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ULONG Flags,
    _In_ ACCESS_MASK AccessMask,
    _In_opt_ GUID *ObjectTypeGuid,
    _In_opt_ GUID *InheritedObjectTypeGuid,
    _In_ PSID Sid)
{
    if (ObjectTypeGuid == NULL && InheritedObjectTypeGuid == NULL)
        return RtlAddAccessAllowedAceEx(Acl, Revision, Flags, AccessMask, Sid);

    return RtlpAddAce(Acl, Revision, ACCESS_ALLOWED_OBJECT_ACE_TYPE, Flags, VALID_INHERIT_FLAGS, AccessMask,
                      ObjectTypeGuid, InheritedObjectTypeGuid, Sid);
}

NTSTATUS
NTAPI
RtlAddAccessDeniedAce(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ACCESS_MASK AccessMask,
    _In_ PSID Sid)
{
    return RtlpAddAce(Acl, Revision, ACCESS_DENIED_ACE_TYPE, 0, 0, AccessMask, NULL, NULL, Sid);
}

NTSTATUS
NTAPI
RtlAddAccessDeniedAceEx(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ULONG Flags,
    _In_ ACCESS_MASK AccessMask,
    _In_ PSID Sid)
{
    return RtlpAddAce(Acl, Revision, ACCESS_DENIED_ACE_TYPE, Flags, VALID_INHERIT_FLAGS, AccessMask, NULL, NULL, Sid);
}

NTSTATUS
NTAPI
RtlAddAccessDeniedObjectAce(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ULONG Flags,
    _In_ ACCESS_MASK AccessMask,
    _In_opt_ GUID *ObjectTypeGuid,
    _In_opt_ GUID *InheritedObjectTypeGuid,
    _In_ PSID Sid)
{
    return RtlpAddAce(Acl, Revision,
                      ObjectTypeGuid || InheritedObjectTypeGuid ? ACCESS_DENIED_OBJECT_ACE_TYPE : ACCESS_DENIED_ACE_TYPE,
                      Flags, VALID_INHERIT_FLAGS, AccessMask, ObjectTypeGuid, InheritedObjectTypeGuid, Sid);
}

NTSTATUS
NTAPI
RtlAddAuditAccessAce(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ACCESS_MASK AccessMask,
    _In_ PSID Sid,
    _In_ BOOLEAN Success,
    _In_ BOOLEAN Failure)
{
    return RtlAddAuditAccessAceEx(Acl, Revision, 0, AccessMask, Sid, Success, Failure);
}

NTSTATUS
NTAPI
RtlAddAuditAccessAceEx(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ULONG Flags,
    _In_ ACCESS_MASK AccessMask,
    _In_ PSID Sid,
    _In_ BOOLEAN Success,
    _In_ BOOLEAN Failure)
{
    return RtlpAddAce(Acl, Revision, SYSTEM_AUDIT_ACE_TYPE, Flags | RtlpAuditFlags(Success, Failure), RTLP_AUDIT_ACE_FLAGS,
                      AccessMask, NULL, NULL, Sid);
}

NTSTATUS
NTAPI
RtlAddAuditAccessObjectAce(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ULONG Flags,
    _In_ ACCESS_MASK AccessMask,
    _In_opt_ GUID *ObjectTypeGuid,
    _In_opt_ GUID *InheritedObjectTypeGuid,
    _In_ PSID Sid,
    _In_ BOOLEAN Success,
    _In_ BOOLEAN Failure)
{
    return RtlpAddAce(Acl, Revision,
                      ObjectTypeGuid || InheritedObjectTypeGuid ? SYSTEM_AUDIT_OBJECT_ACE_TYPE : SYSTEM_AUDIT_ACE_TYPE,
                      Flags | RtlpAuditFlags(Success, Failure), RTLP_AUDIT_ACE_FLAGS, AccessMask, ObjectTypeGuid,
                      InheritedObjectTypeGuid, Sid);
}

NTSTATUS
NTAPI
RtlAddMandatoryAce(
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ULONG Flags,
    _In_ PSID LabelSid,
    _In_ UCHAR AceType,
    _In_ ACCESS_MASK AccessMask)
{
    static const SID_IDENTIFIER_AUTHORITY MandatoryAuthority = { SECURITY_MANDATORY_LABEL_AUTHORITY };

    PAGED_CODE_RTL();
    if (Acl == NULL)
        return STATUS_INVALID_ACL;
    if (AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE)
        return STATUS_INVALID_PARAMETER;
    if (!RtlValidSid(LabelSid))
        return STATUS_INVALID_SID;
    if (!RtlEqualMemory(RtlIdentifierAuthoritySid(LabelSid), &MandatoryAuthority, sizeof(MandatoryAuthority)))
        return STATUS_INVALID_PARAMETER;
    if (Acl->AclRevision > MAX_ACL_REVISION || Revision > MAX_ACL_REVISION)
        return STATUS_REVISION_MISMATCH;
    if (AccessMask & ~SYSTEM_MANDATORY_LABEL_VALID_MASK)
        return STATUS_INVALID_PARAMETER;

    return RtlpAddAce(Acl, Revision, AceType, Flags, VALID_INHERIT_FLAGS, AccessMask, NULL, NULL, LabelSid);
}

NTSTATUS
NTAPI
RtlAddProcessTrustLabelAce(
    _Inout_ PACL Acl,
    _In_ ULONG AceRevision,
    _In_ ULONG AceFlags,
    _In_ PSID ProcessTrustLabelSid,
    _In_ UCHAR AceType,
    _In_ ACCESS_MASK AccessMask)
{
    static const SID_IDENTIFIER_AUTHORITY TrustAuthority = { SECURITY_PROCESS_TRUST_AUTHORITY };

    PAGED_CODE_RTL();
    if (Acl == NULL || !RtlValidAcl(Acl))
        return STATUS_INVALID_ACL;
    if (AceType != SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE)
        return STATUS_INVALID_PARAMETER;
    if (!RtlValidSid(ProcessTrustLabelSid))
        return STATUS_INVALID_SID;
    if (*RtlSubAuthorityCountSid(ProcessTrustLabelSid) != 2 ||
        !RtlEqualMemory(RtlIdentifierAuthoritySid(ProcessTrustLabelSid), &TrustAuthority, sizeof(TrustAuthority)))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (AceRevision > MAX_ACL_REVISION)
        return STATUS_REVISION_MISMATCH;
    if ((AceFlags & ~VALID_INHERIT_FLAGS) || (AccessMask & 0xFF000000))
        return STATUS_INVALID_PARAMETER;

    return RtlpAddAce(Acl, AceRevision, AceType, AceFlags, VALID_INHERIT_FLAGS, AccessMask, NULL, NULL, ProcessTrustLabelSid);
}

static
ULONG
RtlpMinimumAceRevision(
    _In_ UCHAR AceType)
{
    if (AceType >= ACCESS_ALLOWED_OBJECT_ACE_TYPE && AceType <= SYSTEM_ALARM_OBJECT_ACE_TYPE)
        return ACL_REVISION4;
    return AceType == ACCESS_ALLOWED_COMPOUND_ACE_TYPE ? ACL_REVISION3 : 0;
}

NTSTATUS
NTAPI
RtlAddAce(
    _Inout_ PACL Acl,
    _In_ ULONG AceRevision,
    _In_ ULONG StartingAceIndex,
    _In_reads_bytes_(AceListLength) PVOID AceList,
    _In_ ULONG AceListLength)
{
    PUCHAR Position, Free;
    PACE_HEADER Ace;
    ULONG Offset, Count = 0;

    PAGED_CODE_RTL();
    if (!RtlValidAcl(Acl) || !RtlFirstFreeAce(Acl, (PACE *)&Free))
        return STATUS_INVALID_PARAMETER;

    for (Offset = 0; Offset < AceListLength; Offset += Ace->AceSize)
    {
        Ace = (PACE_HEADER)((PUCHAR)AceList + Offset);
        if (AceListLength - Offset < sizeof(*Ace) || Ace->AceSize < sizeof(*Ace) || Ace->AceSize > AceListLength - Offset ||
            AceRevision < RtlpMinimumAceRevision(Ace->AceType))
        {
            return STATUS_INVALID_PARAMETER;
        }
        Count++;
    }

    if (Free == NULL || AceListLength > (SIZE_T)(RtlpAclEnd(Acl) - Free))
        return STATUS_BUFFER_TOO_SMALL;

    Position = (PUCHAR)(Acl + 1);
    for (Offset = min(StartingAceIndex, Acl->AceCount); Offset != 0; Offset--)
        Position += ((PACE_HEADER)Position)->AceSize;
    ASSERT(Position <= Free);

    RtlMoveMemory(Position + AceListLength, Position, Free - Position);
    RtlCopyMemory(Position, AceList, AceListLength);
    Acl->AceCount += (USHORT)Count;
    Acl->AclRevision = (UCHAR)max(Acl->AclRevision, AceRevision);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlDeleteAce(
    _Inout_ PACL Acl,
    _In_ ULONG AceIndex)
{
    PUCHAR Free;
    PACE_HEADER Ace;
    ULONG Size;
    SIZE_T Rest;

    PAGED_CODE_RTL();
    if (!RtlValidAcl(Acl) || AceIndex >= Acl->AceCount || !RtlFirstFreeAce(Acl, (PACE *)&Free))
        return STATUS_INVALID_PARAMETER;

    ASSERT(Free != NULL);
    for (Ace = (PACE_HEADER)(Acl + 1); AceIndex != 0; AceIndex--)
        Ace = (PACE_HEADER)((PUCHAR)Ace + Ace->AceSize);

    Size = Ace->AceSize;
    Rest = Free - ((PUCHAR)Ace + Size);
    RtlMoveMemory(Ace, (PUCHAR)Ace + Size, Rest);
    RtlZeroMemory((PUCHAR)Ace + Rest, Size);
    Acl->AceCount--;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlQueryInformationAcl(
    _In_ PACL Acl,
    _Out_writes_bytes_(InformationLength) PVOID Information,
    _In_ ULONG InformationLength,
    _In_ ACL_INFORMATION_CLASS InformationClass)
{
    PACL_SIZE_INFORMATION SizeInformation = Information;
    PUCHAR Free;

    PAGED_CODE_RTL();
    if (!RtlpKnownAclRevision(Acl->AclRevision))
        return STATUS_INVALID_PARAMETER;

    switch (InformationClass)
    {
        case AclRevisionInformation:
            if (InformationLength < sizeof(ACL_REVISION_INFORMATION))
                return STATUS_BUFFER_TOO_SMALL;
            ((PACL_REVISION_INFORMATION)Information)->AclRevision = Acl->AclRevision;
            return STATUS_SUCCESS;

        case AclSizeInformation:
            if (InformationLength < sizeof(ACL_SIZE_INFORMATION))
                return STATUS_BUFFER_TOO_SMALL;
            if (!RtlFirstFreeAce(Acl, (PACE *)&Free))
                return STATUS_INVALID_PARAMETER;
            SizeInformation->AceCount = Acl->AceCount;
            SizeInformation->AclBytesInUse = Free ? (ULONG)(Free - (PUCHAR)Acl) : Acl->AclSize;
            SizeInformation->AclBytesFree = Acl->AclSize - SizeInformation->AclBytesInUse;
            return STATUS_SUCCESS;

        default:
            return STATUS_INVALID_INFO_CLASS;
    }
}

NTSTATUS
NTAPI
RtlSetInformationAcl(
    _Inout_ PACL Acl,
    _In_reads_bytes_(InformationLength) PVOID Information,
    _In_ ULONG InformationLength,
    _In_ ACL_INFORMATION_CLASS InformationClass)
{
    ULONG Revision;

    PAGED_CODE_RTL();
    if (!RtlpKnownAclRevision(Acl->AclRevision))
        return STATUS_INVALID_PARAMETER;
    if (InformationClass != AclRevisionInformation)
        return STATUS_INVALID_INFO_CLASS;
    if (InformationLength < sizeof(ACL_REVISION_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    Revision = ((PACL_REVISION_INFORMATION)Information)->AclRevision;
    if (Revision < Acl->AclRevision)
        return STATUS_INVALID_PARAMETER;
    Acl->AclRevision = (UCHAR)Revision;
    return STATUS_SUCCESS;
}
