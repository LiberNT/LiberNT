/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Reading what a token says and changing what may be changed
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

/*
 * What a caller must hold over a token to ask one thing of it or to change
 * it, and how much room a fixed answer takes. An answer whose size depends on
 * the token itself is measured when it is asked for.
 */
typedef struct _SEP_TOKEN_QUESTION
{
    UCHAR Class;
    UCHAR Fixed;
    ACCESS_MASK ToAsk;
    ACCESS_MASK ToChange;
} SEP_TOKEN_QUESTION;

#define SEP_VARIES 0

/* The attribute form TokenSecurityAttributes answers with, names as counted strings */
typedef struct _SEP_TOKEN_ATTRIBUTE
{
    UNICODE_STRING Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG ValueCount;
    PULONG64 Values;
} SEP_TOKEN_ATTRIBUTE, *PSEP_TOKEN_ATTRIBUTE;

typedef struct _SEP_TOKEN_ATTRIBUTES
{
    USHORT Version;
    USHORT Reserved;
    ULONG AttributeCount;
    PSEP_TOKEN_ATTRIBUTE Attributes;
} SEP_TOKEN_ATTRIBUTES, *PSEP_TOKEN_ATTRIBUTES;

#define SEP_TOKEN_ATTRIBUTES_VERSION 1
#define SEP_ATTRIBUTE_COMPARE_IGNORE 0x0040

static const WCHAR SepProcUniqueAttribute[] = L"TSA://ProcUnique";

#define SEP_CURRENT_PROCESS_TOKEN          ((HANDLE)(LONG_PTR)-4)
#define SEP_CURRENT_THREAD_TOKEN           ((HANDLE)(LONG_PTR)-5)
#define SEP_CURRENT_THREAD_EFFECTIVE_TOKEN ((HANDLE)(LONG_PTR)-6)

static const SEP_TOKEN_QUESTION SepTokenQuestions[] =
{
    {TokenUser, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenGroups, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenPrivileges, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenOwner, SEP_VARIES, TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenPrimaryGroup, SEP_VARIES, TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenDefaultDacl, SEP_VARIES, TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenSource, sizeof(TOKEN_SOURCE), TOKEN_QUERY_SOURCE, 0},
    {TokenType, sizeof(TOKEN_TYPE), TOKEN_QUERY, 0},
    {TokenImpersonationLevel, sizeof(SECURITY_IMPERSONATION_LEVEL), TOKEN_QUERY, 0},
    {TokenStatistics, sizeof(TOKEN_STATISTICS), TOKEN_QUERY, 0},
    {TokenRestrictedSids, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenSessionId, sizeof(ULONG), TOKEN_QUERY, TOKEN_ADJUST_SESSIONID},
    {TokenGroupsAndPrivileges, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenSessionReference, 0, 0, TOKEN_ADJUST_DEFAULT},
    {TokenSandBoxInert, sizeof(ULONG), TOKEN_QUERY, 0},
    {TokenAuditPolicy, SEP_VARIES, TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenOrigin, sizeof(TOKEN_ORIGIN), TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenElevationType, sizeof(ULONG), TOKEN_QUERY, 0},
    {TokenLinkedToken, sizeof(TOKEN_LINKED_TOKEN), TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenElevation, sizeof(TOKEN_ELEVATION), TOKEN_QUERY, 0},
    {TokenHasRestrictions, sizeof(ULONG), TOKEN_QUERY, 0},
    {TokenAccessInformation, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenVirtualizationAllowed, sizeof(ULONG), TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenVirtualizationEnabled, sizeof(ULONG), TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenIntegrityLevel, SEP_VARIES, TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenUIAccess, sizeof(ULONG), TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenMandatoryPolicy, sizeof(TOKEN_MANDATORY_POLICY), TOKEN_QUERY, TOKEN_ADJUST_DEFAULT},
    {TokenLogonSid, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenIsAppContainer, sizeof(ULONG), TOKEN_QUERY, 0},
    {TokenCapabilities, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenAppContainerSid, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenAppContainerNumber, sizeof(ULONG), TOKEN_QUERY, 0},
    {TokenIsRestricted, sizeof(ULONG), TOKEN_QUERY, 0},
    {TokenSecurityAttributes, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenBnoIsolation, SEP_VARIES, TOKEN_QUERY, 0},
    {TokenIsSandboxed, sizeof(ULONG), TOKEN_QUERY, 0},
    {TokenUserClaimAttributes, sizeof(CLAIM_SECURITY_ATTRIBUTES_INFORMATION), TOKEN_QUERY, 0},
    {TokenDeviceClaimAttributes, sizeof(CLAIM_SECURITY_ATTRIBUTES_INFORMATION), TOKEN_QUERY, 0},
    {TokenDeviceGroups, sizeof(TOKEN_GROUPS), TOKEN_QUERY, 0},
    {TokenProcessTrustLevel, sizeof(PSID), TOKEN_QUERY, 0},
    {TokenPrivateNameSpace, sizeof(ULONG), TOKEN_QUERY, 0},
    {TokenSingletonAttributes, sizeof(CLAIM_SECURITY_ATTRIBUTES_INFORMATION), TOKEN_QUERY, 0},
    {TokenIsAppSilo, sizeof(ULONG), TOKEN_QUERY, 0},
    {TokenLoggingInformation, SEP_VARIES, TOKEN_QUERY, 0},
};

/* PRIVATE FUNCTIONS **********************************************************/

/* A query may name the caller's own tokens by pseudo handle instead of a handle it opened */
static
NTSTATUS
SepReferenceTokenToQuery(
    _In_ HANDLE TokenHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PTOKEN *Token)
{
    SECURITY_IMPERSONATION_LEVEL Level;
    BOOLEAN CopyOnOpen;
    BOOLEAN EffectiveOnly;
    PACCESS_TOKEN Found = NULL;

    if (TokenHandle == SEP_CURRENT_THREAD_TOKEN ||
        TokenHandle == SEP_CURRENT_THREAD_EFFECTIVE_TOKEN)
    {
        Found = PsReferenceImpersonationToken(PsGetCurrentThread(),
                                              &CopyOnOpen,
                                              &EffectiveOnly,
                                              &Level);
        if (Found == NULL && TokenHandle == SEP_CURRENT_THREAD_TOKEN)
            return STATUS_NO_TOKEN;

        /* An anonymous impersonation token cannot be opened, through a pseudo handle either */
        if (Found != NULL && Level == SecurityAnonymous)
        {
            ObDereferenceObject(Found);
            return STATUS_CANT_OPEN_ANONYMOUS;
        }
    }

    if (Found == NULL &&
        (TokenHandle == SEP_CURRENT_PROCESS_TOKEN ||
         TokenHandle == SEP_CURRENT_THREAD_EFFECTIVE_TOKEN))
    {
        Found = PsReferencePrimaryToken(PsGetCurrentProcess());
    }

    if (Found != NULL)
    {
        *Token = (PTOKEN)Found;
        return STATUS_SUCCESS;
    }

    return ObReferenceObjectByHandle(TokenHandle,
                                     DesiredAccess,
                                     SeTokenObjectType,
                                     PreviousMode,
                                     (PVOID *)Token,
                                     NULL);
}

static
const SEP_TOKEN_QUESTION *
SepFindTokenQuestion(
    _In_ TOKEN_INFORMATION_CLASS Class)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(SepTokenQuestions); i++)
    {
        if ((ULONG)SepTokenQuestions[i].Class == (ULONG)Class)
            return &SepTokenQuestions[i];
    }

    return NULL;
}

/* The room an answer made of holders takes, headers and holders together */
static
ULONG
SepRoomForHolders(
    _In_ ULONG Header,
    _In_ ULONG Count,
    _In_reads_opt_(Count) PSID_AND_ATTRIBUTES Holders)
{
    ULONG Room = Header + Count * (ULONG)sizeof(SID_AND_ATTRIBUTES);
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (Holders[i].Sid != NULL) Room += RtlLengthSid(Holders[i].Sid);
    }

    return Room;
}

/*
 * An answer may be built in one place and handed over in another, so every
 * pointer in it is written as the address the spot will have once it is there.
 */
static
PVOID
SepPlaced(
    _In_ PVOID Buffer,
    _In_ ULONG_PTR Placed,
    _In_ PVOID Spot)
{
    return (PVOID)(Placed + (ULONG_PTR)((PUCHAR)Spot - (PUCHAR)Buffer));
}

/*
 * Writes holders into the caller's own room, the headers where the caller
 * expects them and the holders after, each header pointing at its own.
 */
static
PUCHAR
SepAnswerWithHolders(
    _Out_writes_(Count) PSID_AND_ATTRIBUTES Headers,
    _In_ ULONG Count,
    _In_reads_opt_(Count) PSID_AND_ATTRIBUTES Holders,
    _In_ PUCHAR Bodies,
    _In_ PVOID Buffer,
    _In_ ULONG_PTR Placed)
{
    ULONG Length;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        Headers[i].Attributes = Holders[i].Attributes;

        if (Holders[i].Sid == NULL)
        {
            Headers[i].Sid = NULL;
            continue;
        }

        Length = RtlLengthSid(Holders[i].Sid);
        RtlCopyMemory(Bodies, Holders[i].Sid, Length);
        Headers[i].Sid = SepPlaced(Buffer, Placed, Bodies);
        Bodies += Length;
    }

    return Bodies;
}

/* Writes one holder on its own, which is how an owner or a group is asked for */
static
ULONG
SepAnswerWithOneHolder(
    _Out_opt_ PVOID Buffer,
    _In_ ULONG Length,
    _In_ ULONG_PTR Placed,
    _In_opt_ PSID Sid,
    _Out_ PNTSTATUS Status)
{
    ULONG Room = (ULONG)sizeof(PSID) + ((Sid != NULL) ? RtlLengthSid(Sid) : 0);
    PSID *Named = Buffer;

    *Status = STATUS_SUCCESS;

    if (Buffer == NULL || Length < Room)
    {
        *Status = STATUS_BUFFER_TOO_SMALL;
        return Room;
    }

    if (Sid == NULL)
    {
        *Named = NULL;
        return Room;
    }

    RtlCopyMemory((PUCHAR)Buffer + sizeof(PSID), Sid, RtlLengthSid(Sid));
    *Named = SepPlaced(Buffer, Placed, (PUCHAR)Buffer + sizeof(PSID));

    return Room;
}

/*
 * The security attributes of a token in the self-relative form both the
 * token information query and the attribute query answer with. Names given
 * pick attributes, compared without case; a name the token does not carry
 * fails the whole answer.
 */
static
NTSTATUS
SepAnswerSecurityAttributes(
    _In_ PTOKEN Token,
    _In_reads_opt_(NameCount) PCUNICODE_STRING Names,
    _In_ ULONG NameCount,
    _Out_writes_bytes_opt_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_ ULONG_PTR Placed,
    _Out_ PULONG Needed)
{
    UNICODE_STRING ProcUniqueName;
    PSEP_TOKEN_ATTRIBUTES Answer = Buffer;
    PSEP_TOKEN_ATTRIBUTE Attribute;
    PUCHAR Name;
    PULONG64 Values;
    BOOLEAN Present = (Token->ProcUnique.LowPart != 0 || Token->ProcUnique.HighPart != 0);
    ULONG Room;
    ULONG i;

    PAGED_CODE();
    ASSERT(Names != NULL || NameCount == 0);

    ProcUniqueName.Length = (USHORT)(sizeof(SepProcUniqueAttribute) - sizeof(WCHAR));
    ProcUniqueName.MaximumLength = ProcUniqueName.Length;
    ProcUniqueName.Buffer = (PWCH)SepProcUniqueAttribute;

    *Needed = 0;
    for (i = 0; i < NameCount; i++)
    {
        /* TODO: a token carries no attributes beyond its TSA://ProcUnique */
        if (!Present || !RtlEqualUnicodeString(&Names[i], &ProcUniqueName, TRUE))
            return STATUS_NOT_FOUND;
    }

    Room = (ULONG)sizeof(*Answer);
    if (Present)
    {
        Room = ALIGN_UP_BY(Room, sizeof(PVOID)) + (ULONG)sizeof(*Attribute) + ProcUniqueName.Length;
        Room = ALIGN_UP_BY(Room, sizeof(ULONG64)) + 2 * (ULONG)sizeof(ULONG64);
    }
    *Needed = Room;

    if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

    RtlZeroMemory(Buffer, Room);
    Answer->Version = SEP_TOKEN_ATTRIBUTES_VERSION;
    if (!Present) return STATUS_SUCCESS;

    Attribute = (PSEP_TOKEN_ATTRIBUTE)ALIGN_UP_POINTER_BY((PUCHAR)Buffer + sizeof(*Answer), sizeof(PVOID));
    Name = (PUCHAR)(Attribute + 1);
    Values = (PULONG64)ALIGN_UP_POINTER_BY(Name + ProcUniqueName.Length, sizeof(ULONG64));
    ASSERT((PUCHAR)(Values + 2) == (PUCHAR)Buffer + Room);

    RtlCopyMemory(Name, ProcUniqueName.Buffer, ProcUniqueName.Length);
    Values[0] = (ULONG)Token->ProcUnique.HighPart;
    Values[1] = Token->ProcUnique.LowPart;

    Attribute->Name.Length = ProcUniqueName.Length;
    Attribute->Name.MaximumLength = ProcUniqueName.Length;
    Attribute->Name.Buffer = SepPlaced(Buffer, Placed, Name);
    Attribute->ValueType = CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64;
    Attribute->Flags = CLAIM_SECURITY_ATTRIBUTE_NON_INHERITABLE | SEP_ATTRIBUTE_COMPARE_IGNORE;
    Attribute->ValueCount = 2;
    Attribute->Values = SepPlaced(Buffer, Placed, Values);

    Answer->AttributeCount = 1;
    Answer->Attributes = SepPlaced(Buffer, Placed, Attribute);
    return STATUS_SUCCESS;
}

/*
 * Reads one thing out of a token into the caller's own room. The token is
 * held while it is read, so what comes back is what it said at one moment.
 */
static
NTSTATUS
SepAnswerAboutToken(
    _In_ PTOKEN Token,
    _In_ TOKEN_INFORMATION_CLASS Class,
    _Out_writes_bytes_opt_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_ ULONG_PTR Placed,
    _Out_ PULONG Needed)
{
    NTSTATUS Status = STATUS_SUCCESS;
    const SEP_TOKEN_QUESTION *Question;
    ULONG Room;

    PAGED_CODE();

    Question = SepFindTokenQuestion(Class);
    if (Question == NULL || Question->ToAsk == 0)
        return STATUS_INVALID_INFO_CLASS;

    if (Question->Fixed != SEP_VARIES)
    {
        *Needed = Question->Fixed;
        if (Buffer == NULL || Length < Question->Fixed)
            return STATUS_BUFFER_TOO_SMALL;
    }

    switch (Class)
    {
        case TokenUser:
        {
            PTOKEN_USER Answer = Buffer;

            Room = SepRoomForHolders(FIELD_OFFSET(TOKEN_USER, User), 1, Token->UserAndGroups);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            SepAnswerWithHolders(&Answer->User,
                                 1,
                                 Token->UserAndGroups,
                                 (PUCHAR)Buffer + sizeof(TOKEN_USER), Buffer, Placed);
            break;
        }

        case TokenGroups:
        {
            PTOKEN_GROUPS Answer = Buffer;
            ULONG Count = Token->UserAndGroupCount - 1;

            Room = SepRoomForHolders(FIELD_OFFSET(TOKEN_GROUPS, Groups),
                                     Count,
                                     &Token->UserAndGroups[1]);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            Answer->GroupCount = Count;
            SepAnswerWithHolders(Answer->Groups,
                                 Count,
                                 &Token->UserAndGroups[1],
                                 (PUCHAR)Answer->Groups +
                                     Count * sizeof(SID_AND_ATTRIBUTES), Buffer, Placed);
            break;
        }

        case TokenRestrictedSids:
        {
            PTOKEN_GROUPS Answer = Buffer;

            Room = SepRoomForHolders(FIELD_OFFSET(TOKEN_GROUPS, Groups),
                                     Token->RestrictedSidCount,
                                     Token->RestrictedSids);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            Answer->GroupCount = Token->RestrictedSidCount;
            SepAnswerWithHolders(Answer->Groups,
                                 Token->RestrictedSidCount,
                                 Token->RestrictedSids,
                                 (PUCHAR)Answer->Groups +
                                     Token->RestrictedSidCount *
                                         sizeof(SID_AND_ATTRIBUTES), Buffer, Placed);
            break;
        }

        case TokenCapabilities:
        {
            PTOKEN_GROUPS Answer = Buffer;
            PSEP_LOWBOX_INFO Box = Token->LowBoxInfo;
            ULONG Count = (Box != NULL) ? Box->CapabilityCount : 0;
            PSID_AND_ATTRIBUTES Capabilities = (Box != NULL) ? Box->Capabilities : NULL;

            Room = SepRoomForHolders(FIELD_OFFSET(TOKEN_GROUPS, Groups),
                                     Count,
                                     Capabilities);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            Answer->GroupCount = Count;
            SepAnswerWithHolders(Answer->Groups,
                                 Count,
                                 Capabilities,
                                 (PUCHAR)Answer->Groups +
                                     Count * sizeof(SID_AND_ATTRIBUTES), Buffer, Placed);
            break;
        }

        case TokenPrivileges:
        {
            PTOKEN_PRIVILEGES Answer = Buffer;

            Room = FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges) +
                   Token->PrivilegeCount * (ULONG)sizeof(LUID_AND_ATTRIBUTES);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            Answer->PrivilegeCount = Token->PrivilegeCount;
            RtlCopyMemory(Answer->Privileges,
                          Token->Privileges,
                          Token->PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES));
            break;
        }

        case TokenOwner:
            *Needed = SepAnswerWithOneHolder(
                Buffer,
                Length,
                Placed,
                Token->UserAndGroups[Token->DefaultOwnerIndex].Sid,
                &Status);
            break;

        case TokenPrimaryGroup:
            *Needed = SepAnswerWithOneHolder(Buffer,
                                             Length,
                                             Placed,
                                             Token->PrimaryGroup,
                                             &Status);
            break;

        case TokenAppContainerSid:
        {
            PSEP_LOWBOX_INFO Box = Token->LowBoxInfo;

            *Needed = SepAnswerWithOneHolder(Buffer,
                                             Length,
                                             Placed,
                                             (Box != NULL) ? Box->PackageSid : NULL,
                                             &Status);
            break;
        }

        case TokenLogonSid:
        {
            PTOKEN_GROUPS Answer = Buffer;
            ULONG i;

            /* The holder a logon is known by is the one the logon marked */
            for (i = 0; i < Token->UserAndGroupCount; i++)
            {
                if (Token->UserAndGroups[i].Attributes & SE_GROUP_LOGON_ID) break;
            }

            if (i == Token->UserAndGroupCount)
                return STATUS_NOT_FOUND;

            Room = SepRoomForHolders(FIELD_OFFSET(TOKEN_GROUPS, Groups),
                                     1,
                                     &Token->UserAndGroups[i]);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            Answer->GroupCount = 1;
            SepAnswerWithHolders(Answer->Groups,
                                 1,
                                 &Token->UserAndGroups[i],
                                 (PUCHAR)Answer->Groups +
                                     sizeof(SID_AND_ATTRIBUTES), Buffer, Placed);
            break;
        }

        case TokenIntegrityLevel:
        {
            PTOKEN_MANDATORY_LABEL Answer = Buffer;
            PSID Label = NULL;

            if (Token->IntegrityLevelIndex != MAXULONG)
                Label = Token->UserAndGroups[Token->IntegrityLevelIndex].Sid;

            Room = (ULONG)sizeof(TOKEN_MANDATORY_LABEL) +
                   ((Label != NULL) ? RtlLengthSid(Label) : 0);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            if (Label == NULL)
            {
                Answer->Label.Sid = NULL;
                Answer->Label.Attributes = 0;
                break;
            }

            Answer->Label.Attributes =
                Token->UserAndGroups[Token->IntegrityLevelIndex].Attributes;
            RtlCopyMemory((PUCHAR)Buffer + sizeof(TOKEN_MANDATORY_LABEL),
                          Label,
                          RtlLengthSid(Label));
            Answer->Label.Sid = SepPlaced(Buffer,
                                          Placed,
                                          (PUCHAR)Buffer + sizeof(TOKEN_MANDATORY_LABEL));
            break;
        }

        case TokenDefaultDacl:
        {
            PTOKEN_DEFAULT_DACL Answer = Buffer;

            Room = (ULONG)sizeof(TOKEN_DEFAULT_DACL) +
                   ((Token->DefaultDacl != NULL) ? Token->DefaultDacl->AclSize : 0);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            if (Token->DefaultDacl == NULL)
            {
                Answer->DefaultDacl = NULL;
                break;
            }

            RtlCopyMemory((PUCHAR)Buffer + sizeof(TOKEN_DEFAULT_DACL),
                          Token->DefaultDacl,
                          Token->DefaultDacl->AclSize);
            Answer->DefaultDacl = SepPlaced(Buffer,
                                            Placed,
                                            (PUCHAR)Buffer + sizeof(TOKEN_DEFAULT_DACL));
            break;
        }

        case TokenGroupsAndPrivileges:
        {
            PTOKEN_GROUPS_AND_PRIVILEGES Answer = Buffer;
            ULONG Groups = Token->UserAndGroupCount - 1;
            PSID_AND_ATTRIBUTES Headers;
            PUCHAR Bodies;

            Room = (ULONG)sizeof(TOKEN_GROUPS_AND_PRIVILEGES);
            Room += RtlLengthSid(Token->UserAndGroups[0].Sid);
            Room += Groups * (ULONG)sizeof(SID_AND_ATTRIBUTES);
            Room += SepRoomForHolders(0, Groups, &Token->UserAndGroups[1]);
            Room += SepRoomForHolders(0,
                                      Token->RestrictedSidCount,
                                      Token->RestrictedSids);
            Room += Token->PrivilegeCount * (ULONG)sizeof(LUID_AND_ATTRIBUTES);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            RtlZeroMemory(Answer, sizeof(*Answer));
            Bodies = (PUCHAR)Buffer + sizeof(TOKEN_GROUPS_AND_PRIVILEGES);

            Answer->SidCount = Groups;
            Headers = (PSID_AND_ATTRIBUTES)Bodies;
            Answer->Sids = SepPlaced(Buffer, Placed, Headers);
            Bodies += Groups * sizeof(SID_AND_ATTRIBUTES);
            Bodies = SepAnswerWithHolders(Headers,
                                          Groups,
                                          &Token->UserAndGroups[1],
                                          Bodies, Buffer, Placed);
            Answer->SidLength = (ULONG)(Bodies - (PUCHAR)Headers);

            Answer->RestrictedSidCount = Token->RestrictedSidCount;
            if (Token->RestrictedSidCount != 0)
            {
                Headers = (PSID_AND_ATTRIBUTES)Bodies;
                Answer->RestrictedSids = SepPlaced(Buffer, Placed, Headers);
                Bodies += Token->RestrictedSidCount * sizeof(SID_AND_ATTRIBUTES);
                Bodies = SepAnswerWithHolders(Headers,
                                              Token->RestrictedSidCount,
                                              Token->RestrictedSids,
                                              Bodies, Buffer, Placed);
                Answer->RestrictedSidLength =
                    (ULONG)(Bodies - (PUCHAR)Headers);
            }

            Answer->PrivilegeCount = Token->PrivilegeCount;
            if (Token->PrivilegeCount != 0)
            {
                RtlCopyMemory(Bodies,
                              Token->Privileges,
                              Token->PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES));
                Answer->Privileges = SepPlaced(Buffer, Placed, Bodies);
                Answer->PrivilegeLength =
                    Token->PrivilegeCount * (ULONG)sizeof(LUID_AND_ATTRIBUTES);
            }

            Answer->AuthenticationId = Token->AuthenticationId;
            break;
        }

        case TokenStatistics:
        {
            PTOKEN_STATISTICS Answer = Buffer;

            Answer->TokenId = Token->TokenId;
            Answer->AuthenticationId = Token->AuthenticationId;
            Answer->ExpirationTime = Token->ExpirationTime;
            Answer->TokenType = Token->TokenType;
            Answer->ImpersonationLevel = Token->ImpersonationLevel;
            Answer->DynamicCharged = Token->DynamicCharged;
            Answer->DynamicAvailable = Token->DynamicAvailable;
            Answer->GroupCount = Token->UserAndGroupCount - 1;
            Answer->PrivilegeCount = Token->PrivilegeCount;
            Answer->ModifiedId = Token->ModifiedId;
            break;
        }

        case TokenSource:
            RtlCopyMemory(Buffer, &Token->TokenSource, sizeof(TOKEN_SOURCE));
            break;

        case TokenType:
            *(PTOKEN_TYPE)Buffer = Token->TokenType;
            break;

        case TokenImpersonationLevel:
            if (Token->TokenType != TokenImpersonation)
                return STATUS_INVALID_INFO_CLASS;

            *(PSECURITY_IMPERSONATION_LEVEL)Buffer = Token->ImpersonationLevel;
            break;

        case TokenSessionId:
            *(PULONG)Buffer = Token->SessionId;
            break;

        case TokenSandBoxInert:
            *(PULONG)Buffer = (Token->TokenFlags & TOKEN_SANDBOX_INERT) ? 1 : 0;
            break;

        case TokenHasRestrictions:
            *(PULONG)Buffer = (Token->TokenFlags & TOKEN_IS_FILTERED) ? 1 : 0;
            break;

        case TokenIsRestricted:
            *(PULONG)Buffer = (Token->TokenFlags & TOKEN_IS_RESTRICTED) ? 1 : 0;
            break;

        case TokenVirtualizationAllowed:
            *(PULONG)Buffer =
                (Token->TokenFlags & TOKEN_VIRTUALIZE_ALLOWED) ? 1 : 0;
            break;

        case TokenVirtualizationEnabled:
            *(PULONG)Buffer =
                (Token->TokenFlags & TOKEN_VIRTUALIZE_ENABLED) ? 1 : 0;
            break;

        case TokenUIAccess:
            *(PULONG)Buffer = (Token->TokenFlags & TOKEN_UIACCESS) ? 1 : 0;
            break;

        case TokenIsAppContainer:
            *(PULONG)Buffer = (Token->TokenFlags & TOKEN_LOWBOX) ? 1 : 0;
            break;

        case TokenAppContainerNumber:
        {
            PSEP_LOWBOX_INFO Box = Token->LowBoxInfo;

            *(PULONG)Buffer = (Box != NULL) ? Box->LowBoxNumber : 0;
            break;
        }

        case TokenIsSandboxed:
            /* TODO: what else makes Windows 11 call a token sandboxed is not known; an inert one answers yes */
            *(PULONG)Buffer = (Token->TokenFlags & (TOKEN_SANDBOX_INERT | TOKEN_LOWBOX)) ? 1 : 0;
            break;

        case TokenUserClaimAttributes:
        case TokenDeviceClaimAttributes:
        case TokenSingletonAttributes:
            /* TODO: claims are not kept in tokens, so every token answers with none */
            RtlZeroMemory(Buffer, sizeof(CLAIM_SECURITY_ATTRIBUTES_INFORMATION));
            ((PCLAIM_SECURITY_ATTRIBUTES_INFORMATION)Buffer)->Version = CLAIM_SECURITY_ATTRIBUTES_INFORMATION_VERSION;
            break;

        case TokenDeviceGroups:
            /* TODO: device groups are not kept in tokens, so every token answers with none */
            RtlZeroMemory(Buffer, sizeof(TOKEN_GROUPS));
            break;

        case TokenProcessTrustLevel:
            /* TODO: protected process trust levels are not kept in tokens, so no token has one */
            *(PSID *)Buffer = NULL;
            break;

        case TokenPrivateNameSpace:
        case TokenIsAppSilo:
            *(PULONG)Buffer = 0;
            break;

        case TokenSecurityAttributes:
            return SepAnswerSecurityAttributes(Token, NULL, 0, Buffer, Length, Placed, Needed);

        case TokenMandatoryPolicy:
            ((PTOKEN_MANDATORY_POLICY)Buffer)->Policy = Token->MandatoryPolicy;
            break;

        case TokenOrigin:
            ((PTOKEN_ORIGIN)Buffer)->OriginatingLogonSession =
                Token->OriginatingLogonSession;
            break;

        case TokenElevationType:
            /* TODO: a token is never one of a pair, so it stands on its own */
            *(PULONG)Buffer = 1;
            break;

        case TokenElevation:
            ((PTOKEN_ELEVATION)Buffer)->TokenIsElevated =
                SeTokenIsAdmin(Token) ? 1 : 0;
            break;

        case TokenLinkedToken:
            /* TODO: no token is linked to another, none being made in pairs; an unlinked token's logon session has no buddy */
            ((PTOKEN_LINKED_TOKEN)Buffer)->LinkedToken = NULL;
            return STATUS_NO_SUCH_LOGON_SESSION;

        case TokenAuditPolicy:
            /* TODO: what a token has audited is not kept */
            *Needed = 0;
            return STATUS_NOT_IMPLEMENTED;

        case TokenBnoIsolation:
        {
            PTOKEN_BNO_ISOLATION_INFORMATION Answer = Buffer;

            Room = (ULONG)sizeof(*Answer);
            if (Token->BnoIsolationPrefix.Length != 0)
                Room += Token->BnoIsolationPrefix.Length + (ULONG)sizeof(WCHAR);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            RtlZeroMemory(Buffer, Room);

            if (Token->BnoIsolationPrefix.Length == 0)
            {
                Answer->IsolationEnabled = FALSE;
                break;
            }

            Answer->IsolationEnabled = TRUE;
            RtlCopyMemory((PUCHAR)Buffer + sizeof(*Answer),
                          Token->BnoIsolationPrefix.Buffer,
                          Token->BnoIsolationPrefix.Length);
            Answer->IsolationPrefix = SepPlaced(Buffer, Placed, (PUCHAR)Buffer + sizeof(*Answer));
            break;
        }

        case TokenAccessInformation:
        {
            PTOKEN_ACCESS_INFORMATION Answer = Buffer;
            PSEP_LOWBOX_INFO Box = Token->LowBoxInfo;
            ULONG CapabilityCount = (Box != NULL) ? Box->CapabilityCount : 0;
            PSID_AND_ATTRIBUTES Capabilities = (Box != NULL) ? Box->Capabilities : NULL;
            PSID Package = (Box != NULL) ? Box->PackageSid : NULL;
            ULONG PrivilegeRoom = FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges) +
                                  Token->PrivilegeCount * (ULONG)sizeof(LUID_AND_ATTRIBUTES);
            PSID_AND_ATTRIBUTES_HASH Hashes;
            PSID_AND_ATTRIBUTES Headers;
            PTOKEN_PRIVILEGES Privileges;
            PUCHAR Bodies;

            Room = (ULONG)sizeof(TOKEN_ACCESS_INFORMATION) + 3 * (ULONG)sizeof(SID_AND_ATTRIBUTES_HASH);
            Room = SepRoomForHolders(Room, Token->UserAndGroupCount, Token->UserAndGroups);
            Room = SepRoomForHolders(Room, Token->RestrictedSidCount, Token->RestrictedSids);
            Room = SepRoomForHolders(Room, CapabilityCount, Capabilities);
            Room += PrivilegeRoom;
            if (Package != NULL) Room += RtlLengthSid(Package);
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            RtlZeroMemory(Buffer, Room);
            Hashes = (PSID_AND_ATTRIBUTES_HASH)(Answer + 1);
            Headers = (PSID_AND_ATTRIBUTES)(Hashes + 3);
            Privileges = (PTOKEN_PRIVILEGES)(Headers + Token->UserAndGroupCount +
                                             Token->RestrictedSidCount + CapabilityCount);
            Bodies = (PUCHAR)Privileges + PrivilegeRoom;

            /* FIXME: the hash buckets of each set are left empty, so a lookup through them finds nothing */
            Hashes[0].SidCount = Token->UserAndGroupCount;
            Hashes[0].SidAttr = SepPlaced(Buffer, Placed, Headers);
            Bodies = SepAnswerWithHolders(Headers, Token->UserAndGroupCount, Token->UserAndGroups,
                                          Bodies, Buffer, Placed);
            Headers += Token->UserAndGroupCount;

            Hashes[1].SidCount = Token->RestrictedSidCount;
            Hashes[1].SidAttr = (Token->RestrictedSidCount != 0) ? SepPlaced(Buffer, Placed, Headers) : NULL;
            Bodies = SepAnswerWithHolders(Headers, Token->RestrictedSidCount, Token->RestrictedSids,
                                          Bodies, Buffer, Placed);
            Headers += Token->RestrictedSidCount;

            Hashes[2].SidCount = CapabilityCount;
            Hashes[2].SidAttr = (CapabilityCount != 0) ? SepPlaced(Buffer, Placed, Headers) : NULL;
            Bodies = SepAnswerWithHolders(Headers, CapabilityCount, Capabilities, Bodies, Buffer, Placed);

            Privileges->PrivilegeCount = Token->PrivilegeCount;
            RtlCopyMemory(Privileges->Privileges,
                          Token->Privileges,
                          Token->PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES));

            if (Package != NULL)
            {
                RtlCopyMemory(Bodies, Package, RtlLengthSid(Package));
                Answer->PackageSid = SepPlaced(Buffer, Placed, Bodies);
                Bodies += RtlLengthSid(Package);
            }
            ASSERT(Bodies == (PUCHAR)Buffer + Room);

            Answer->SidHash = SepPlaced(Buffer, Placed, &Hashes[0]);
            Answer->RestrictedSidHash = SepPlaced(Buffer, Placed, &Hashes[1]);
            Answer->CapabilitiesHash = SepPlaced(Buffer, Placed, &Hashes[2]);
            Answer->Privileges = SepPlaced(Buffer, Placed, Privileges);
            Answer->AuthenticationId = Token->AuthenticationId;
            Answer->TokenType = Token->TokenType;
            Answer->ImpersonationLevel = Token->ImpersonationLevel;
            Answer->MandatoryPolicy.Policy = Token->MandatoryPolicy;
            Answer->Flags = Token->TokenFlags;
            Answer->AppContainerNumber = (Box != NULL) ? Box->LowBoxNumber : 0;
            /* TODO: protected process trust levels and opaque security attributes are not handed out here */
            Answer->TrustLevelSid = NULL;
            Answer->SecurityAttributes = NULL;
            break;
        }

        case TokenLoggingInformation:
        {
            PTOKEN_LOGGING_INFORMATION Answer = Buffer;
            PSEP_LOWBOX_INFO Box = Token->LowBoxInfo;
            ULONG GroupCount;
            ULONG UserRoom;
            ULONG GroupRoom;
            PSID_AND_ATTRIBUTES Groups;
            PUCHAR Bodies;

            ASSERT(Token->UserAndGroupCount != 0);
            GroupCount = Token->UserAndGroupCount - 1;
            UserRoom = RtlLengthSid(Token->UserAndGroups[0].Sid);
            GroupRoom = SepRoomForHolders(0, GroupCount, &Token->UserAndGroups[1]);
            Room = (ULONG)sizeof(TOKEN_LOGGING_INFORMATION) + GroupRoom + UserRoom;
            *Needed = Room;

            if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;

            RtlZeroMemory(Buffer, Room);
            Groups = (PSID_AND_ATTRIBUTES)(Answer + 1);
            Bodies = (PUCHAR)(Groups + GroupCount);

            RtlCopyMemory(Bodies, Token->UserAndGroups[0].Sid, UserRoom);
            Answer->User.Sid = SepPlaced(Buffer, Placed, Bodies);
            Answer->User.Attributes = Token->UserAndGroups[0].Attributes;
            Bodies += UserRoom;

            Bodies = SepAnswerWithHolders(Groups, GroupCount, &Token->UserAndGroups[1], Bodies, Buffer, Placed);
            ASSERT(Bodies == (PUCHAR)Buffer + Room);

            Answer->TokenType = Token->TokenType;
            Answer->TokenElevation.TokenIsElevated = SeTokenIsAdmin(Token) ? 1 : 0;
            /* TODO: a token is never one of a pair, so it stands on its own */
            Answer->TokenElevationType = TokenElevationTypeDefault;
            Answer->ImpersonationLevel = Token->ImpersonationLevel;
            if (Token->IntegrityLevelIndex != MAXULONG)
            {
                PSID Label = Token->UserAndGroups[Token->IntegrityLevelIndex].Sid;

                Answer->IntegrityLevel = *RtlSubAuthoritySid(Label, *RtlSubAuthorityCountSid(Label) - 1);
            }
            /* TODO: protected process trust levels are not kept in tokens, so no token has one */
            Answer->TrustLevelSid = NULL;
            Answer->SessionId = Token->SessionId;
            Answer->AppContainerNumber = (Box != NULL) ? Box->LowBoxNumber : 0;
            Answer->AuthenticationId = Token->AuthenticationId;
            Answer->GroupCount = GroupCount;
            Answer->GroupsLength = GroupRoom;
            Answer->Groups = (GroupCount != 0) ? SepPlaced(Buffer, Placed, Groups) : NULL;
            break;
        }

        default:
            return STATUS_INVALID_INFO_CLASS;
    }

    return Status;
}

/* PUBLIC FUNCTIONS ***********************************************************/

TOKEN_TYPE
NTAPI
SeTokenType(
    _In_ PACCESS_TOKEN Token)
{
    return ((PTOKEN)Token)->TokenType;
}

SECURITY_IMPERSONATION_LEVEL
NTAPI
SeTokenImpersonationLevel(
    _In_ PACCESS_TOKEN Token)
{
    return ((PTOKEN)Token)->ImpersonationLevel;
}

BOOLEAN
NTAPI
SeTokenIsRestricted(
    _In_ PACCESS_TOKEN Token)
{
    return (((PTOKEN)Token)->TokenFlags & TOKEN_IS_RESTRICTED) != 0;
}

BOOLEAN
NTAPI
SeTokenIsWriteRestricted(
    _In_ PACCESS_TOKEN Token)
{
    return (((PTOKEN)Token)->TokenFlags & TOKEN_WRITE_RESTRICTED) != 0;
}

BOOLEAN
NTAPI
SeTokenIsInert(
    _In_ PTOKEN Token)
{
    return (Token->TokenFlags & TOKEN_SANDBOX_INERT) != 0;
}

/* Whether the token speaks for somebody who may administer the system */
BOOLEAN
NTAPI
SeTokenIsAdmin(
    _In_ PACCESS_TOKEN _Token)
{
    PTOKEN Token = _Token;
    ULONG i;

    for (i = 0; i < Token->UserAndGroupCount; i++)
    {
        if (Token->UserAndGroups[i].Sid == NULL) continue;
        if (!RtlEqualSid(Token->UserAndGroups[i].Sid, SeAliasAdminsSid)) continue;

        /* A holder that is only counted against grants nothing */
        if (Token->UserAndGroups[i].Attributes & SE_GROUP_USE_FOR_DENY_ONLY)
            return FALSE;

        return (Token->UserAndGroups[i].Attributes & SE_GROUP_ENABLED) != 0;
    }

    return FALSE;
}

NTSTATUS
NTAPI
SeQueryAuthenticationIdToken(
    _In_ PACCESS_TOKEN Token,
    _Out_ PLUID AuthenticationId)
{
    *AuthenticationId = ((PTOKEN)Token)->AuthenticationId;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
SeQuerySessionIdToken(
    _In_ PACCESS_TOKEN Token,
    _Out_ PULONG SessionId)
{
    PTOKEN Real = Token;

    SepAcquireTokenLockShared(Real);
    *SessionId = Real->SessionId;
    SepReleaseTokenLock(Real);

    return STATUS_SUCCESS;
}

/* What a token is known by, so that two of them can be told apart */
VOID
NTAPI
SeGetTokenControlInformation(
    _In_ PACCESS_TOKEN _Token,
    _Out_ PTOKEN_CONTROL TokenControl)
{
    PTOKEN Token = _Token;

    SepAcquireTokenLockShared(Token);

    TokenControl->TokenId = Token->TokenId;
    TokenControl->AuthenticationId = Token->AuthenticationId;
    TokenControl->ModifiedId = Token->ModifiedId;
    TokenControl->TokenSource = Token->TokenSource;

    SepReleaseTokenLock(Token);
}

BOOLEAN
NTAPI
SeSecurityAttributePresent(
    _In_ PACCESS_TOKEN Token,
    _In_ PUNICODE_STRING AttributeName,
    _In_ ULONG SidSet)
{
    UNREFERENCED_PARAMETER(Token);
    UNREFERENCED_PARAMETER(AttributeName);
    UNREFERENCED_PARAMETER(SidSet);

    /* TODO: a token carries no attributes of its own to be asked about */
    return FALSE;
}

/* How SeQueryInformationToken hands each class back: in pool, or the value itself where the pointer would go */
typedef enum _SEP_KERNEL_ANSWER
{
    SepKernelAnswerRefused,
    SepKernelAnswerPool,
    SepKernelAnswerByte,
    SepKernelAnswerUlong
} SEP_KERNEL_ANSWER;

static
SEP_KERNEL_ANSWER
SepKernelAnswerForm(
    _In_ TOKEN_INFORMATION_CLASS Class)
{
    switch (Class)
    {
        case TokenUser:
        case TokenGroups:
        case TokenPrivileges:
        case TokenOwner:
        case TokenPrimaryGroup:
        case TokenDefaultDacl:
        case TokenSource:
        case TokenType:
        case TokenStatistics:
        case TokenGroupsAndPrivileges:
        case TokenElevationType:
        case TokenElevation:
        case TokenAccessInformation:
        case TokenCapabilities:
        case TokenAppContainerSid:
        case TokenUserClaimAttributes:
        case TokenDeviceClaimAttributes:
        case TokenDeviceGroups:
        case TokenProcessTrustLevel:
        case TokenBnoIsolation:
        case TokenLoggingInformation:
            return SepKernelAnswerPool;

        case TokenHasRestrictions:
        case TokenIsSandboxed:
            return SepKernelAnswerByte;

        case TokenSessionId:
        case TokenVirtualizationAllowed:
        case TokenVirtualizationEnabled:
        case TokenIntegrityLevel:
        case TokenUIAccess:
        case TokenIsAppContainer:
        case TokenAppContainerNumber:
        case TokenPrivateNameSpace:
        case TokenIsLessPrivilegedAppContainer:
        case TokenIsAppSilo:
            return SepKernelAnswerUlong;

        default:
            return SepKernelAnswerRefused;
    }
}

/*
 * Reads one thing out of a token into room the kernel takes for the caller,
 * which is how a driver asks without having to measure first. A flag or a
 * number comes back in place of the pointer, as wide as the class says.
 */
NTSTATUS
NTAPI
SeQueryInformationToken(
    _In_ PACCESS_TOKEN Token,
    _In_ TOKEN_INFORMATION_CLASS TokenInformationClass,
    _Outptr_result_buffer_(_Inexpressible_(token-dependent)) PVOID *TokenInformation)
{
    SEP_KERNEL_ANSWER Form;
    PTOKEN Real = Token;
    PVOID Answer;
    ULONG Needed = 0;
    ULONG Value;
    NTSTATUS Status;
    PSID Label;

    PAGED_CODE();
    ASSERT(Token != NULL);
    ASSERT(TokenInformation != NULL);

    Form = SepKernelAnswerForm(TokenInformationClass);
    if (Form == SepKernelAnswerRefused)
        return STATUS_INVALID_INFO_CLASS;

    /* The system call does not answer this one */
    if (TokenInformationClass == TokenIsLessPrivilegedAppContainer)
    {
        /* TODO: an app container token's less privileged marker is not kept, so every token answers no */
        *(PULONG)TokenInformation = 0;
        return STATUS_SUCCESS;
    }

    SepAcquireTokenLockShared(Real);

    Status = SepAnswerAboutToken(Real,
                                 TokenInformationClass,
                                 NULL,
                                 0,
                                 0,
                                 &Needed);
    if (Status != STATUS_BUFFER_TOO_SMALL && !NT_SUCCESS(Status))
    {
        SepReleaseTokenLock(Real);
        return Status;
    }
    ASSERT(Needed != 0);

    Answer = ExAllocatePoolWithTag(PagedPool, Needed, TAG_SE);
    if (Answer == NULL)
    {
        SepReleaseTokenLock(Real);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = SepAnswerAboutToken(Real,
                                 TokenInformationClass,
                                 Answer,
                                 Needed,
                                 (ULONG_PTR)Answer,
                                 &Needed);

    SepReleaseTokenLock(Real);

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Answer, TAG_SE);
        return Status;
    }

    if (Form == SepKernelAnswerPool)
    {
        *TokenInformation = Answer;
        return STATUS_SUCCESS;
    }

    if (TokenInformationClass == TokenIntegrityLevel)
    {
        Label = ((PTOKEN_MANDATORY_LABEL)Answer)->Label.Sid;
        Value = *RtlSubAuthoritySid(Label, *RtlSubAuthorityCountSid(Label) - 1);
    }
    else
    {
        ASSERT(Needed >= sizeof(ULONG));
        Value = *(PULONG)Answer;
    }
    ExFreePoolWithTag(Answer, TAG_SE);

    if (Form == SepKernelAnswerByte)
        *(PUCHAR)TokenInformation = (UCHAR)Value;
    else
        *(PULONG)TokenInformation = Value;
    return STATUS_SUCCESS;
}

/* SYSTEM CALLS ***************************************************************/

__kernel_entry
NTSTATUS
NTAPI
NtQueryInformationToken(
    _In_ HANDLE TokenHandle,
    _In_ TOKEN_INFORMATION_CLASS TokenInformationClass,
    _Out_writes_bytes_to_opt_(TokenInformationLength, *ReturnLength) PVOID TokenInformation,
    _In_ ULONG TokenInformationLength,
    _Out_ PULONG ReturnLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    const SEP_TOKEN_QUESTION *Question;
    PTOKEN Token;
    PVOID Room = NULL;
    ULONG Needed = 0;
    NTSTATUS Status;

    PAGED_CODE();

    /* The logging form is answered to the kernel only */
    if (TokenInformationClass == TokenLoggingInformation)
        return STATUS_INVALID_INFO_CLASS;

    Question = SepFindTokenQuestion(TokenInformationClass);
    if (Question == NULL || Question->ToAsk == 0)
        return STATUS_INVALID_INFO_CLASS;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            if (TokenInformationLength != 0)
            {
                ProbeForWrite(TokenInformation,
                              TokenInformationLength,
                              sizeof(ULONG));
            }

            ProbeForWriteUlong(ReturnLength);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = SepReferenceTokenToQuery(TokenHandle,
                                      Question->ToAsk,
                                      PreviousMode,
                                      &Token);
    if (!NT_SUCCESS(Status)) return Status;

    /*
     * The answer is built where it cannot fault, because a token may not be
     * held while the caller's own memory is written to.
     */
    if (TokenInformationLength != 0)
    {
        Room = ExAllocatePoolWithTag(PagedPool, TokenInformationLength, TAG_SE);
        if (Room == NULL)
        {
            ObDereferenceObject(Token);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }

    SepAcquireTokenLockShared(Token);

    Status = SepAnswerAboutToken(Token,
                                 TokenInformationClass,
                                 Room,
                                 TokenInformationLength,
                                 (ULONG_PTR)TokenInformation,
                                 &Needed);

    SepReleaseTokenLock(Token);
    ObDereferenceObject(Token);

    _SEH2_TRY
    {
        if (Status != STATUS_NOT_FOUND)
            *ReturnLength = Needed;

        if (NT_SUCCESS(Status) && Room != NULL)
            RtlCopyMemory(TokenInformation, Room, Needed);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Room != NULL) ExFreePoolWithTag(Room, TAG_SE);

    return Status;
}

NTSTATUS
NTAPI
NtQuerySecurityAttributesToken(
    _In_ HANDLE TokenHandle,
    _In_reads_opt_(NumberOfAttributes) PUNICODE_STRING Attributes,
    _In_ ULONG NumberOfAttributes,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PUNICODE_STRING Names = NULL;
    PTOKEN Token;
    PVOID Room = NULL;
    ULONG Needed = 0;
    ULONG Captured = 0;
    ULONG i;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (NumberOfAttributes != 0 && Attributes == NULL)
        return STATUS_INVALID_PARAMETER;
    if (NumberOfAttributes > MAXULONG / sizeof(UNICODE_STRING))
        return STATUS_INVALID_PARAMETER;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            if (Length != 0) ProbeForWrite(Buffer, Length, sizeof(ULONG));
            ProbeForWriteUlong(ReturnLength);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    if (NumberOfAttributes != 0)
    {
        Names = ExAllocatePoolZero(PagedPool, NumberOfAttributes * sizeof(UNICODE_STRING), TAG_SE);
        if (Names == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        for (Captured = 0; Captured < NumberOfAttributes; Captured++)
        {
            Status = ProbeAndCaptureUnicodeString(&Names[Captured], PreviousMode, &Attributes[Captured]);
            if (!NT_SUCCESS(Status)) break;
        }
    }

    if (NT_SUCCESS(Status))
        Status = SepReferenceTokenToQuery(TokenHandle, TOKEN_QUERY, PreviousMode, &Token);

    if (NT_SUCCESS(Status))
    {
        /* The answer is built where it cannot fault, as the token is not held while the caller's memory is written */
        if (Length != 0)
        {
            Room = ExAllocatePoolWithTag(PagedPool, Length, TAG_SE);
            if (Room == NULL) Status = STATUS_INSUFFICIENT_RESOURCES;
        }

        if (NT_SUCCESS(Status))
        {
            SepAcquireTokenLockShared(Token);
            Status = SepAnswerSecurityAttributes(Token,
                                                 Names,
                                                 NumberOfAttributes,
                                                 Room,
                                                 Length,
                                                 (ULONG_PTR)Buffer,
                                                 &Needed);
            SepReleaseTokenLock(Token);
            ASSERT(!NT_SUCCESS(Status) || Needed <= Length);

            _SEH2_TRY
            {
                *ReturnLength = Needed;
                if (NT_SUCCESS(Status) && Room != NULL)
                    RtlCopyMemory(Buffer, Room, Needed);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }

        if (Room != NULL) ExFreePoolWithTag(Room, TAG_SE);
        ObDereferenceObject(Token);
    }

    for (i = 0; i < Captured; i++)
        ReleaseCapturedUnicodeString(&Names[i], PreviousMode);
    if (Names != NULL) ExFreePoolWithTag(Names, TAG_SE);

    return Status;
}

/*
 * Changes one of the few things about a token that may be changed once it
 * exists. What a token says about who it speaks for never can.
 */
static
NTSTATUS
SepCaptureTokenInformationPointers(
    _In_ TOKEN_INFORMATION_CLASS TokenInformationClass,
    _Inout_opt_ PVOID Given,
    _In_ ULONG Length,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PSID *CapturedSid,
    _Out_ PACL *CapturedAcl)
{
    PSID *SidField = NULL;
    PACL *AclField = NULL;
    NTSTATUS Status;

    *CapturedSid = NULL;
    *CapturedAcl = NULL;

    switch (TokenInformationClass)
    {
        case TokenOwner:
            if (Given == NULL || Length < sizeof(TOKEN_OWNER)) return STATUS_INFO_LENGTH_MISMATCH;
            SidField = &((PTOKEN_OWNER)Given)->Owner;
            break;

        case TokenPrimaryGroup:
            if (Given == NULL || Length < sizeof(TOKEN_PRIMARY_GROUP)) return STATUS_INFO_LENGTH_MISMATCH;
            SidField = &((PTOKEN_PRIMARY_GROUP)Given)->PrimaryGroup;
            break;

        case TokenIntegrityLevel:
            if (Given == NULL || Length < sizeof(TOKEN_MANDATORY_LABEL)) return STATUS_INFO_LENGTH_MISMATCH;
            SidField = &((PTOKEN_MANDATORY_LABEL)Given)->Label.Sid;
            break;

        case TokenDefaultDacl:
            if (Given == NULL || Length < sizeof(TOKEN_DEFAULT_DACL)) return STATUS_INFO_LENGTH_MISMATCH;
            AclField = &((PTOKEN_DEFAULT_DACL)Given)->DefaultDacl;
            break;

        default:
            return STATUS_SUCCESS;
    }

    if (SidField != NULL)
    {
        Status = SepCaptureSid(*SidField, PreviousMode, PagedPool, FALSE, CapturedSid);
        if (!NT_SUCCESS(Status)) return Status;
        *SidField = *CapturedSid;
    }

    if (AclField != NULL && *AclField != NULL)
    {
        Status = SepCaptureAcl(*AclField, PreviousMode, PagedPool, FALSE, CapturedAcl);
        if (!NT_SUCCESS(Status)) return Status;
        *AclField = *CapturedAcl;
    }

    return STATUS_SUCCESS;
}

static
VOID
SepReleaseTokenInformationPointers(
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_opt_ PSID CapturedSid,
    _In_opt_ PACL CapturedAcl)
{
    if (CapturedSid != NULL) SepReleaseSid(CapturedSid, PreviousMode, FALSE);
    if (CapturedAcl != NULL) SepReleaseAcl(CapturedAcl, PreviousMode, FALSE);
}

__kernel_entry
NTSTATUS
NTAPI
NtSetInformationToken(
    _In_ HANDLE TokenHandle,
    _In_ TOKEN_INFORMATION_CLASS TokenInformationClass,
    _In_reads_bytes_(TokenInformationLength) PVOID TokenInformation,
    _In_ ULONG TokenInformationLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    const SEP_TOKEN_QUESTION *Question;
    PTOKEN Token;
    PVOID Given = NULL;
    PSID Named = NULL;
    PACL Dacl = NULL;
    PSID CapturedSid = NULL;
    PACL CapturedAcl = NULL;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();

    Question = SepFindTokenQuestion(TokenInformationClass);
    if (Question == NULL || Question->ToChange == 0)
        return STATUS_INVALID_INFO_CLASS;

    if (Question->Fixed != SEP_VARIES && TokenInformationLength < Question->Fixed)
        return STATUS_INFO_LENGTH_MISMATCH;

    /* What the caller says is copied before the token is held */
    if (TokenInformationLength != 0)
    {
        Given = ExAllocatePoolWithTag(PagedPool, TokenInformationLength, TAG_SE);
        if (Given == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        _SEH2_TRY
        {
            if (PreviousMode != KernelMode)
            {
                ProbeForRead(TokenInformation,
                             TokenInformationLength,
                             sizeof(ULONG));
            }

            RtlCopyMemory(Given, TokenInformation, TokenInformationLength);
            Status = STATUS_SUCCESS;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Given, TAG_SE);
            return Status;
        }
    }

    Status = ObReferenceObjectByHandle(TokenHandle,
                                       Question->ToChange,
                                       SeTokenObjectType,
                                       PreviousMode,
                                       (PVOID *)&Token,
                                       NULL);
    if (!NT_SUCCESS(Status))
    {
        if (Given != NULL) ExFreePoolWithTag(Given, TAG_SE);
        return Status;
    }

    /* The SID or ACL the record points at is still in the caller's memory */
    Status = SepCaptureTokenInformationPointers(TokenInformationClass,
                                                Given,
                                                TokenInformationLength,
                                                PreviousMode,
                                                &CapturedSid,
                                                &CapturedAcl);
    if (!NT_SUCCESS(Status))
    {
        SepReleaseTokenInformationPointers(PreviousMode, CapturedSid, CapturedAcl);
        ObDereferenceObject(Token);
        if (Given != NULL) ExFreePoolWithTag(Given, TAG_SE);
        return Status;
    }

    SepAcquireTokenLockExclusive(Token);
    ASSERT(ExIsResourceAcquiredExclusiveLite(Token->TokenLock));
    ASSERT(Token->UserAndGroupCount != 0);

    switch (TokenInformationClass)
    {
        case TokenOwner:
        {
            Named = ((PTOKEN_OWNER)Given)->Owner;
            Status = STATUS_INVALID_OWNER;
            ASSERT(Token->DefaultOwnerIndex < Token->UserAndGroupCount);

            /* Only somebody the token already speaks for may own what it makes */
            for (i = 0; Named != NULL && i < Token->UserAndGroupCount; i++)
            {
                if (Token->UserAndGroups[i].Sid == NULL) continue;
                if (!RtlEqualSid(Token->UserAndGroups[i].Sid, Named)) continue;
                if (Token->UserAndGroups[i].Attributes & SE_GROUP_USE_FOR_DENY_ONLY)
                    continue;
                if (i != 0 && !(Token->UserAndGroups[i].Attributes & SE_GROUP_OWNER))
                    continue;

                Token->DefaultOwnerIndex = i;
                Status = STATUS_SUCCESS;
                break;
            }

            ASSERT(Token->DefaultOwnerIndex < Token->UserAndGroupCount);
            break;
        }

        case TokenPrimaryGroup:
        {
            ULONG Room;

            Named = ((PTOKEN_PRIMARY_GROUP)Given)->PrimaryGroup;
            if (Named == NULL || !RtlValidSid(Named))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            for (i = 0; i < Token->UserAndGroupCount; i++)
            {
                if (Token->UserAndGroups[i].Sid != NULL &&
                    RtlEqualSid(Token->UserAndGroups[i].Sid, Named))
                {
                    break;
                }
            }

            if (i == Token->UserAndGroupCount)
            {
                Status = STATUS_INVALID_PRIMARY_GROUP;
                break;
            }

            Room = RtlLengthSid(Named);

            Status = SepGrowChangeablePart(Token, Room);
            if (!NT_SUCCESS(Status)) break;

            RtlCopyMemory((PUCHAR)Token->DynamicPart + Token->DynamicCharged -
                              Token->DynamicAvailable,
                          Named,
                          Room);
            Token->PrimaryGroup = (PSID)((PUCHAR)Token->DynamicPart +
                                         Token->DynamicCharged -
                                         Token->DynamicAvailable);
            Token->DynamicAvailable -= Room;
            break;
        }

        case TokenDefaultDacl:
        {
            Dacl = ((PTOKEN_DEFAULT_DACL)Given)->DefaultDacl;

            if (Dacl != NULL && !RtlValidAcl(Dacl))
            {
                Status = STATUS_INVALID_ACL;
                break;
            }

            Status = SepGrowChangeablePart(Token,
                                           (Dacl != NULL) ? Dacl->AclSize : 0);
            if (!NT_SUCCESS(Status)) break;

            if (Dacl == NULL)
            {
                Token->DefaultDacl = NULL;
                break;
            }

            RtlCopyMemory((PUCHAR)Token->DynamicPart + Token->DynamicCharged -
                              Token->DynamicAvailable,
                          Dacl,
                          Dacl->AclSize);
            Token->DefaultDacl = (PACL)((PUCHAR)Token->DynamicPart +
                                        Token->DynamicCharged -
                                        Token->DynamicAvailable);
            Token->DynamicAvailable -= Dacl->AclSize;
            break;
        }

        case TokenSessionId:
            if (!SeSinglePrivilegeCheck(SeTcbPrivilege, PreviousMode))
            {
                Status = STATUS_PRIVILEGE_NOT_HELD;
                break;
            }

            if (Token->TokenInUse)
            {
                Status = STATUS_TOKEN_ALREADY_IN_USE;
                break;
            }

            Token->SessionId = *(PULONG)Given;
            break;

        case TokenSessionReference:
            if (!SeSinglePrivilegeCheck(SeTcbPrivilege, PreviousMode))
            {
                Status = STATUS_PRIVILEGE_NOT_HELD;
                break;
            }

            /* TODO: a logon is not held open on a token's behalf */
            break;

        case TokenOrigin:
            if (!SeSinglePrivilegeCheck(SeTcbPrivilege, PreviousMode))
            {
                Status = STATUS_PRIVILEGE_NOT_HELD;
                break;
            }

            Token->OriginatingLogonSession =
                ((PTOKEN_ORIGIN)Given)->OriginatingLogonSession;
            break;

        case TokenMandatoryPolicy:
            if (!SeSinglePrivilegeCheck(SeRelabelPrivilege, PreviousMode))
            {
                Status = STATUS_PRIVILEGE_NOT_HELD;
                break;
            }

            Token->MandatoryPolicy =
                ((PTOKEN_MANDATORY_POLICY)Given)->Policy;
            break;

        case TokenVirtualizationAllowed:
            if (!SeSinglePrivilegeCheck(SeTcbPrivilege, PreviousMode))
            {
                Status = STATUS_PRIVILEGE_NOT_HELD;
                break;
            }

            if (*(PULONG)Given != 0) Token->TokenFlags |= TOKEN_VIRTUALIZE_ALLOWED;
            else Token->TokenFlags &= ~TOKEN_VIRTUALIZE_ALLOWED;
            break;

        case TokenVirtualizationEnabled:
            if (*(PULONG)Given != 0) Token->TokenFlags |= TOKEN_VIRTUALIZE_ENABLED;
            else Token->TokenFlags &= ~TOKEN_VIRTUALIZE_ENABLED;
            break;

        case TokenUIAccess:
            if (!SeSinglePrivilegeCheck(SeTcbPrivilege, PreviousMode))
            {
                Status = STATUS_PRIVILEGE_NOT_HELD;
                break;
            }

            if (*(PULONG)Given != 0) Token->TokenFlags |= TOKEN_UIACCESS;
            else Token->TokenFlags &= ~TOKEN_UIACCESS;
            break;

        case TokenIntegrityLevel:
        {
            PTOKEN_MANDATORY_LABEL Label = Given;
            PSID Current;
            UCHAR Count;
            ULONG Asked;

            if (Label->Label.Sid == NULL || !RtlValidSid(Label->Label.Sid))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            if (!RtlEqualMemory(RtlIdentifierAuthoritySid(Label->Label.Sid),
                                &SeMandatoryLabelAuthority,
                                sizeof(SeMandatoryLabelAuthority)))
            {
                Status = STATUS_INVALID_LABEL;
                break;
            }

            if (Token->IntegrityLevelIndex == MAXULONG)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            ASSERT(Token->IntegrityLevelIndex < Token->UserAndGroupCount);

            Count = *RtlSubAuthorityCountSid(Label->Label.Sid);
            Asked = (Count != 0) ? *RtlSubAuthoritySid(Label->Label.Sid, Count - 1) :
                                   SECURITY_MANDATORY_UNTRUSTED_RID;

            /* Nobody may make itself more trusted than it already is */
            if (Asked > SepGetTokenIntegrityRid(Token))
            {
                Status = STATUS_PRIVILEGE_NOT_HELD;
                break;
            }

            Current = Token->UserAndGroups[Token->IntegrityLevelIndex].Sid;
            if (Count == 0 && *RtlSubAuthorityCountSid(Current) != 0)
            {
                *RtlSubAuthoritySid(Current, *RtlSubAuthorityCountSid(Current) - 1) = Asked;
                break;
            }

            Asked = RtlLengthSid(Current);
            if (Asked != RtlLengthSid(Label->Label.Sid))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            RtlCopyMemory(Current, Label->Label.Sid, Asked);
            break;
        }

        case TokenLinkedToken:
            /* TODO: tokens are not made in pairs, so none can be linked */
            Status = STATUS_NOT_IMPLEMENTED;
            break;

        case TokenAuditPolicy:
            /* TODO: what a token is to have audited is not kept */
            Status = STATUS_NOT_IMPLEMENTED;
            break;

        default:
            Status = STATUS_INVALID_INFO_CLASS;
            break;
    }

    if (NT_SUCCESS(Status)) ExAllocateLocallyUniqueId(&Token->ModifiedId);

    SepReleaseTokenLock(Token);
    ObDereferenceObject(Token);

    SepReleaseTokenInformationPointers(PreviousMode, CapturedSid, CapturedAcl);
    if (Given != NULL) ExFreePoolWithTag(Given, TAG_SE);

    return Status;
}
