/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Security descriptors written as a string
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

#define SEP_SDDL_REVISION 1

/* ERROR_INVALID_PARAMETER and ERROR_UNKNOWN_REVISION, which winerror.h
 * spells out for a caller in user mode but no kernel header carries */
#define SEP_SDDL_WIN32_INVALID_PARAMETER 87
#define SEP_SDDL_WIN32_UNKNOWN_REVISION  1305

/* One entry a string named, before anything is laid out for it */
typedef struct _SEP_SDDL_ACE
{
    UCHAR Type;
    UCHAR Flags;
    ACCESS_MASK Mask;
    ULONG ObjectFlags;
    GUID ObjectType;
    GUID InheritedObjectType;
    PSID Sid;
    BOOLEAN OwnsSid;
    BOOLEAN IsSacl;
} SEP_SDDL_ACE, *PSEP_SDDL_ACE;

/* A two-letter name and the value it stands for */
typedef struct _SEP_SDDL_NAME
{
    WCHAR Name[2];
    ULONG Value;
} SEP_SDDL_NAME;

typedef struct _SEP_SDDL_SID_NAME
{
    WCHAR Name[2];
    PSID *Sid;
} SEP_SDDL_SID_NAME;

/* The identifiers a string may name instead of spelling out */
static const SEP_SDDL_SID_NAME SepSddlSidNames[] =
{
    {{L'W', L'D'}, &SeWorldSid},
    {{L'S', L'Y'}, &SeLocalSystemSid},
    {{L'B', L'A'}, &SeAliasAdminsSid},
    {{L'B', L'U'}, &SeAliasUsersSid},
    {{L'B', L'G'}, &SeAliasGuestsSid},
    {{L'P', L'U'}, &SeAliasPowerUsersSid},
    {{L'A', L'O'}, &SeAliasAccountOpsSid},
    {{L'S', L'O'}, &SeAliasSystemOpsSid},
    {{L'P', L'O'}, &SeAliasPrintOpsSid},
    {{L'B', L'O'}, &SeAliasBackupOpsSid},
    {{L'I', L'U'}, &SeInteractiveSid},
    {{L'S', L'U'}, &SeServiceSid},
    {{L'A', L'N'}, &SeAnonymousLogonSid},
    {{L'A', L'U'}, &SeAuthenticatedUserSid},
    {{L'R', L'C'}, &SeRestrictedCodeSid},
    {{L'L', L'S'}, &SeLocalServiceSid},
    {{L'N', L'S'}, &SeNetworkServiceSid},
    {{L'N', L'U'}, &SeNetworkSid},
    {{L'C', L'O'}, &SeCreatorOwnerSid},
    {{L'C', L'G'}, &SeCreatorGroupSid},
    {{L'P', L'S'}, &SePrincipalSelfSid},
    {{L'A', L'C'}, &SeAllAppPackagesSid},
    {{L'U', L'D'}, &SeUserModeDriversSid},
    {{L'L', L'W'}, &SeLowMandatorySid},
    {{L'M', L'E'}, &SeMediumMandatorySid},
    {{L'H', L'I'}, &SeHighMandatorySid},
    {{L'S', L'I'}, &SeSystemMandatorySid},
};

/* The directory rights are the values ADS_RIGHTS_ENUM gives them in iads.h */
static const SEP_SDDL_NAME SepSddlRights[] =
{
    {{L'C', L'C'}, 0x00000001},
    {{L'D', L'C'}, 0x00000002},
    {{L'L', L'C'}, 0x00000004},
    {{L'S', L'W'}, 0x00000008},
    {{L'R', L'P'}, 0x00000010},
    {{L'W', L'P'}, 0x00000020},
    {{L'D', L'T'}, 0x00000040},
    {{L'L', L'O'}, 0x00000080},
    {{L'C', L'R'}, 0x00000100},
    {{L'G', L'A'}, GENERIC_ALL},
    {{L'G', L'R'}, GENERIC_READ},
    {{L'G', L'W'}, GENERIC_WRITE},
    {{L'G', L'X'}, GENERIC_EXECUTE},
    {{L'R', L'C'}, READ_CONTROL},
    {{L'S', L'D'}, DELETE},
    {{L'W', L'D'}, WRITE_DAC},
    {{L'W', L'O'}, WRITE_OWNER},
    {{L'F', L'A'}, FILE_ALL_ACCESS},
    {{L'F', L'R'}, FILE_GENERIC_READ},
    {{L'F', L'W'}, FILE_GENERIC_WRITE},
    {{L'F', L'X'}, FILE_GENERIC_EXECUTE},
    {{L'K', L'A'}, KEY_ALL_ACCESS},
    {{L'K', L'R'}, KEY_READ},
    {{L'K', L'W'}, KEY_WRITE},
    {{L'K', L'X'}, KEY_EXECUTE},
    {{L'N', L'R'}, SYSTEM_MANDATORY_LABEL_NO_READ_UP},
    {{L'N', L'W'}, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP},
    {{L'N', L'X'}, SYSTEM_MANDATORY_LABEL_NO_EXECUTE_UP},
};

static const SEP_SDDL_NAME SepSddlAceFlags[] =
{
    {{L'C', L'I'}, CONTAINER_INHERIT_ACE},
    {{L'O', L'I'}, OBJECT_INHERIT_ACE},
    {{L'N', L'P'}, NO_PROPAGATE_INHERIT_ACE},
    {{L'I', L'O'}, INHERIT_ONLY_ACE},
    {{L'I', L'D'}, INHERITED_ACE},
    {{L'S', L'A'}, SUCCESSFUL_ACCESS_ACE_FLAG},
    {{L'F', L'A'}, FAILED_ACCESS_ACE_FLAG},
};

/* PRIVATE FUNCTIONS **********************************************************/

static
WCHAR
SepSddlUpcase(
    _In_ WCHAR Char)
{
    if (Char >= L'a' && Char <= L'z') return Char - L'a' + L'A';

    return Char;
}

static
BOOLEAN
SepSddlNamed(
    _In_ PCWSTR Cursor,
    _In_ const WCHAR *Name)
{
    return (SepSddlUpcase(Cursor[0]) == Name[0] &&
            SepSddlUpcase(Cursor[1]) == Name[1]);
}

/* Reads a number, decimal unless it says otherwise */
static
NTSTATUS
SepSddlReadUlong(
    _Inout_ PCWSTR *Cursor,
    _Out_ PULONG Value)
{
    PCWSTR Current = *Cursor;
    ULONG Result = 0;
    ULONG Base = 10;
    ULONG Digits = 0;

    *Value = 0;

    if (Current[0] == L'0' &&
        (SepSddlUpcase(Current[1]) == L'X'))
    {
        Base = 16;
        Current += 2;
    }

    for (;;)
    {
        WCHAR Char = SepSddlUpcase(*Current);
        ULONG Digit;

        if (Char >= L'0' && Char <= L'9') Digit = Char - L'0';
        else if (Base == 16 && Char >= L'A' && Char <= L'F') Digit = Char - L'A' + 10;
        else break;

        if (Result > (MAXULONG - Digit) / Base) return STATUS_INVALID_PARAMETER;

        Result = Result * Base + Digit;
        Digits++;
        Current++;
    }

    if (Digits == 0) return STATUS_INVALID_PARAMETER;

    *Cursor = Current;
    *Value = Result;

    return STATUS_SUCCESS;
}

static
BOOLEAN
SepSddlIsObjectAce(
    _In_ UCHAR Type)
{
    return (Type == ACCESS_ALLOWED_OBJECT_ACE_TYPE ||
            Type == ACCESS_DENIED_OBJECT_ACE_TYPE ||
            Type == SYSTEM_AUDIT_OBJECT_ACE_TYPE ||
            Type == SYSTEM_ALARM_OBJECT_ACE_TYPE);
}

static
NTSTATUS
SepSddlParseGuid(
    _Inout_ PCWSTR *Cursor,
    _Out_ GUID *Guid)
{
    WCHAR Braced[38];
    UNICODE_STRING Text;
    ULONG Index;

    Braced[0] = L'{';

    for (Index = 0; Index < 36; Index++)
    {
        if ((*Cursor)[Index] == UNICODE_NULL) return STATUS_INVALID_PARAMETER;
        Braced[Index + 1] = (*Cursor)[Index];
    }

    Braced[37] = L'}';

    Text.Buffer = Braced;
    Text.Length = sizeof(Braced);
    Text.MaximumLength = sizeof(Braced);

    if (!NT_SUCCESS(RtlGUIDFromString(&Text, Guid))) return STATUS_INVALID_PARAMETER;

    *Cursor += 36;

    return STATUS_SUCCESS;
}

/*
 * An identifier is either one of the names above, which stands for one the
 * system already holds, or it is spelled out and has to be built.
 */
static
NTSTATUS
SepSddlParseSid(
    _Inout_ PCWSTR *Cursor,
    _Out_ PSID *Sid,
    _Out_ PBOOLEAN Owned)
{
    PCWSTR Current = *Cursor;
    ULONG SubAuthority[SID_MAX_SUB_AUTHORITIES];
    SID_IDENTIFIER_AUTHORITY Authority;
    NTSTATUS Status;
    ULONG Revision;
    ULONG Value;
    ULONG Count = 0;
    UCHAR Index;
    PSID Built;

    *Sid = NULL;
    *Owned = FALSE;

    if (SepSddlUpcase(Current[0]) != L'S' || Current[1] != L'-')
    {
        for (Index = 0; Index < RTL_NUMBER_OF(SepSddlSidNames); Index++)
        {
            if (!SepSddlNamed(Current, SepSddlSidNames[Index].Name)) continue;

            *Sid = *SepSddlSidNames[Index].Sid;
            if (*Sid == NULL) return STATUS_INVALID_PARAMETER;

            *Cursor = Current + 2;
            return STATUS_SUCCESS;
        }

        return STATUS_INVALID_PARAMETER;
    }

    Current += 2;

    Status = SepSddlReadUlong(&Current, &Revision);
    if (!NT_SUCCESS(Status)) return Status;
    if (Revision != SID_REVISION) return STATUS_INVALID_PARAMETER;
    if (*Current != L'-') return STATUS_INVALID_PARAMETER;
    Current++;

    Status = SepSddlReadUlong(&Current, &Value);
    if (!NT_SUCCESS(Status)) return Status;

    /* The authority is the last six bytes of the identifier, most significant
     * first, and only its lowest four are ever written as a number */
    RtlZeroMemory(&Authority, sizeof(Authority));
    Authority.Value[2] = (UCHAR)(Value >> 24);
    Authority.Value[3] = (UCHAR)(Value >> 16);
    Authority.Value[4] = (UCHAR)(Value >> 8);
    Authority.Value[5] = (UCHAR)Value;

    while (*Current == L'-')
    {
        Current++;

        if (Count >= SID_MAX_SUB_AUTHORITIES) return STATUS_INVALID_PARAMETER;

        Status = SepSddlReadUlong(&Current, &SubAuthority[Count]);
        if (!NT_SUCCESS(Status)) return Status;

        Count++;
    }

    Built = ExAllocatePoolWithTag(PagedPool,
                                  RtlLengthRequiredSid(Count),
                                  TAG_SID);
    if (Built == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    RtlInitializeSid(Built, &Authority, (UCHAR)Count);

    for (Index = 0; Index < Count; Index++)
        *RtlSubAuthoritySid(Built, Index) = SubAuthority[Index];

    *Sid = Built;
    *Owned = TRUE;
    *Cursor = Current;

    return STATUS_SUCCESS;
}

/* Rights are either named two letters at a time or written as one number */
static
NTSTATUS
SepSddlParseMask(
    _Inout_ PCWSTR *Cursor,
    _Out_ PACCESS_MASK Mask)
{
    PCWSTR Current = *Cursor;
    ACCESS_MASK Result = 0;
    NTSTATUS Status;
    ULONG Value;
    UCHAR Index;

    *Mask = 0;

    if (*Current >= L'0' && *Current <= L'9')
    {
        Status = SepSddlReadUlong(&Current, &Value);
        if (!NT_SUCCESS(Status)) return Status;

        *Cursor = Current;
        *Mask = Value;

        return STATUS_SUCCESS;
    }

    while (*Current != L';' && *Current != L')' && *Current != UNICODE_NULL)
    {
        BOOLEAN Known = FALSE;

        for (Index = 0; Index < RTL_NUMBER_OF(SepSddlRights); Index++)
        {
            if (!SepSddlNamed(Current, SepSddlRights[Index].Name)) continue;

            Result |= SepSddlRights[Index].Value;
            Current += 2;
            Known = TRUE;
            break;
        }

        if (!Known) return STATUS_INVALID_PARAMETER;
    }

    *Cursor = Current;
    *Mask = Result;

    return STATUS_SUCCESS;
}

/* One entry, as its six fields between brackets */
static
NTSTATUS
SepSddlParseAce(
    _Inout_ PCWSTR *Cursor,
    _In_ BOOLEAN IsSacl,
    _Out_ PSEP_SDDL_ACE Ace)
{
    PCWSTR Current = *Cursor;
    NTSTATUS Status;
    UCHAR Index;

    RtlZeroMemory(Ace, sizeof(*Ace));
    Ace->IsSacl = IsSacl;

    if (*Current != L'(') return STATUS_INVALID_PARAMETER;
    Current++;

    /* What the entry does */
    if (SepSddlNamed(Current, L"OA")) { Ace->Type = ACCESS_ALLOWED_OBJECT_ACE_TYPE; Current += 2; }
    else if (SepSddlNamed(Current, L"OD")) { Ace->Type = ACCESS_DENIED_OBJECT_ACE_TYPE; Current += 2; }
    else if (SepSddlNamed(Current, L"OU")) { Ace->Type = SYSTEM_AUDIT_OBJECT_ACE_TYPE; Current += 2; }
    else if (SepSddlNamed(Current, L"OL")) { Ace->Type = SYSTEM_ALARM_OBJECT_ACE_TYPE; Current += 2; }
    else if (SepSddlNamed(Current, L"AU")) { Ace->Type = SYSTEM_AUDIT_ACE_TYPE; Current += 2; }
    else if (SepSddlNamed(Current, L"AL")) { Ace->Type = SYSTEM_ALARM_ACE_TYPE; Current += 2; }
    else if (SepSddlNamed(Current, L"ML")) { Ace->Type = SYSTEM_MANDATORY_LABEL_ACE_TYPE; Current += 2; }
    else if (SepSddlUpcase(Current[0]) == L'A' && Current[1] == L';') { Ace->Type = ACCESS_ALLOWED_ACE_TYPE; Current++; }
    else if (SepSddlUpcase(Current[0]) == L'D' && Current[1] == L';') { Ace->Type = ACCESS_DENIED_ACE_TYPE; Current++; }
    else
    {
        /* TODO: the callback, resource attribute, scoped policy, trust label
         * and access filter entries are not built, so a string using them is
         * refused */
        return STATUS_NOT_IMPLEMENTED;
    }

    if (*Current != L';') return STATUS_INVALID_PARAMETER;
    Current++;

    /* How it is handed down */
    while (*Current != L';')
    {
        BOOLEAN Known = FALSE;

        if (*Current == UNICODE_NULL) return STATUS_INVALID_PARAMETER;

        for (Index = 0; Index < RTL_NUMBER_OF(SepSddlAceFlags); Index++)
        {
            if (!SepSddlNamed(Current, SepSddlAceFlags[Index].Name)) continue;

            Ace->Flags |= (UCHAR)SepSddlAceFlags[Index].Value;
            Current += 2;
            Known = TRUE;
            break;
        }

        if (!Known) return STATUS_INVALID_PARAMETER;
    }
    Current++;

    Status = SepSddlParseMask(&Current, &Ace->Mask);
    if (!NT_SUCCESS(Status)) return Status;

    if (*Current != L';') return STATUS_INVALID_PARAMETER;
    Current++;

    /* The two object type names, which only an object entry may carry */
    for (Index = 0; Index < 2; Index++)
    {
        if (*Current != L';')
        {
            if (!SepSddlIsObjectAce(Ace->Type)) return STATUS_INVALID_PARAMETER;

            Status = SepSddlParseGuid(&Current,
                                      (Index == 0) ? &Ace->ObjectType
                                                   : &Ace->InheritedObjectType);
            if (!NT_SUCCESS(Status)) return Status;

            Ace->ObjectFlags |= (Index == 0) ? ACE_OBJECT_TYPE_PRESENT
                                             : ACE_INHERITED_OBJECT_TYPE_PRESENT;

            if (*Current != L';') return STATUS_INVALID_PARAMETER;
        }

        Current++;
    }

    Status = SepSddlParseSid(&Current, &Ace->Sid, &Ace->OwnsSid);
    if (!NT_SUCCESS(Status)) return Status;

    if (*Current != L')')
    {
        if (Ace->OwnsSid) ExFreePoolWithTag(Ace->Sid, TAG_SID);
        Ace->Sid = NULL;
        Ace->OwnsSid = FALSE;
        return STATUS_INVALID_PARAMETER;
    }
    Current++;

    *Cursor = Current;

    return STATUS_SUCCESS;
}

/*
 * A list is a few flags and then its entries. "NO_ACCESS_CONTROL" names no
 * list at all, which is not the same as an empty one: it allows everything.
 */
static
NTSTATUS
SepSddlParseAcl(
    _Inout_ PCWSTR *Cursor,
    _In_ BOOLEAN IsSacl,
    _Out_writes_to_(MaxAces, *Count) PSEP_SDDL_ACE Aces,
    _In_ ULONG MaxAces,
    _Out_ PULONG Count,
    _Out_ PUSHORT Control,
    _Out_ PBOOLEAN Present)
{
    PCWSTR Current = *Cursor;
    NTSTATUS Status;

    *Count = 0;
    *Control = 0;
    *Present = TRUE;

    if (_wcsnicmp(Current, L"NO_ACCESS_CONTROL", 17) == 0)
    {
        *Cursor = Current + 17;
        *Present = FALSE;
        return STATUS_SUCCESS;
    }

    for (;;)
    {
        if (SepSddlNamed(Current, L"AR"))
        {
            *Control |= IsSacl ? SE_SACL_AUTO_INHERIT_REQ : SE_DACL_AUTO_INHERIT_REQ;
            Current += 2;
        }
        else if (SepSddlNamed(Current, L"AI"))
        {
            *Control |= IsSacl ? SE_SACL_AUTO_INHERITED : SE_DACL_AUTO_INHERITED;
            Current += 2;
        }
        else if (SepSddlUpcase(Current[0]) == L'P')
        {
            *Control |= IsSacl ? SE_SACL_PROTECTED : SE_DACL_PROTECTED;
            Current++;
        }
        else
        {
            break;
        }
    }

    while (*Current == L'(')
    {
        if (*Count >= MaxAces) return STATUS_INVALID_PARAMETER;

        Status = SepSddlParseAce(&Current, IsSacl, &Aces[*Count]);
        if (!NT_SUCCESS(Status)) return Status;

        (*Count)++;
    }

    *Cursor = Current;

    return STATUS_SUCCESS;
}

static
ULONG
SepSddlAceLength(
    _In_ PSEP_SDDL_ACE Ace)
{
    ULONG Length;

    if (!SepSddlIsObjectAce(Ace->Type))
        return (ULONG)(FIELD_OFFSET(KNOWN_ACE, SidStart) + RtlLengthSid(Ace->Sid));

    Length = FIELD_OFFSET(KNOWN_OBJECT_ACE, SidStart);
    if (Ace->ObjectFlags & ACE_OBJECT_TYPE_PRESENT) Length += sizeof(GUID);
    if (Ace->ObjectFlags & ACE_INHERITED_OBJECT_TYPE_PRESENT) Length += sizeof(GUID);

    return Length + (ULONG)RtlLengthSid(Ace->Sid);
}

/* What one list takes once it is laid out */
static
ULONG
SepSddlAclLength(
    _In_ PSEP_SDDL_ACE Aces,
    _In_ ULONG Count,
    _In_ BOOLEAN IsSacl)
{
    ULONG Length = sizeof(ACL);
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Aces[Index].IsSacl != IsSacl) continue;

        Length += SepSddlAceLength(&Aces[Index]);
    }

    return Length;
}

/* Writes one list out where it belongs */
static
VOID
SepSddlWriteAcl(
    _Out_ PACL Acl,
    _In_ ULONG Length,
    _In_ PSEP_SDDL_ACE Aces,
    _In_ ULONG Count,
    _In_ BOOLEAN IsSacl)
{
    PUCHAR Cursor = (PUCHAR)Acl + sizeof(ACL);
    ULONG Index;

    Acl->AclRevision = ACL_REVISION;
    Acl->Sbz1 = 0;
    Acl->AclSize = (USHORT)Length;
    Acl->AceCount = 0;
    Acl->Sbz2 = 0;

    for (Index = 0; Index < Count; Index++)
    {
        PKNOWN_ACE Ace = (PKNOWN_ACE)Cursor;
        PKNOWN_OBJECT_ACE ObjectAce = (PKNOWN_OBJECT_ACE)Cursor;
        PUCHAR Where = (PUCHAR)&Ace->SidStart;

        if (Aces[Index].IsSacl != IsSacl) continue;

        Ace->Header.AceType = Aces[Index].Type;
        Ace->Header.AceFlags = Aces[Index].Flags;
        Ace->Header.AceSize = (USHORT)SepSddlAceLength(&Aces[Index]);
        Ace->Mask = Aces[Index].Mask;

        /* The types an object entry names follow its flags, in that order */
        if (SepSddlIsObjectAce(Aces[Index].Type))
        {
            ObjectAce->Flags = Aces[Index].ObjectFlags;
            Where = (PUCHAR)&ObjectAce->SidStart;

            if (Aces[Index].ObjectFlags & ACE_OBJECT_TYPE_PRESENT)
            {
                RtlCopyMemory(Where, &Aces[Index].ObjectType, sizeof(GUID));
                Where += sizeof(GUID);
            }

            if (Aces[Index].ObjectFlags & ACE_INHERITED_OBJECT_TYPE_PRESENT)
            {
                RtlCopyMemory(Where, &Aces[Index].InheritedObjectType, sizeof(GUID));
                Where += sizeof(GUID);
            }
        }

        RtlCopyMemory(Where, Aces[Index].Sid, RtlLengthSid(Aces[Index].Sid));

        Cursor += Ace->Header.AceSize;
        Acl->AceCount++;
    }
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Reads a descriptor written as a string and lays it out as one, in the
 * self-relative form, so what comes back is a single block the caller frees.
 */
NTSTATUS
NTAPI
SeConvertStringSecurityDescriptorToSecurityDescriptor(
    _In_ PCWSTR StringSecurityDescriptor,
    _In_ ULONG StringSecurityDescriptorRevision,
    _Outptr_ PSECURITY_DESCRIPTOR *SecurityDescriptor,
    _Out_opt_ PULONG SecurityDescriptorSize)
{
    PISECURITY_DESCRIPTOR_RELATIVE Relative = NULL;
    PCWSTR Cursor = StringSecurityDescriptor;
    PSEP_SDDL_ACE Aces = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN DaclPresent = FALSE;
    BOOLEAN SaclPresent = FALSE;
    BOOLEAN OwnerOwned = FALSE;
    BOOLEAN GroupOwned = FALSE;
    PSID Owner = NULL;
    PSID Group = NULL;
    USHORT Control = SE_SELF_RELATIVE;
    USHORT AclControl;
    ULONG DaclCount = 0;
    ULONG SaclCount = 0;
    ULONG MaxAces = 1;
    ULONG DaclLength = 0;
    ULONG SaclLength = 0;
    ULONG OwnerLength = 0;
    ULONG GroupLength = 0;
    ULONG Offset;
    ULONG Total;
    ULONG Index;
    ULONG Parsed;
    BOOLEAN Present;

    PAGED_CODE();

    /*
     * The string is read by the same parser that answers a caller in user
     * mode, so what it has to say about a string it cannot read is a Win32
     * error carried in a status. The caller's pointer and size are written
     * only when there is a descriptor to write.
     */
    if (StringSecurityDescriptorRevision != SEP_SDDL_REVISION)
        return NTSTATUS_FROM_WIN32(SEP_SDDL_WIN32_UNKNOWN_REVISION);

    if (SecurityDescriptorSize != NULL) *SecurityDescriptorSize = 0;

    /* Every entry opens a bracket, so that is how many there can be */
    for (Index = 0; StringSecurityDescriptor[Index] != UNICODE_NULL; Index++)
    {
        if (StringSecurityDescriptor[Index] == L'(') MaxAces++;
    }

    Aces = ExAllocatePoolWithTag(PagedPool,
                                 (SIZE_T)MaxAces * sizeof(SEP_SDDL_ACE),
                                 TAG_SD);
    if (Aces == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Aces, (SIZE_T)MaxAces * sizeof(SEP_SDDL_ACE));

    while (NT_SUCCESS(Status) && *Cursor != UNICODE_NULL)
    {
        WCHAR Part = SepSddlUpcase(Cursor[0]);

        if (Cursor[1] != L':')
        {
            Status = STATUS_INVALID_PARAMETER;
            break;
        }

        Cursor += 2;

        switch (Part)
        {
            case L'O':
                Status = SepSddlParseSid(&Cursor, &Owner, &OwnerOwned);
                break;

            case L'G':
                Status = SepSddlParseSid(&Cursor, &Group, &GroupOwned);
                break;

            case L'D':
                Status = SepSddlParseAcl(&Cursor, FALSE,
                                         &Aces[DaclCount + SaclCount],
                                         MaxAces - DaclCount - SaclCount,
                                         &Parsed, &AclControl, &Present);
                DaclCount += Parsed;
                if (!NT_SUCCESS(Status)) break;
                Control |= AclControl;
                DaclPresent = Present;
                break;

            case L'S':
                Status = SepSddlParseAcl(&Cursor, TRUE,
                                         &Aces[DaclCount + SaclCount],
                                         MaxAces - DaclCount - SaclCount,
                                         &Parsed, &AclControl, &Present);
                SaclCount += Parsed;
                if (!NT_SUCCESS(Status)) break;
                Control |= AclControl;
                SaclPresent = Present;
                break;

            default:
                Status = STATUS_INVALID_PARAMETER;
                break;
        }
    }

    if (NT_SUCCESS(Status))
    {
        Total = sizeof(SECURITY_DESCRIPTOR_RELATIVE);

        if (Owner != NULL)
        {
            OwnerLength = (ULONG)RtlLengthSid(Owner);
            Total += OwnerLength;
        }

        if (Group != NULL)
        {
            GroupLength = (ULONG)RtlLengthSid(Group);
            Total += GroupLength;
        }

        if (DaclPresent)
        {
            Control |= SE_DACL_PRESENT;
            DaclLength = SepSddlAclLength(Aces, DaclCount + SaclCount, FALSE);
            Total += DaclLength;
        }

        if (SaclPresent)
        {
            Control |= SE_SACL_PRESENT;
            SaclLength = SepSddlAclLength(Aces, DaclCount + SaclCount, TRUE);
            Total += SaclLength;
        }

        Relative = ExAllocatePoolWithTag(PagedPool, Total, TAG_SD);
        if (Relative == NULL) Status = STATUS_INSUFFICIENT_RESOURCES;
    }

    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(Relative, Total);

        Relative->Revision = SECURITY_DESCRIPTOR_REVISION;
        Relative->Sbz1 = 0;
        Relative->Control = Control;

        Offset = sizeof(SECURITY_DESCRIPTOR_RELATIVE);

        if (SaclPresent)
        {
            SepSddlWriteAcl((PACL)((PUCHAR)Relative + Offset),
                            SaclLength,
                            Aces,
                            DaclCount + SaclCount,
                            TRUE);
            Relative->Sacl = Offset;
            Offset += SaclLength;
        }

        if (DaclPresent)
        {
            SepSddlWriteAcl((PACL)((PUCHAR)Relative + Offset),
                            DaclLength,
                            Aces,
                            DaclCount + SaclCount,
                            FALSE);
            Relative->Dacl = Offset;
            Offset += DaclLength;
        }

        if (Owner != NULL)
        {
            RtlCopyMemory((PUCHAR)Relative + Offset, Owner, OwnerLength);
            Relative->Owner = Offset;
            Offset += OwnerLength;
        }

        if (Group != NULL)
        {
            RtlCopyMemory((PUCHAR)Relative + Offset, Group, GroupLength);
            Relative->Group = Offset;
        }

        *SecurityDescriptor = Relative;
        if (SecurityDescriptorSize != NULL) *SecurityDescriptorSize = Total;
    }

    /* Only what was spelled out was allocated; a name points at what the
     * system already holds */
    for (Index = 0; Index < DaclCount + SaclCount; Index++)
    {
        if (Aces[Index].OwnsSid) ExFreePoolWithTag(Aces[Index].Sid, TAG_SID);
    }

    if (OwnerOwned) ExFreePoolWithTag(Owner, TAG_SID);
    if (GroupOwned) ExFreePoolWithTag(Group, TAG_SID);

    ExFreePoolWithTag(Aces, TAG_SD);

    if (Status == STATUS_INVALID_PARAMETER)
        Status = NTSTATUS_FROM_WIN32(SEP_SDDL_WIN32_INVALID_PARAMETER);

    return Status;
}

static
BOOLEAN
SepStringSidReadNumber(
    _Inout_ PCWSTR *Cursor,
    _Out_ PULONGLONG Value)
{
    PCWSTR Text = *Cursor;
    ULONGLONG Result = 0;
    ULONG Base = 10;
    ULONG Digit;
    BOOLEAN Any = FALSE;

    if (Text[0] == L'0' && (Text[1] == L'x' || Text[1] == L'X'))
    {
        Base = 16;
        Text += 2;
    }

    for (;; Text++)
    {
        if (*Text >= L'0' && *Text <= L'9')
            Digit = *Text - L'0';
        else if (Base == 16 && *Text >= L'a' && *Text <= L'f')
            Digit = *Text - L'a' + 10;
        else if (Base == 16 && *Text >= L'A' && *Text <= L'F')
            Digit = *Text - L'A' + 10;
        else
            break;

        if (Result > (MAXULONGLONG - Digit) / Base)
            Result = MAXULONGLONG;
        else
            Result = Result * Base + Digit;
        Any = TRUE;
    }

    if (!Any)
        return FALSE;

    *Cursor = Text;
    *Value = Result;
    return TRUE;
}

NTSTATUS
NTAPI
SeConvertStringSidToSid(
    _In_ PCWSTR StringSid,
    _Outptr_ PSID *Sid)
{
    ULONG SubAuthorities[SID_MAX_SUB_AUTHORITIES];
    PCWSTR Cursor = StringSid;
    ULONGLONG Revision;
    ULONGLONG Authority;
    ULONGLONG Value;
    ULONG Count = 0;
    ULONG Index;
    PISID New;

    PAGED_CODE();

    if (StringSid == NULL || Sid == NULL)
        return STATUS_INVALID_PARAMETER;

    *Sid = NULL;

    /* TODO: two-letter names are refused, which is what Windows 11 answers before its security authority runs; whether it resolves them later is not known */
    if ((Cursor[0] != L'S' && Cursor[0] != L's') || Cursor[1] != L'-')
        return STATUS_INVALID_SID;
    Cursor += 2;

    if (!SepStringSidReadNumber(&Cursor, &Revision) || Revision > MAXUCHAR || *Cursor != L'-')
        return STATUS_INVALID_SID;
    Cursor++;

    if (!SepStringSidReadNumber(&Cursor, &Authority) || Authority > 0xFFFFFFFFFFFFULL)
        return STATUS_INVALID_SID;

    while (*Cursor == L'-')
    {
        Cursor++;
        if (!SepStringSidReadNumber(&Cursor, &Value))
            return STATUS_INVALID_SID;

        /* FIXME: Windows 11 returns a SID with more sub-authorities than a SID may have; such a string is refused */
        if (Count == SID_MAX_SUB_AUTHORITIES)
            return STATUS_INVALID_SID;

        SubAuthorities[Count++] = Value > MAXULONG ? MAXULONG : (ULONG)Value;
    }

    if (*Cursor != UNICODE_NULL || Count == 0)
        return STATUS_INVALID_SID;

    New = ExAllocatePoolWithTag(PagedPool, RtlLengthRequiredSid(Count), TAG_SID);
    if (New == NULL)
        return STATUS_NO_MEMORY;

    New->Revision = (UCHAR)Revision;
    New->SubAuthorityCount = (UCHAR)Count;
    for (Index = 0; Index < sizeof(New->IdentifierAuthority.Value); Index++)
        New->IdentifierAuthority.Value[Index] = (UCHAR)(Authority >> (8 * (sizeof(New->IdentifierAuthority.Value) - 1 - Index)));
    for (Index = 0; Index < Count; Index++)
        New->SubAuthority[Index] = SubAuthorities[Index];

    ASSERT(RtlLengthSid(New) == RtlLengthRequiredSid(Count));

    *Sid = New;
    return STATUS_SUCCESS;
}

/* EOF */
