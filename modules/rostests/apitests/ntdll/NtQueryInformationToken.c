/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:         Tests for the NtQueryInformationToken API
 * COPYRIGHT:       Copyright 2022 George Bișoc <george.bisoc@reactos.org>
 */

#include "precomp.h"

static
PVOID
QueryWin32TokenInformation(HANDLE Token, TOKEN_INFORMATION_CLASS Class, PULONG Length)
{
    PVOID Buffer;
    DWORD Required = 0;
    BOOL Success;

    SetLastError(ERROR_SUCCESS);
    Success = GetTokenInformation(Token, Class, NULL, 0, &Required);
    ok(!Success, "GetTokenInformation(%u) unexpectedly succeeded\n", Class);
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER,
       "GetTokenInformation(%u) error %lu\n", Class, GetLastError());
    if (Success || GetLastError() != ERROR_INSUFFICIENT_BUFFER || !Required)
        return NULL;
    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Required);
    ok(Buffer != NULL, "Failed to allocate %lu bytes for class %u\n", Required, Class);
    if (!Buffer)
        return NULL;
    Success = GetTokenInformation(Token, Class, Buffer, Required, &Required);
    ok(Success, "GetTokenInformation(%u) error %lu\n", Class, GetLastError());
    if (!Success)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        return NULL;
    }
    *Length = Required;
    return Buffer;
}

static
BOOL
TokenSidInBuffer(PSID Sid, PVOID Buffer, ULONG Length)
{
    ULONG_PTR Offset;

    if (!Sid || (ULONG_PTR)Sid < (ULONG_PTR)Buffer)
        return FALSE;
    Offset = (ULONG_PTR)Sid - (ULONG_PTR)Buffer;
    if (Offset > Length || Length - Offset < FIELD_OFFSET(SID, SubAuthority))
        return FALSE;
    if (GetSidLengthRequired(((SID*)Sid)->SubAuthorityCount) > Length - Offset)
        return FALSE;
    return IsValidSid(Sid);
}

static
HANDLE
OpenCurrentToken(VOID)
{
    BOOL Success;
    HANDLE Token;

    Success = OpenProcessToken(GetCurrentProcess(),
                               TOKEN_READ | TOKEN_QUERY_SOURCE | TOKEN_DUPLICATE,
                               &Token);
    if (!Success)
    {
        ok(FALSE, "OpenProcessToken() has failed to get the process' token (error code: %lu)!\n", GetLastError());
        return NULL;
    }

    return Token;
}

static
VOID
QueryTokenUserTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PTOKEN_USER UserToken;
    ULONG BufferLength;
    UNICODE_STRING SidString;

    /*
     * Query the exact buffer length to hold
     * our stuff, STATUS_BUFFER_TOO_SMALL must
     * be expected here.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenUser,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);

    /* Allocate the buffer based on the size we got */
    UserToken = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!UserToken)
    {
        ok(FALSE, "Failed to allocate from heap for token user (required buffer length %lu)!\n", BufferLength);
        return;
    }

    /* Now do the actual query */
    Status = NtQueryInformationToken(Token,
                                     TokenUser,
                                     UserToken,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(BufferLength, sizeof(TOKEN_USER) + RtlLengthSid(UserToken->User.Sid));

    RtlConvertSidToUnicodeString(&SidString, UserToken->User.Sid, TRUE);
    trace("=============== TokenUser ===============\n");
    trace("The SID of current token user is: %s\n", wine_dbgstr_w(SidString.Buffer));
    trace("=========================================\n\n");
    RtlFreeUnicodeString(&SidString);

    RtlFreeHeap(RtlGetProcessHeap(), 0, UserToken);
}

static
VOID
QueryTokenGroupsTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PTOKEN_GROUPS Groups;
    PTOKEN_GROUPS Win32Groups;
    TOKEN_STATISTICS Statistics;
    HANDLE MembershipToken = NULL;
    BOOL Success, Member, ExpectedMember;
    ULONG Index, Other, Win32Length, StatisticsLength;
    ULONG BufferLength;

    /*
     * Query the exact buffer length to hold
     * our stuff, STATUS_BUFFER_TOO_SMALL must
     * be expected here.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenGroups,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);

    /* Allocate the buffer based on the size we got */
    Groups = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!Groups)
    {
        ok(FALSE, "Failed to allocate from heap for token groups (required buffer length %lu)!\n", BufferLength);
        return;
    }

    /*
     * Now do the actual query and validate the
     * number of groups.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenGroups,
                                     Groups,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto Done;
    ok(BufferLength >= FIELD_OFFSET(TOKEN_GROUPS, Groups), "Groups length %lu\n", BufferLength);
    if (BufferLength < FIELD_OFFSET(TOKEN_GROUPS, Groups))
        goto Done;
    ok(Groups->GroupCount <= (BufferLength - FIELD_OFFSET(TOKEN_GROUPS, Groups)) / sizeof(SID_AND_ATTRIBUTES),
       "Group count %lu exceeds buffer %lu\n", Groups->GroupCount, BufferLength);
    if (Groups->GroupCount > (BufferLength - FIELD_OFFSET(TOKEN_GROUPS, Groups)) / sizeof(SID_AND_ATTRIBUTES))
        goto Done;
    Win32Groups = QueryWin32TokenInformation(Token, TokenGroups, &Win32Length);
    if (!Win32Groups)
        goto Done;
    Success = Win32Length >= FIELD_OFFSET(TOKEN_GROUPS, Groups) &&
              Win32Groups->GroupCount <= (Win32Length - FIELD_OFFSET(TOKEN_GROUPS, Groups)) / sizeof(SID_AND_ATTRIBUTES);
    ok(Success, "Win32 groups exceed buffer %lu\n", Win32Length);
    if (!Success)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Win32Groups);
        goto Done;
    }
    ok(Win32Length == BufferLength, "Group lengths Nt %lu Win32 %lu\n", BufferLength, Win32Length);
    ok(Win32Groups->GroupCount == Groups->GroupCount,
       "Group counts Nt %lu Win32 %lu\n", Groups->GroupCount, Win32Groups->GroupCount);
    Status = NtQueryInformationToken(Token, TokenStatistics, &Statistics, sizeof(Statistics), &StatisticsLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok(Statistics.GroupCount == Groups->GroupCount,
           "Statistics groups %lu, queried %lu\n", Statistics.GroupCount, Groups->GroupCount);
    Success = DuplicateTokenEx(Token, TOKEN_QUERY, NULL, SecurityImpersonation,
                              TokenImpersonation, &MembershipToken);
    ok(Success, "DuplicateTokenEx membership error %lu\n", GetLastError());
    for (Index = 0; Index < Groups->GroupCount; Index++)
    {
        BOOL Valid = TokenSidInBuffer(Groups->Groups[Index].Sid, Groups, BufferLength);

        ok(Valid, "Group %lu has an invalid SID\n", Index);
        if (!Valid)
            continue;
        if (Index < Win32Groups->GroupCount)
        {
            BOOL Win32Valid = TokenSidInBuffer(Win32Groups->Groups[Index].Sid, Win32Groups, Win32Length);

            ok(Win32Valid, "Win32 group %lu has an invalid SID\n", Index);
            if (Win32Valid)
            {
                ok(EqualSid(Groups->Groups[Index].Sid, Win32Groups->Groups[Index].Sid),
                   "Group %lu SID differs between APIs\n", Index);
                ok(Groups->Groups[Index].Attributes == Win32Groups->Groups[Index].Attributes,
                   "Group %lu attributes Nt %#lx Win32 %#lx\n", Index,
                   Groups->Groups[Index].Attributes, Win32Groups->Groups[Index].Attributes);
            }
        }
        for (Other = 0; Other < Index; Other++)
        {
            if (TokenSidInBuffer(Groups->Groups[Other].Sid, Groups, BufferLength))
                ok(!EqualSid(Groups->Groups[Index].Sid, Groups->Groups[Other].Sid),
                   "Groups %lu and %lu duplicate a SID\n", Index, Other);
        }
        if (MembershipToken)
        {
            Success = CheckTokenMembership(MembershipToken, Groups->Groups[Index].Sid, &Member);
            ok(Success, "CheckTokenMembership group %lu error %lu\n", Index, GetLastError());
            ExpectedMember = !!(Groups->Groups[Index].Attributes & SE_GROUP_ENABLED) &&
                             !(Groups->Groups[Index].Attributes & SE_GROUP_USE_FOR_DENY_ONLY);
            if (Success)
                ok(Member == ExpectedMember, "Group %lu membership %d expected %d\n",
                   Index, Member, ExpectedMember);
        }
    }
    if (MembershipToken)
        CloseHandle(MembershipToken);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Win32Groups);

Done:
    RtlFreeHeap(RtlGetProcessHeap(), 0, Groups);
}

static
VOID
QueryTokenPrivilegesTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PTOKEN_PRIVILEGES Privileges;
    PTOKEN_PRIVILEGES Win32Privileges;
    TOKEN_STATISTICS Statistics;
    ULONG Win32Length, StatisticsLength, Index, Other;
    ULONG BufferLength;

    /*
     * Query the exact buffer length to hold
     * our stuff, STATUS_BUFFER_TOO_SMALL must
     * be expected here.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenPrivileges,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);

    /* Allocate the buffer based on the size we got */
    Privileges = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!Privileges)
    {
        ok(FALSE, "Failed to allocate from heap for token privileges (required buffer length %lu)!\n", BufferLength);
        return;
    }

    /*
     * Now do the actual query and validate the
     * number of privileges.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenPrivileges,
                                     Privileges,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto Done;
    ok(BufferLength >= FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges), "Privileges length %lu\n", BufferLength);
    if (BufferLength < FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges))
        goto Done;
    ok(Privileges->PrivilegeCount <= (BufferLength - FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges)) / sizeof(LUID_AND_ATTRIBUTES),
       "Privilege count %lu exceeds buffer %lu\n", Privileges->PrivilegeCount, BufferLength);
    if (Privileges->PrivilegeCount > (BufferLength - FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges)) / sizeof(LUID_AND_ATTRIBUTES))
        goto Done;
    Win32Privileges = QueryWin32TokenInformation(Token, TokenPrivileges, &Win32Length);
    if (!Win32Privileges)
        goto Done;
    if (Win32Length < FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges) ||
        Win32Privileges->PrivilegeCount > (Win32Length - FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges)) / sizeof(LUID_AND_ATTRIBUTES))
    {
        ok(FALSE, "Win32 privileges exceed buffer %lu\n", Win32Length);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Win32Privileges);
        goto Done;
    }
    ok(Win32Length == BufferLength, "Privilege lengths Nt %lu Win32 %lu\n", BufferLength, Win32Length);
    ok(Win32Privileges->PrivilegeCount == Privileges->PrivilegeCount,
       "Privilege counts Nt %lu Win32 %lu\n", Privileges->PrivilegeCount, Win32Privileges->PrivilegeCount);
    Status = NtQueryInformationToken(Token, TokenStatistics, &Statistics, sizeof(Statistics), &StatisticsLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok(Statistics.PrivilegeCount == Privileges->PrivilegeCount,
           "Statistics privileges %lu, queried %lu\n", Statistics.PrivilegeCount, Privileges->PrivilegeCount);
    for (Index = 0; Index < Privileges->PrivilegeCount; Index++)
    {
        WCHAR Name[128];
        DWORD NameLength = RTL_NUMBER_OF(Name);
        BOOL Success;

        if (Index < Win32Privileges->PrivilegeCount)
        {
            ok(RtlEqualLuid(&Privileges->Privileges[Index].Luid, &Win32Privileges->Privileges[Index].Luid),
               "Privilege %lu LUID differs between APIs\n", Index);
            ok(Privileges->Privileges[Index].Attributes == Win32Privileges->Privileges[Index].Attributes,
               "Privilege %lu attributes Nt %#lx Win32 %#lx\n", Index,
               Privileges->Privileges[Index].Attributes, Win32Privileges->Privileges[Index].Attributes);
        }
        for (Other = 0; Other < Index; Other++)
            ok(!RtlEqualLuid(&Privileges->Privileges[Index].Luid, &Privileges->Privileges[Other].Luid),
               "Privileges %lu and %lu duplicate a LUID\n", Index, Other);
        Success = LookupPrivilegeNameW(NULL, &Privileges->Privileges[Index].Luid, Name, &NameLength);
        ok(Success, "LookupPrivilegeNameW privilege %lu error %lu\n", Index, GetLastError());
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Win32Privileges);

Done:
    RtlFreeHeap(RtlGetProcessHeap(), 0, Privileges);
}

static
VOID
QueryTokenOwnerTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PTOKEN_OWNER Owner;
    ULONG BufferLength;
    UCHAR Buffer[sizeof(SECURITY_DESCRIPTOR) + SECURITY_MAX_SID_SIZE];
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES ObjectAttributes;
    PSID ObjectOwner = NULL;
    BOOLEAN Defaulted;
    HANDLE Event;

    /*
     * Query the exact buffer length to hold
     * our stuff, STATUS_BUFFER_TOO_SMALL must
     * be expected here.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenOwner,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);

    /* Allocate the buffer based on the size we got */
    Owner = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!Owner)
    {
        ok(FALSE, "Failed to allocate from heap for token owner (required buffer length %lu)!\n", BufferLength);
        return;
    }

    /*
     * Now do the actual query and validate the
     * token owner (must own what the token creates).
     */
    Status = NtQueryInformationToken(Token,
                                     TokenOwner,
                                     Owner,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);

    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, NULL, FALSE);
    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, &Descriptor);
    Status = NtCreateEvent(&Event, READ_CONTROL, &ObjectAttributes, NotificationEvent, FALSE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = NtQuerySecurityObject(Event, OWNER_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &BufferLength);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Status = RtlGetOwnerSecurityDescriptor(Buffer, &ObjectOwner, &Defaulted);
            ok_ntstatus(Status, STATUS_SUCCESS);
            ok(ObjectOwner != NULL && RtlEqualSid(ObjectOwner, Owner->Owner), "a new object has another owner\n");
        }
        NtClose(Event);
    }

    RtlFreeHeap(RtlGetProcessHeap(), 0, Owner);
}

static
VOID
QueryTokenPrimaryGroupTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PTOKEN_PRIMARY_GROUP PrimaryGroup;
    ULONG BufferLength;
    UNICODE_STRING SidString;

    /*
     * Query the exact buffer length to hold
     * our stuff, STATUS_BUFFER_TOO_SMALL must
     * be expected here.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenPrimaryGroup,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);

    /* Allocate the buffer based on the size we got */
    PrimaryGroup = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!PrimaryGroup)
    {
        ok(FALSE, "Failed to allocate from heap for token primary group (required buffer length %lu)!\n", BufferLength);
        return;
    }

    /* Now do the actual query */
    Status = NtQueryInformationToken(Token,
                                     TokenPrimaryGroup,
                                     PrimaryGroup,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);

    RtlConvertSidToUnicodeString(&SidString, PrimaryGroup->PrimaryGroup, TRUE);
    trace("=============== TokenPrimaryGroup ===============\n");
    trace("The primary group SID of current token is: %s\n", wine_dbgstr_w(SidString.Buffer));
    trace("=========================================\n\n");
    RtlFreeUnicodeString(&SidString);

    RtlFreeHeap(RtlGetProcessHeap(), 0, PrimaryGroup);
}

static
BOOLEAN
TokenHasLogonSid(
    _In_ HANDLE Token)
{
    PTOKEN_GROUPS Groups;
    ULONG BufferLength = 0;
    BOOLEAN Found = FALSE;
    ULONG Index;

    NtQueryInformationToken(Token, TokenGroups, NULL, 0, &BufferLength);
    Groups = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!Groups)
        return FALSE;
    if (NT_SUCCESS(NtQueryInformationToken(Token, TokenGroups, Groups, BufferLength, &BufferLength)))
    {
        for (Index = 0; Index < Groups->GroupCount; Index++)
        {
            if ((Groups->Groups[Index].Attributes & SE_GROUP_LOGON_ID) == SE_GROUP_LOGON_ID)
                Found = TRUE;
        }
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Groups);
    return Found;
}

static
VOID
QueryTokenDefaultDaclTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PTOKEN_DEFAULT_DACL Dacl;
    ULONG BufferLength;
    ULONG ExpectedAces = TokenHasLogonSid(Token) ? 3 : 2;

    /*
     * Query the exact buffer length to hold
     * our stuff, STATUS_BUFFER_TOO_SMALL must
     * be expected here.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenDefaultDacl,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);

    /* Allocate the buffer based on the size we got */
    Dacl = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!Dacl)
    {
        ok(FALSE, "Failed to allocate from heap for token default DACL (required buffer length %lu)!\n", BufferLength);
        return;
    }

    /*
     * Now do the actual query and validate the
     * ACL revision and number count of ACEs.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenDefaultDacl,
                                     Dacl,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Dacl->DefaultDacl->AclRevision == 2, "The ACL revision of token default DACL must be 2 (current revision %u)!\n", Dacl->DefaultDacl->AclRevision);
    ok(Dacl->DefaultDacl->AceCount == ExpectedAces, "The ACL's ACE count must be %lu (current ACE count %u)!\n", ExpectedAces, Dacl->DefaultDacl->AceCount);

    RtlFreeHeap(RtlGetProcessHeap(), 0, Dacl);
}

static
VOID
QueryTokenSourceTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PTOKEN_SOURCE Source;
    TOKEN_SOURCE Win32Source, DuplicateSource;
    HANDLE Duplicate = NULL, Limited = NULL;
    BOOL Success;
    ULONG BufferLength;
    DWORD Win32Length;

    /*
     * Query the exact buffer length to hold
     * our stuff, STATUS_BUFFER_TOO_SMALL must
     * be expected here.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenSource,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
    ok(BufferLength == sizeof(TOKEN_SOURCE), "Required source length %lu\n", BufferLength);
    if (Status != STATUS_BUFFER_TOO_SMALL || BufferLength != sizeof(TOKEN_SOURCE)) return;

    /* Allocate the buffer based on the size we got */
    Source = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!Source)
    {
        ok(FALSE, "Failed to allocate from heap for token source (required buffer length %lu)!\n", BufferLength);
        return;
    }

    /* Now do the actual query */
    Status = NtQueryInformationToken(Token,
                                     TokenSource,
                                     Source,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);

    if (!NT_SUCCESS(Status))
        goto Done;
    ok(BufferLength == sizeof(TOKEN_SOURCE), "Source length %lu\n", BufferLength);
    if (BufferLength != sizeof(TOKEN_SOURCE)) goto Done;
    Success = GetTokenInformation(Token, TokenSource, &Win32Source, sizeof(Win32Source), &Win32Length);
    ok(Success, "GetTokenInformation source error %lu\n", GetLastError());
    if (Success)
    {
        ok(Win32Length == sizeof(Win32Source), "Win32 source length %lu\n", Win32Length);
        ok(!memcmp(Source->SourceName, Win32Source.SourceName, TOKEN_SOURCE_LENGTH),
           "All eight source-name bytes must match between APIs\n");
        ok(RtlEqualLuid(&Source->SourceIdentifier, &Win32Source.SourceIdentifier),
           "Source identifier differs between APIs\n");
    }
    trace("Token source %.*s identifier %lx:%lx\n", TOKEN_SOURCE_LENGTH, Source->SourceName,
          Source->SourceIdentifier.HighPart, Source->SourceIdentifier.LowPart);
    Success = DuplicateTokenEx(Token, TOKEN_QUERY | TOKEN_QUERY_SOURCE, NULL,
                              SecurityImpersonation, TokenPrimary, &Duplicate);
    ok(Success, "DuplicateTokenEx source error %lu\n", GetLastError());
    if (Success)
    {
        Status = NtQueryInformationToken(Duplicate, TokenSource, &DuplicateSource, sizeof(DuplicateSource), &BufferLength);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok(!memcmp(Source->SourceName, DuplicateSource.SourceName, TOKEN_SOURCE_LENGTH),
               "Token duplication changed source-name bytes\n");
            ok(RtlEqualLuid(&Source->SourceIdentifier, &DuplicateSource.SourceIdentifier),
               "Token duplication changed source identifier\n");
        }
        CloseHandle(Duplicate);
    }
    Success = DuplicateHandle(GetCurrentProcess(), Token, GetCurrentProcess(), &Limited, TOKEN_QUERY, FALSE, 0);
    ok(Success, "DuplicateHandle query-only token error %lu\n", GetLastError());
    if (Success)
    {
        Status = NtQueryInformationToken(Limited, TokenSource, &DuplicateSource, sizeof(DuplicateSource), &BufferLength);
        ok_ntstatus(Status, STATUS_ACCESS_DENIED);
        CloseHandle(Limited);
    }

Done:
    RtlFreeHeap(RtlGetProcessHeap(), 0, Source);
}

static
VOID
QueryTokenTypeTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    TOKEN_TYPE Type;
    ULONG BufferLength;

    /*
     * Query the token type. The token of the
     * current calling process must be primary
     * since we aren't impersonating the security
     * context of a client.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenType,
                                     &Type,
                                     sizeof(TOKEN_TYPE),
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Type == TokenPrimary, "The current token is not primary!\n");
}

static
VOID
QueryTokenImpersonationTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    SECURITY_IMPERSONATION_LEVEL Level;
    ULONG BufferLength;
    HANDLE DupToken;
    OBJECT_ATTRIBUTES ObjectAttributes;

    /*
     * Windows throws STATUS_INVALID_INFO_CLASS here
     * because one cannot simply query the impersonation
     * level of a primary token.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenImpersonationLevel,
                                     &Level,
                                     sizeof(SECURITY_IMPERSONATION_LEVEL),
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_INVALID_INFO_CLASS);

    /*
     * Initialize the object attribute and duplicate
     * the token into an actual impersonation one.
     */
    InitializeObjectAttributes(&ObjectAttributes,
                               NULL,
                               0,
                               NULL,
                               NULL);

    Status = NtDuplicateToken(Token,
                              TOKEN_QUERY,
                              &ObjectAttributes,
                              FALSE,
                              TokenImpersonation,
                              &DupToken);
    if (!NT_SUCCESS(Status))
    {
        ok(FALSE, "Failed to duplicate token (Status code %lx)!\n", Status);
        return;
    }

    /* Now do the actual query */
    Status = NtQueryInformationToken(DupToken,
                                     TokenImpersonationLevel,
                                     &Level,
                                     sizeof(SECURITY_IMPERSONATION_LEVEL),
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Level == SecurityAnonymous, "The current token impersonation level is not anonymous!\n");
    NtClose(DupToken);
}

static
VOID
QueryTokenStatisticsTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PTOKEN_STATISTICS Statistics;
    ULONG BufferLength;

    /*
     * Query the exact buffer length to hold
     * our stuff, STATUS_BUFFER_TOO_SMALL must
     * be expected here.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenStatistics,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);

    /* Allocate the buffer based on the size we got */
    Statistics = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!Statistics)
    {
        ok(FALSE, "Failed to allocate from heap for token statistics (required buffer length %lu)!\n", BufferLength);
        return;
    }

    /* Do the actual query */
    Status = NtQueryInformationToken(Token,
                                     TokenStatistics,
                                     Statistics,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);

    trace("=============== TokenStatistics ===============\n");
    trace("Token ID: %lu %lu\n", Statistics->TokenId.LowPart, Statistics->TokenId.HighPart);
    trace("Authentication ID: %lu %lu\n", Statistics->AuthenticationId.LowPart, Statistics->AuthenticationId.HighPart);
    trace("Dynamic Charged: %lu\n", Statistics->DynamicCharged);
    trace("Dynamic Available: %lu\n", Statistics->DynamicAvailable);
    trace("Modified ID: %lu %lu\n", Statistics->ModifiedId.LowPart, Statistics->ModifiedId.HighPart);
    trace("=========================================\n\n");

    RtlFreeHeap(RtlGetProcessHeap(), 0, Statistics);
}

static
VOID
QueryTokenPrivilegesAndGroupsTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PTOKEN_GROUPS_AND_PRIVILEGES PrivsAndGroups;
    TOKEN_GROUPS SidToRestrict;
    HANDLE FilteredToken;
    PSID WorldSid;
    ULONG BufferLength;
    static SID_IDENTIFIER_AUTHORITY WorldAuthority = {SECURITY_WORLD_SID_AUTHORITY};

    /*
     * Create a World SID and filter the token
     * by adding a restricted SID.
     */
    Status = RtlAllocateAndInitializeSid(&WorldAuthority,
                                         1,
                                         SECURITY_WORLD_RID,
                                         0, 0, 0, 0, 0, 0, 0,
                                         &WorldSid);
    if (!NT_SUCCESS(Status))
    {
        ok(FALSE, "Failed to allocate World SID (Status code %lx)!\n", Status);
        return;
    }

    SidToRestrict.GroupCount = 1;
    SidToRestrict.Groups[0].Attributes = 0;
    SidToRestrict.Groups[0].Sid = WorldSid;

    Status = NtFilterToken(Token,
                           0,
                           NULL,
                           NULL,
                           &SidToRestrict,
                           &FilteredToken);
    if (!NT_SUCCESS(Status))
    {
        ok(FALSE, "Failed to filter the current token (Status code %lx)!\n", Status);
        RtlFreeHeap(RtlGetProcessHeap(), 0, WorldSid);
        return;
    }

    /*
     * Query the exact buffer length to hold
     * our stuff, STATUS_BUFFER_TOO_SMALL must
     * be expected here.
     */
    Status = NtQueryInformationToken(FilteredToken,
                                     TokenGroupsAndPrivileges,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);

    /* Allocate the buffer based on the size we got */
    PrivsAndGroups = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!PrivsAndGroups)
    {
        ok(FALSE, "Failed to allocate from heap for token privileges and groups (required buffer length %lu)!\n", BufferLength);
        RtlFreeHeap(RtlGetProcessHeap(), 0, WorldSid);
        NtClose(FilteredToken);
        return;
    }

    /* Do the actual query */
    Status = NtQueryInformationToken(FilteredToken,
                                     TokenGroupsAndPrivileges,
                                     PrivsAndGroups,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);

    trace("=============== TokenGroupsAndPrivileges ===============\n");
    trace("SID count: %lu\n", PrivsAndGroups->SidCount);
    trace("SID length: %lu\n", PrivsAndGroups->SidLength);
    trace("Restricted SID count: %lu\n", PrivsAndGroups->RestrictedSidCount);
    trace("Restricted SID length: %lu\n", PrivsAndGroups->RestrictedSidLength);
    trace("Privilege count: %lu\n", PrivsAndGroups->PrivilegeCount);
    trace("Privilege length: %lu\n", PrivsAndGroups->PrivilegeLength);
    trace("Authentication ID: %lu %lu\n", PrivsAndGroups->AuthenticationId.LowPart, PrivsAndGroups->AuthenticationId.HighPart);
    trace("=========================================\n\n");

    RtlFreeHeap(RtlGetProcessHeap(), 0, PrivsAndGroups);
    RtlFreeHeap(RtlGetProcessHeap(), 0, WorldSid);
    NtClose(FilteredToken);
}

static
VOID
QueryTokenRestrictedSidsTest(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PTOKEN_GROUPS RestrictedGroups;
    TOKEN_GROUPS SidToRestrict;
    ULONG BufferLength;
    HANDLE FilteredToken;
    PSID WorldSid;
    static SID_IDENTIFIER_AUTHORITY WorldAuthority = {SECURITY_WORLD_SID_AUTHORITY};

    /*
     * Query the exact buffer length to hold
     * our stuff, STATUS_BUFFER_TOO_SMALL must
     * be expected here.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenRestrictedSids,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);

    /* Allocate the buffer based on the size we got */
    RestrictedGroups = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!RestrictedGroups)
    {
        ok(FALSE, "Failed to allocate from heap for restricted SIDs (required buffer length %lu)!\n", BufferLength);
        return;
    }

    /*
     * Query the number of restricted SIDs. Originally the token
     * doesn't have any restricted SIDs inserted.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenRestrictedSids,
                                     RestrictedGroups,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(RestrictedGroups->GroupCount == 0, "There mustn't be any restricted SIDs before filtering (number of restricted SIDs %lu)!\n", RestrictedGroups->GroupCount);

    RtlFreeHeap(RtlGetProcessHeap(), 0, RestrictedGroups);
    RestrictedGroups = NULL;

    Status = RtlAllocateAndInitializeSid(&WorldAuthority,
                                         1,
                                         SECURITY_WORLD_RID,
                                         0, 0, 0, 0, 0, 0, 0,
                                         &WorldSid);
    if (!NT_SUCCESS(Status))
    {
        ok(FALSE, "Failed to allocate World SID (Status code %lx)!\n", Status);
        return;
    }

    SidToRestrict.GroupCount = 1;
    SidToRestrict.Groups[0].Attributes = 0;
    SidToRestrict.Groups[0].Sid = WorldSid;

    Status = NtFilterToken(Token,
                           0,
                           NULL,
                           NULL,
                           &SidToRestrict,
                           &FilteredToken);
    if (!NT_SUCCESS(Status))
    {
        ok(FALSE, "Failed to filter the current token (Status code %lx)!\n", Status);
        RtlFreeHeap(RtlGetProcessHeap(), 0, WorldSid);
        return;
    }

    Status = NtQueryInformationToken(FilteredToken,
                                     TokenRestrictedSids,
                                     NULL,
                                     0,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);

    RestrictedGroups = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!RestrictedGroups)
    {
        ok(FALSE, "Failed to allocate from heap for restricted SIDs (required buffer length %lu)!\n", BufferLength);
        RtlFreeHeap(RtlGetProcessHeap(), 0, WorldSid);
        return;
    }

    /*
     * Do a query again, this time we must have a
     * restricted SID inserted into the token.
     */
    Status = NtQueryInformationToken(FilteredToken,
                                     TokenRestrictedSids,
                                     RestrictedGroups,
                                     BufferLength,
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(RestrictedGroups->GroupCount == 1, "There must be only one restricted SID added in token (number of restricted SIDs %lu)!\n", RestrictedGroups->GroupCount);

    RtlFreeHeap(RtlGetProcessHeap(), 0, RestrictedGroups);
    RtlFreeHeap(RtlGetProcessHeap(), 0, WorldSid);
    NtClose(FilteredToken);
}

static
VOID
QueryTokenSessionIdTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    ULONG SessionId;
    ULONG BufferLength;

    /*
     * Query the session ID. Generally the current
     * process token is not under any terminal service
     * so the ID must be 0.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenSessionId,
                                     &SessionId,
                                     sizeof(ULONG),
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(SessionId == NtCurrentPeb()->SessionId, "The session ID of current token must be %lu (current session %lu)!\n", NtCurrentPeb()->SessionId, SessionId);
}

static
VOID
QueryTokenIsSandboxInert(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    ULONG IsTokenInert;
    ULONG BufferLength;
    HANDLE FilteredToken;
    static SID SystemSid = {SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_LOCAL_SYSTEM_RID}};
    UCHAR User[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    BOOLEAN System;

    /*
     * Query the sandbox inert token information,
     * it must not be inert.
     */
    Status = NtQueryInformationToken(Token,
                                     TokenSandBoxInert,
                                     &IsTokenInert,
                                     sizeof(ULONG),
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(IsTokenInert == FALSE, "The token must not be a sandbox inert one!\n");

    /*
     * Try to turn the token into an inert
     * one by filtering it.
     */
    Status = NtFilterToken(Token,
                           SANDBOX_INERT,
                           NULL,
                           NULL,
                           NULL,
                           &FilteredToken);
    if (!NT_SUCCESS(Status))
    {
        ok(FALSE, "Failed to filter the current token (Status code %lx)!\n", Status);
        return;
    }

    /*
     * Now do a query again, this time
     * the token should be inert, if this
     * process runs as the system.
     */
    Status = NtQueryInformationToken(Token, TokenUser, User, sizeof(User), &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    System = NT_SUCCESS(Status) && RtlEqualSid(((PTOKEN_USER)User)->User.Sid, &SystemSid);
    Status = NtQueryInformationToken(FilteredToken,
                                     TokenSandBoxInert,
                                     &IsTokenInert,
                                     sizeof(ULONG),
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(IsTokenInert == System, "Sandbox inert is %lu after filtering, system is %u\n", IsTokenInert, System);

    NtClose(FilteredToken);
}

static
VOID
QueryTokenOriginTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    TOKEN_ORIGIN Origin;
    TOKEN_ORIGIN Win32Origin, DuplicateOrigin;
    HANDLE Duplicate;
    DWORD Win32Length;
    BOOL Success;
    ULONG BufferLength;

    /* Query the token origin */
    Status = NtQueryInformationToken(Token,
                                     TokenOrigin,
                                     &Origin,
                                     sizeof(TOKEN_ORIGIN),
                                     &BufferLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok(BufferLength == sizeof(Origin), "Origin length %lu\n", BufferLength);
    Success = GetTokenInformation(Token, TokenOrigin, &Win32Origin, sizeof(Win32Origin), &Win32Length);
    ok(Success, "GetTokenInformation origin error %lu\n", GetLastError());
    if (Success)
        ok(RtlEqualLuid(&Origin.OriginatingLogonSession, &Win32Origin.OriginatingLogonSession),
           "Origin differs between APIs\n");
    Success = DuplicateTokenEx(Token, TOKEN_QUERY, NULL, SecurityImpersonation, TokenPrimary, &Duplicate);
    ok(Success, "DuplicateTokenEx origin error %lu\n", GetLastError());
    if (Success)
    {
        Status = NtQueryInformationToken(Duplicate, TokenOrigin, &DuplicateOrigin, sizeof(DuplicateOrigin), &BufferLength);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            ok(RtlEqualLuid(&Origin.OriginatingLogonSession, &DuplicateOrigin.OriginatingLogonSession),
               "Token duplication changed originating logon session\n");
        CloseHandle(Duplicate);
    }
}

static
VOID
QueryTokenLinkedTokenTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    TOKEN_ELEVATION_TYPE Type;
    TOKEN_LINKED_TOKEN Linked;
    ULONG Length;

    Status = NtQueryInformationToken(Token, TokenElevationType, &Type, sizeof(Type), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Linked.LinkedToken = NULL;
    Status = NtQueryInformationToken(Token, TokenLinkedToken, &Linked, sizeof(Linked), &Length);
    if (Type == TokenElevationTypeDefault)
    {
        ok_ntstatus(Status, STATUS_NO_SUCH_LOGON_SESSION);
    }
    else
    {
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok(Linked.LinkedToken != NULL, "No linked token for elevation type %d\n", Type);
    }
    if (NT_SUCCESS(Status) && Linked.LinkedToken != NULL)
        NtClose(Linked.LinkedToken);
}

static
BOOLEAN
InTokenBuffer(
    _In_ PVOID Buffer,
    _In_ ULONG Length,
    _In_ PVOID Pointer,
    _In_ SIZE_T Size)
{
    return (ULONG_PTR)Pointer >= (ULONG_PTR)Buffer &&
           Size <= Length &&
           (ULONG_PTR)Pointer - (ULONG_PTR)Buffer <= Length - Size;
}

static
VOID
CheckTokenSid(
    _In_ ULONG Class,
    _In_ PVOID Buffer,
    _In_ ULONG Length,
    _In_opt_ PSID Sid,
    _In_ BOOLEAN Optional)
{
    if (!Sid)
    {
        ok(Optional, "class %lu: SID missing\n", Class);
        return;
    }

    ok(InTokenBuffer(Buffer, Length, Sid, FIELD_OFFSET(SID, SubAuthority)) && RtlValidSid(Sid) &&
       InTokenBuffer(Buffer, Length, Sid, RtlLengthSid(Sid)),
       "class %lu: SID %p outside the %lu byte buffer %p\n", Class, Sid, Length, Buffer);
}

static
VOID
CheckTokenSids(
    _In_ ULONG Class,
    _In_ PVOID Buffer,
    _In_ ULONG Length,
    _In_opt_ PSID_AND_ATTRIBUTES Sids,
    _In_ ULONG Count)
{
    ULONG Index;

    if (!Count)
        return;

    ok(Sids && InTokenBuffer(Buffer, Length, Sids, (SIZE_T)Count * sizeof(*Sids)),
       "class %lu: %lu SIDs at %p outside the buffer\n", Class, Count, Sids);
    if (!Sids || !InTokenBuffer(Buffer, Length, Sids, (SIZE_T)Count * sizeof(*Sids)))
        return;

    for (Index = 0; Index < Count; Index++)
        CheckTokenSid(Class, Buffer, Length, Sids[Index].Sid, FALSE);
}

static
VOID
CheckTokenGroups(
    _In_ ULONG Class,
    _In_ PVOID Buffer,
    _In_ ULONG Length,
    _In_ PTOKEN_GROUPS Groups)
{
    ok(InTokenBuffer(Buffer, Length, Groups, FIELD_OFFSET(TOKEN_GROUPS, Groups)), "class %lu: short groups\n", Class);
    CheckTokenSids(Class, Buffer, Length, Groups->Groups, Groups->GroupCount);
}

static
VOID
CheckTokenSidHash(
    _In_ ULONG Class,
    _In_ PVOID Buffer,
    _In_ ULONG Length,
    _In_opt_ PSID_AND_ATTRIBUTES_HASH Hash,
    _In_ BOOLEAN Optional)
{
    if (!Hash)
    {
        ok(Optional, "class %lu: SID hash missing\n", Class);
        return;
    }

    ok(InTokenBuffer(Buffer, Length, Hash, sizeof(*Hash)), "class %lu: SID hash %p outside the buffer\n", Class, Hash);
    if (InTokenBuffer(Buffer, Length, Hash, sizeof(*Hash)))
        CheckTokenSids(Class, Buffer, Length, Hash->SidAttr, Hash->SidCount);
}

static
VOID
CheckTokenClass(
    _In_ ULONG Class,
    _In_ PUCHAR Buffer,
    _In_ ULONG Length)
{
    switch (Class)
    {
        case TokenUser:
            CheckTokenSid(Class, Buffer, Length, ((PTOKEN_USER)Buffer)->User.Sid, FALSE);
            break;
        case TokenOwner:
            CheckTokenSid(Class, Buffer, Length, ((PTOKEN_OWNER)Buffer)->Owner, FALSE);
            break;
        case TokenPrimaryGroup:
            CheckTokenSid(Class, Buffer, Length, ((PTOKEN_PRIMARY_GROUP)Buffer)->PrimaryGroup, FALSE);
            break;
        case TokenIntegrityLevel:
            CheckTokenSid(Class, Buffer, Length, ((PTOKEN_MANDATORY_LABEL)Buffer)->Label.Sid, FALSE);
            break;
        case TokenAppContainerSid:
            CheckTokenSid(Class, Buffer, Length, ((PTOKEN_APPCONTAINER_INFORMATION)Buffer)->TokenAppContainer, TRUE);
            break;
        case TokenGroups:
        case TokenRestrictedSids:
        case TokenLogonSid:
        case TokenCapabilities:
        case TokenDeviceGroups:
        case TokenRestrictedDeviceGroups:
            CheckTokenGroups(Class, Buffer, Length, (PTOKEN_GROUPS)Buffer);
            break;
        case TokenPrivileges:
            ok(InTokenBuffer(Buffer, Length, Buffer, FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges) +
                             (SIZE_T)((PTOKEN_PRIVILEGES)Buffer)->PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES)),
               "class %lu: %lu privileges overflow %lu bytes\n", Class,
               ((PTOKEN_PRIVILEGES)Buffer)->PrivilegeCount, Length);
            break;
        case TokenDefaultDacl:
        {
            PACL Dacl = ((PTOKEN_DEFAULT_DACL)Buffer)->DefaultDacl;
            ok(!Dacl || (InTokenBuffer(Buffer, Length, Dacl, sizeof(ACL)) && RtlValidAcl(Dacl) &&
                         InTokenBuffer(Buffer, Length, Dacl, Dacl->AclSize)),
               "class %lu: DACL %p outside the buffer\n", Class, Dacl);
            break;
        }
        case TokenGroupsAndPrivileges:
        {
            PTOKEN_GROUPS_AND_PRIVILEGES Info = (PTOKEN_GROUPS_AND_PRIVILEGES)Buffer;
            CheckTokenSids(Class, Buffer, Length, Info->Sids, Info->SidCount);
            CheckTokenSids(Class, Buffer, Length, Info->RestrictedSids, Info->RestrictedSidCount);
            ok(!Info->PrivilegeCount ||
               (Info->Privileges && InTokenBuffer(Buffer, Length, Info->Privileges,
                                                  (SIZE_T)Info->PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES))),
               "class %lu: privileges %p outside the buffer\n", Class, Info->Privileges);
            break;
        }
        case TokenAccessInformation:
        {
            PTOKEN_ACCESS_INFORMATION Info = (PTOKEN_ACCESS_INFORMATION)Buffer;
            CheckTokenSidHash(Class, Buffer, Length, Info->SidHash, FALSE);
            CheckTokenSidHash(Class, Buffer, Length, Info->RestrictedSidHash, TRUE);
            ok(Info->Privileges && InTokenBuffer(Buffer, Length, Info->Privileges, sizeof(ULONG)),
               "class %lu: privileges %p outside the buffer\n", Class, Info->Privileges);
            CheckTokenSid(Class, Buffer, Length, Info->PackageSid, TRUE);
            CheckTokenSidHash(Class, Buffer, Length, Info->CapabilitiesHash, TRUE);
            CheckTokenSid(Class, Buffer, Length, Info->TrustLevelSid, TRUE);
            ok(!Info->SecurityAttributes || InTokenBuffer(Buffer, Length, Info->SecurityAttributes, 1),
               "class %lu: security attributes %p outside the buffer\n", Class, Info->SecurityAttributes);
            break;
        }
        case TokenSecurityAttributes:
        {
            PCLAIM_SECURITY_ATTRIBUTES_INFORMATION Header = (PCLAIM_SECURITY_ATTRIBUTES_INFORMATION)Buffer;
            ok(!Header->AttributeCount ||
               (Header->Attribute.pAttributeV1 && InTokenBuffer(Buffer, Length, Header->Attribute.pAttributeV1, 1)),
               "class %lu: %lu attributes at %p outside the buffer\n", Class, Header->AttributeCount,
               Header->Attribute.pAttributeV1);
            break;
        }
        case TokenUserClaimAttributes:
        case TokenDeviceClaimAttributes:
        case TokenRestrictedUserClaimAttributes:
        case TokenRestrictedDeviceClaimAttributes:
        {
            PCLAIM_SECURITY_ATTRIBUTES_INFORMATION Info = (PCLAIM_SECURITY_ATTRIBUTES_INFORMATION)Buffer;
            ULONG Index;

            if (!Info->AttributeCount)
                break;
            ok(Info->Attribute.pAttributeV1 &&
               InTokenBuffer(Buffer, Length, Info->Attribute.pAttributeV1,
                             (SIZE_T)Info->AttributeCount * sizeof(CLAIM_SECURITY_ATTRIBUTE_V1)),
               "class %lu: %lu attributes at %p outside the buffer\n", Class, Info->AttributeCount,
               Info->Attribute.pAttributeV1);
            if (!Info->Attribute.pAttributeV1 ||
                !InTokenBuffer(Buffer, Length, Info->Attribute.pAttributeV1,
                               (SIZE_T)Info->AttributeCount * sizeof(CLAIM_SECURITY_ATTRIBUTE_V1)))
            {
                break;
            }
            for (Index = 0; Index < Info->AttributeCount; Index++)
            {
                PCLAIM_SECURITY_ATTRIBUTE_V1 Attribute = &Info->Attribute.pAttributeV1[Index];
                ok(Attribute->Name && InTokenBuffer(Buffer, Length, Attribute->Name, sizeof(WCHAR)),
                   "class %lu: attribute %lu name %p outside the buffer\n", Class, Index, Attribute->Name);
                ok(!Attribute->ValueCount ||
                   (Attribute->Values.pInt64 &&
                    InTokenBuffer(Buffer, Length, Attribute->Values.pInt64, (SIZE_T)Attribute->ValueCount * sizeof(PVOID))),
                   "class %lu: attribute %lu values %p outside the buffer\n", Class, Index, Attribute->Values.pInt64);
            }
            break;
        }
    }
}

static
VOID
TestSystemProcessTokenClasses(VOID)
{
    HANDLE Process, Token = NULL;
    BOOLEAN WasEnabled;
    NTSTATUS Status;
    ULONG Class, Needed, Length;
    PUCHAR Buffer;

    RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &WasEnabled);
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 4);
    if (!Process)
    {
        skip("Cannot open the System process: %lu\n", GetLastError());
        return;
    }

    Status = NtOpenProcessToken(Process, TOKEN_QUERY | TOKEN_QUERY_SOURCE, &Token);
    if (!NT_SUCCESS(Status))
        Status = NtOpenProcessToken(Process, TOKEN_QUERY, &Token);
    CloseHandle(Process);
    if (Status == STATUS_ACCESS_DENIED)
    {
        skip("The caller may not open the token of the System process\n");
        return;
    }
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    for (Class = TokenUser; Class < MaxTokenInfoClass; Class++)
    {
        Needed = 0;
        Status = NtQueryInformationToken(Token, Class, NULL, 0, &Needed);
        Length = max(Needed, (ULONG)sizeof(ULONG_PTR) * 2);
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Length);
        if (!Buffer)
            continue;

        Needed = 0;
        Status = NtQueryInformationToken(Token, Class, Buffer, Length, &Needed);
        trace("System token class %lu: 0x%08lx, %lu bytes\n", Class, Status, Needed);
        if (NT_SUCCESS(Status))
        {
            ok(Needed <= Length, "class %lu: returned %lu bytes for a %lu byte buffer\n", Class, Needed, Length);
            CheckTokenClass(Class, Buffer, Class == TokenGroupsAndPrivileges ? Length : Needed);
            if (Class == TokenLinkedToken && ((PTOKEN_LINKED_TOKEN)Buffer)->LinkedToken)
                NtClose(((PTOKEN_LINKED_TOKEN)Buffer)->LinkedToken);
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    }

    NtClose(Token);
}

#define UNTOUCHED 0xCC
#define NO_LENGTH 0xdeadbeef

#define CLASS_EXACT       0x1 /* no other length is taken */
#define CLASS_ANY_ADDRESS 0x2 /* WoW64 converts the answer, so the buffer needs no alignment */
#define CLASS_NO_LENGTH   0x4 /* WoW64 does without a return length */
#define CLASS_CLEARS      0x8 /* WoW64 clears the rest of the buffer */

typedef struct _TOKEN_SIZE_CASE
{
    TOKEN_INFORMATION_CLASS Class;
    ULONG Size;
    ULONG Size32;
    ULONG Flags;
} TOKEN_SIZE_CASE;

static const TOKEN_SIZE_CASE TokenSizeCases[] =
{
    { TokenSource, sizeof(TOKEN_SOURCE), sizeof(TOKEN_SOURCE), 0 },
    { TokenType, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenStatistics, sizeof(TOKEN_STATISTICS), sizeof(TOKEN_STATISTICS), CLASS_ANY_ADDRESS | CLASS_NO_LENGTH },
    { TokenSessionId, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenSandBoxInert, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenOrigin, sizeof(TOKEN_ORIGIN), sizeof(TOKEN_ORIGIN), 0 },
    { TokenElevationType, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenElevation, sizeof(ULONG), sizeof(ULONG), CLASS_EXACT },
    { TokenHasRestrictions, sizeof(BOOLEAN), sizeof(BOOLEAN), 0 },
    { TokenVirtualizationAllowed, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenVirtualizationEnabled, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenUIAccess, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenMandatoryPolicy, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenIsAppContainer, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenAppContainerNumber, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenUserClaimAttributes, sizeof(CLAIM_SECURITY_ATTRIBUTES_INFORMATION), 16, CLASS_ANY_ADDRESS | CLASS_CLEARS },
    { TokenDeviceClaimAttributes, sizeof(CLAIM_SECURITY_ATTRIBUTES_INFORMATION), 16, CLASS_ANY_ADDRESS | CLASS_CLEARS },
    { TokenDeviceGroups, sizeof(TOKEN_GROUPS), sizeof(ULONG), CLASS_ANY_ADDRESS },
    { TokenProcessTrustLevel, sizeof(PSID), sizeof(ULONG), CLASS_ANY_ADDRESS | CLASS_NO_LENGTH },
    { TokenPrivateNameSpace, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenSingletonAttributes, sizeof(CLAIM_SECURITY_ATTRIBUTES_INFORMATION), 16, CLASS_ANY_ADDRESS | CLASS_CLEARS },
    { TokenIsSandboxed, sizeof(ULONG), sizeof(ULONG), 0 },
    { TokenIsAppSilo, sizeof(ULONG), sizeof(ULONG), 0 },
};

static
BOOLEAN
IsFilledWith(
    _In_ PUCHAR Buffer,
    _In_ ULONG Length,
    _In_ UCHAR Value)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        if (Buffer[Index] != Value) return FALSE;
    return TRUE;
}

static
VOID
CheckTokenSizes(
    _In_ PCSTR Name,
    _In_ HANDLE Token,
    _In_ BOOL Wow64)
{
    ULONG64 Space[16];
    PUCHAR Buffer = (PUCHAR)Space;
    NTSTATUS Status, Expected;
    ULONG Index, Size, Length;
    const TOKEN_SIZE_CASE *Case;

    for (Index = 0; Index < RTL_NUMBER_OF(TokenSizeCases); Index++)
    {
        Case = &TokenSizeCases[Index];
        Size = Wow64 ? Case->Size32 : Case->Size;
        Expected = (Case->Flags & CLASS_EXACT) ? STATUS_INFO_LENGTH_MISMATCH : STATUS_BUFFER_TOO_SMALL;

        Length = NO_LENGTH;
        Status = NtQueryInformationToken(Token, Case->Class, NULL, 0, &Length);
        ok(Status == Expected, "%s class %d: no buffer returned 0x%lx\n", Name, Case->Class, Status);
        ok(Length == Size, "%s class %d: no buffer needs %lu, expected %lu\n", Name, Case->Class, Length, Size);

        memset(Space, UNTOUCHED, sizeof(Space));
        Length = NO_LENGTH;
        Status = NtQueryInformationToken(Token, Case->Class, Buffer, Size - 1, &Length);
        ok(Status == Expected, "%s class %d: one byte short returned 0x%lx\n", Name, Case->Class, Status);
        ok(Length == Size, "%s class %d: one byte short needs %lu\n", Name, Case->Class, Length);
        ok(IsFilledWith(Buffer, sizeof(Space), UNTOUCHED), "%s class %d: one byte short was written to\n", Name, Case->Class);

        Length = NO_LENGTH;
        Status = NtQueryInformationToken(Token, Case->Class, Buffer, Size, &Length);
        ok(Status == STATUS_SUCCESS, "%s class %d: the exact length returned 0x%lx\n", Name, Case->Class, Status);
        ok(Length == Size, "%s class %d: the exact length gave %lu\n", Name, Case->Class, Length);
        ok(IsFilledWith(Buffer + Size, sizeof(Space) - Size, UNTOUCHED), "%s class %d: wrote past the end\n", Name, Case->Class);

        memset(Space, UNTOUCHED, sizeof(Space));
        Length = NO_LENGTH;
        Status = NtQueryInformationToken(Token, Case->Class, Buffer, Size + 8, &Length);
        ok(Status == ((Case->Flags & CLASS_EXACT) ? STATUS_INFO_LENGTH_MISMATCH : STATUS_SUCCESS),
           "%s class %d: a longer buffer returned 0x%lx\n", Name, Case->Class, Status);
        ok(Length == Size, "%s class %d: a longer buffer gave %lu\n", Name, Case->Class, Length);
        if (Wow64)
        {
            ok(IsFilledWith(Buffer + Size, 8, (Case->Flags & CLASS_CLEARS) ? 0 : UNTOUCHED),
               "%s class %d: wrong bytes after the answer\n", Name, Case->Class);
        }
        ok(IsFilledWith(Buffer + Size + 8, sizeof(Space) - Size - 8, UNTOUCHED), "%s class %d: wrote past a longer buffer\n", Name, Case->Class);

        if (!Wow64)
            continue;

        Status = NtQueryInformationToken(Token, Case->Class, Buffer + 1, Size, &Length);
        ok(Status == ((Case->Flags & CLASS_ANY_ADDRESS) ? STATUS_SUCCESS : STATUS_DATATYPE_MISALIGNMENT),
           "%s class %d: an unaligned buffer returned 0x%lx\n", Name, Case->Class, Status);
        Status = NtQueryInformationToken(Token, Case->Class, Buffer, Size, NULL);
        ok(Status == ((Case->Flags & CLASS_NO_LENGTH) ? STATUS_SUCCESS : STATUS_ACCESS_VIOLATION),
           "%s class %d: no return length returned 0x%lx\n", Name, Case->Class, Status);
    }
}

static
VOID
CheckRefusedTokenClasses(
    _In_ PCSTR Name,
    _In_ HANDLE Token,
    _In_ BOOL Wow64)
{
    static const ULONG Refused[] =
    {
        TokenImpersonationLevel, TokenSessionReference, TokenRestrictedUserClaimAttributes,
        TokenRestrictedDeviceClaimAttributes, TokenRestrictedDeviceGroups, TokenChildProcessFlags,
        TokenIsLessPrivilegedAppContainer
    };
    ULONG Buffer[16], Index, Length;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(Refused); Index++)
    {
        Length = NO_LENGTH;
        Status = NtQueryInformationToken(Token, Refused[Index], NULL, 0, &Length);
        ok(Status == STATUS_INVALID_INFO_CLASS, "%s class %lu: no buffer returned 0x%lx\n", Name, Refused[Index], Status);
        ok(Length == NO_LENGTH, "%s class %lu: length %lu\n", Name, Refused[Index], Length);
        Status = NtQueryInformationToken(Token, Refused[Index], Buffer, sizeof(Buffer), &Length);
        ok(Status == STATUS_INVALID_INFO_CLASS, "%s class %lu: returned 0x%lx\n", Name, Refused[Index], Status);
    }

    /* Windows 11 has no answer to this one for a 32-bit program */
    Status = NtQueryInformationToken(Token, TokenIsRestricted, Buffer, sizeof(ULONG), &Length);
    ok(Status == (Wow64 ? STATUS_INVALID_INFO_CLASS : STATUS_SUCCESS), "%s: TokenIsRestricted returned 0x%lx\n", Name, Status);
}

static
PVOID
AskToken(
    _In_ HANDLE Token,
    _In_ ULONG Class,
    _Out_ PULONG Needed,
    _Out_ PULONG Returned)
{
    PUCHAR Buffer;
    NTSTATUS Status;

    *Needed = *Returned = 0;
    Status = NtQueryInformationToken(Token, Class, NULL, 0, Needed);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "class %lu: no buffer returned 0x%lx\n", Class, Status);
    if (Status != STATUS_BUFFER_TOO_SMALL) return NULL;

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, *Needed);
    if (!Buffer) return NULL;
    memset(Buffer, UNTOUCHED, *Needed);

    Status = NtQueryInformationToken(Token, Class, Buffer, *Needed - 1, Returned);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "class %lu: one byte short returned 0x%lx\n", Class, Status);
    ok(*Returned == *Needed, "class %lu: one byte short needs %lu, not %lu\n", Class, *Returned, *Needed);

    Status = NtQueryInformationToken(Token, Class, Buffer, *Needed, Returned);
    ok(Status == STATUS_SUCCESS, "class %lu: returned 0x%lx\n", Class, Status);
    if (NT_SUCCESS(Status)) return Buffer;

    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    return NULL;
}

static
VOID
CheckSameSids(
    _In_ PCSTR Name,
    _In_ PSID_AND_ATTRIBUTES Sids,
    _In_ PSID_AND_ATTRIBUTES Wanted,
    _In_ ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        ok(RtlEqualSid(Sids[Index].Sid, Wanted[Index].Sid), "%s: SID %lu differs\n", Name, Index);
        ok(Sids[Index].Attributes == Wanted[Index].Attributes, "%s: SID %lu has attributes 0x%lx, not 0x%lx\n",
           Name, Index, Sids[Index].Attributes, Wanted[Index].Attributes);
    }
}

static
VOID
CheckSidHash(
    _In_ PCSTR Name,
    _In_opt_ PSID_AND_ATTRIBUTES_HASH Hash,
    _In_ PSID_AND_ATTRIBUTES Wanted,
    _In_ ULONG Count)
{
    SID_AND_ATTRIBUTES_HASH Own;

    ok(Hash != NULL, "%s: no hash\n", Name);
    if (!Hash) return;

    ok(Hash->SidCount == Count, "%s: %lu SIDs, not %lu\n", Name, Hash->SidCount, Count);
    if (Hash->SidCount != Count) return;

    CheckSameSids(Name, Hash->SidAttr, Wanted, Count);
    /* Windows 11 leaves the hash of an empty list unwritten */
    if (Count == 0) return;
    RtlSidHashInitialize(Hash->SidAttr, Count, &Own);
    ok(!memcmp(Hash->Hash, Own.Hash, sizeof(Own.Hash)), "%s: wrong hash\n", Name);
}

/* The two classes that answer with most of the token, checked against the classes that answer with a part of it */
static
VOID
CheckCompoundTokenClasses(
    _In_ PCSTR Name,
    _In_ HANDLE Token,
    _In_opt_ PSID Package,
    _In_ ULONG CapabilityCount,
    _In_ BOOL Wow64)
{
    PTOKEN_GROUPS_AND_PRIVILEGES Both;
    PTOKEN_ACCESS_INFORMATION Access;
    PTOKEN_GROUPS Groups, Restricted, Capabilities;
    PTOKEN_PRIVILEGES Privileges;
    PTOKEN_USER User;
    ULONG Needed, Returned, Index, Number = 0, Length;
    PSID_AND_ATTRIBUTES Holders;
    NTSTATUS Status;

    winetest_push_context("%s", Name);

    User = AskToken(Token, TokenUser, &Needed, &Returned);
    Groups = AskToken(Token, TokenGroups, &Needed, &Returned);
    Restricted = AskToken(Token, TokenRestrictedSids, &Needed, &Returned);
    Privileges = AskToken(Token, TokenPrivileges, &Needed, &Returned);
    Capabilities = AskToken(Token, TokenCapabilities, &Needed, &Returned);
    Holders = Groups ? RtlAllocateHeap(RtlGetProcessHeap(), 0, (Groups->GroupCount + 1) * sizeof(*Holders)) : NULL;
    if (!User || !Groups || !Restricted || !Privileges || !Capabilities || !Holders)
    {
        ok(FALSE, "the token does not answer\n");
        goto Done;
    }

    ok(Capabilities->GroupCount == CapabilityCount, "%lu capabilities\n", Capabilities->GroupCount);
    CheckTokenClass(TokenCapabilities, (PUCHAR)Capabilities, Returned);
    Holders[0] = User->User;
    for (Index = 0; Index < Groups->GroupCount; Index++)
        Holders[Index + 1] = Groups->Groups[Index];

    Both = AskToken(Token, TokenGroupsAndPrivileges, &Needed, &Returned);
    if (Both)
    {
        CheckTokenClass(TokenGroupsAndPrivileges, (PUCHAR)Both, Needed);
        ok(Both->SidCount == Groups->GroupCount + 1, "%lu SIDs for %lu groups\n", Both->SidCount, Groups->GroupCount);
        if (Both->SidCount == Groups->GroupCount + 1)
            CheckSameSids("Sids", Both->Sids, Holders, Both->SidCount);
        ok(Both->RestrictedSidCount == Restricted->GroupCount, "%lu restricted SIDs\n", Both->RestrictedSidCount);
        if (Both->RestrictedSidCount == Restricted->GroupCount)
            CheckSameSids("RestrictedSids", Both->RestrictedSids, Restricted->Groups, Both->RestrictedSidCount);
        ok(Both->PrivilegeCount == Privileges->PrivilegeCount, "%lu privileges\n", Both->PrivilegeCount);
        ok(Both->PrivilegeLength == Both->PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES), "privilege length %lu\n", Both->PrivilegeLength);
        if (Both->PrivilegeCount == Privileges->PrivilegeCount)
            ok(!memcmp(Both->Privileges, Privileges->Privileges, Both->PrivilegeLength), "the privileges differ\n");
        if (Wow64)
        {
            ok(Returned == sizeof(*Both) + Both->SidLength + Both->RestrictedSidLength + Both->PrivilegeCount,
               "length %lu for %lu + %lu bytes of SIDs and %lu privileges\n",
               Returned, Both->SidLength, Both->RestrictedSidLength, Both->PrivilegeCount);
            Status = NtQueryInformationToken(Token, TokenGroupsAndPrivileges, NULL, Needed, &Length);
            ok(Status == STATUS_INVALID_PARAMETER, "a length without a buffer returned 0x%lx\n", Status);
        }
        else
        {
            ok(Returned == Needed, "length %lu, not %lu\n", Returned, Needed);
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Both);
    }

    Access = AskToken(Token, TokenAccessInformation, &Needed, &Returned);
    if (Access)
    {
        ok(Returned == Needed, "access information length %lu, not %lu\n", Returned, Needed);
        if (Wow64)
        {
            ok((ULONG_PTR)Access->SecurityAttributes == 0xCCCCCCCC, "SecurityAttributes was written: %p\n", Access->SecurityAttributes);
            Access->SecurityAttributes = NULL;
        }
        CheckTokenClass(TokenAccessInformation, (PUCHAR)Access, Returned);
        CheckSidHash("SidHash", Access->SidHash, Holders, Groups->GroupCount + 1);
        CheckSidHash("RestrictedSidHash", Access->RestrictedSidHash, Restricted->Groups, Restricted->GroupCount);
        CheckSidHash("CapabilitiesHash", Access->CapabilitiesHash, Capabilities->Groups, Capabilities->GroupCount);
        ok(Access->Privileges->PrivilegeCount == Privileges->PrivilegeCount, "%lu privileges\n", Access->Privileges->PrivilegeCount);
        if (Access->Privileges->PrivilegeCount == Privileges->PrivilegeCount)
        {
            ok(!memcmp(Access->Privileges->Privileges, Privileges->Privileges, Privileges->PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES)),
               "the privileges differ\n");
        }
        ok(Access->TokenType == TokenPrimary, "type %d\n", Access->TokenType);
        ok(!Access->PackageSid == !Package, "package SID %p\n", Access->PackageSid);
        if (Access->PackageSid && Package)
            ok(RtlEqualSid(Access->PackageSid, Package), "another package SID\n");
        Status = NtQueryInformationToken(Token, TokenAppContainerNumber, &Number, sizeof(Number), &Length);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok(Access->AppContainerNumber == Number && !Number == !Package, "container number %lu, not %lu\n", Access->AppContainerNumber, Number);
        ok(Access->TrustLevelSid == NULL, "trust level %p\n", Access->TrustLevelSid);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Access);
    }

Done:
    if (User) RtlFreeHeap(RtlGetProcessHeap(), 0, User);
    if (Groups) RtlFreeHeap(RtlGetProcessHeap(), 0, Groups);
    if (Restricted) RtlFreeHeap(RtlGetProcessHeap(), 0, Restricted);
    if (Privileges) RtlFreeHeap(RtlGetProcessHeap(), 0, Privileges);
    if (Capabilities) RtlFreeHeap(RtlGetProcessHeap(), 0, Capabilities);
    if (Holders) RtlFreeHeap(RtlGetProcessHeap(), 0, Holders);
    winetest_pop_context();
}

static
VOID
CheckTokenAuditPolicy(
    _In_ HANDLE Token)
{
    UCHAR Policy[64];
    BOOLEAN WasEnabled, Ignored;
    ULONG Length = NO_LENGTH;
    NTSTATUS Status;

    Status = RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, FALSE, FALSE, &WasEnabled);
    if (!NT_SUCCESS(Status)) WasEnabled = FALSE;

    Status = NtQueryInformationToken(Token, TokenAuditPolicy, Policy, sizeof(Policy), &Length);
    ok_ntstatus(Status, STATUS_PRIVILEGE_NOT_HELD);
    ok_long(Length, NO_LENGTH);

    Status = RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, TRUE, FALSE, &Ignored);
    if (!NT_SUCCESS(Status))
    {
        skip("No SeSecurityPrivilege\n");
        return;
    }

    Status = NtQueryInformationToken(Token, TokenAuditPolicy, NULL, 0, &Length);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
    ok_long(Length, 30);
    Status = NtQueryInformationToken(Token, TokenAuditPolicy, Policy, 29, &Length);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
    memset(Policy, UNTOUCHED, sizeof(Policy));
    Length = NO_LENGTH;
    Status = NtQueryInformationToken(Token, TokenAuditPolicy, Policy, sizeof(Policy), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Length, 30);
    ok(IsFilledWith(Policy, 30, 0), "the token has an audit policy\n");
    ok(IsFilledWith(Policy + 30, sizeof(Policy) - 30, UNTOUCHED), "wrote past the audit policy\n");

    RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, WasEnabled, FALSE, &Ignored);
}

static
VOID
CheckLinkedTokenLengths(
    _In_ HANDLE Token)
{
    ULONG64 Space[2];
    ULONG Index, Length;
    NTSTATUS Status;

    for (Index = 0; Index <= sizeof(Space); Index++)
    {
        if (Index == sizeof(TOKEN_LINKED_TOKEN)) continue;
        Length = NO_LENGTH;
        Status = NtQueryInformationToken(Token, TokenLinkedToken, Space, Index, &Length);
        ok(Status == STATUS_INFO_LENGTH_MISMATCH, "TokenLinkedToken with %lu bytes returned 0x%lx\n", Index, Status);
        ok(Length == sizeof(TOKEN_LINKED_TOKEN), "TokenLinkedToken with %lu bytes needs %lu\n", Index, Length);
    }
}

static
VOID
TestAllTokenClasses(
    _In_ HANDLE Token)
{
    typedef NTSTATUS (NTAPI *PFN_CREATE_LOW_BOX)(PHANDLE, HANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PSID, ULONG, PSID_AND_ATTRIBUTES, ULONG, PHANDLE);
    PFN_CREATE_LOW_BOX CreateLowBox = (PFN_CREATE_LOW_BOX)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateLowBoxToken");
    struct { SID Sid; ULONG Rest[7]; } Package = {{SID_REVISION, 8, {SECURITY_APP_PACKAGE_AUTHORITY}, {SECURITY_APP_PACKAGE_BASE_RID}}, {1, 2, 3, 4, 5, 6, 7}};
    struct { SID Sid; ULONG Rest; } Client = {{SID_REVISION, 2, {SECURITY_APP_PACKAGE_AUTHORITY}, {SECURITY_CAPABILITY_BASE_RID}}, 1};
    struct { SID Sid; ULONG Rest; } Server = {{SID_REVISION, 2, {SECURITY_APP_PACKAGE_AUTHORITY}, {SECURITY_CAPABILITY_BASE_RID}}, 2};
    SID World = {SID_REVISION, 1, {SECURITY_WORLD_SID_AUTHORITY}, {SECURITY_WORLD_RID}};
    SID_AND_ATTRIBUTES Capabilities[2] = {{&Client.Sid, SE_GROUP_ENABLED}, {&Server.Sid, SE_GROUP_ENABLED}};
    TOKEN_GROUPS Restricting = {1, {{&World, 0}}};
    OBJECT_ATTRIBUTES Attributes;
    HANDLE LowBox, Restricted;
    BOOL Wow64 = FALSE;
    DECLSPEC_ALIGN(4) BOOLEAN Value;
    ULONG Length;
    NTSTATUS Status;

    IsWow64Process(GetCurrentProcess(), &Wow64);

    CheckTokenSizes("own", Token, Wow64);
    CheckRefusedTokenClasses("own", Token, Wow64);
    CheckCompoundTokenClasses("own", Token, NULL, 0, Wow64);
    CheckTokenAuditPolicy(Token);
    CheckLinkedTokenLengths(Token);

    Status = NtFilterToken(Token, 0, NULL, NULL, &Restricting, &Restricted);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        CheckTokenSizes("restricted", Restricted, Wow64);
        CheckCompoundTokenClasses("restricted", Restricted, NULL, 0, Wow64);
        Value = UNTOUCHED;
        Status = NtQueryInformationToken(Restricted, TokenHasRestrictions, &Value, sizeof(Value), &Length);
        ok(Status == STATUS_SUCCESS && Value == TRUE, "TokenHasRestrictions returned 0x%lx, value %u\n", Status, Value);
        NtClose(Restricted);
    }

    if (!CreateLowBox)
    {
        skip("No NtCreateLowBoxToken\n");
        return;
    }

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Status = CreateLowBox(&LowBox, Token, TOKEN_ALL_ACCESS, &Attributes, &Package.Sid, RTL_NUMBER_OF(Capabilities), Capabilities, 0, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    CheckTokenSizes("low box", LowBox, Wow64);
    CheckRefusedTokenClasses("low box", LowBox, Wow64);
    CheckCompoundTokenClasses("low box", LowBox, &Package.Sid, RTL_NUMBER_OF(Capabilities), Wow64);
    NtClose(LowBox);
}

START_TEST(NtQueryInformationToken)
{
    NTSTATUS Status;
    HANDLE Token;
    PVOID Dummy;
    ULONG DummyReturnLength;
    BOOL Wow64 = FALSE;

    IsWow64Process(GetCurrentProcess(), &Wow64);

    /* ReturnLength is NULL */
    Status = NtQueryInformationToken(NULL,
                                     TokenUser,
                                     NULL,
                                     0,
                                     NULL);
    ok_ntstatus(Status, Wow64 ? STATUS_INVALID_HANDLE : STATUS_ACCESS_VIOLATION);

    /* We don't give any token here */
    Status = NtQueryInformationToken(NULL,
                                     TokenUser,
                                     &Dummy,
                                     0,
                                     &DummyReturnLength);
    ok_ntstatus(Status, STATUS_INVALID_HANDLE);

    Token = OpenCurrentToken();
    if (!Token)
        return;

    /* Class 0 is unused on Windows */
    Status = NtQueryInformationToken(Token,
                                     0,
                                     &Dummy,
                                     0,
                                     &DummyReturnLength);
    ok_ntstatus(Status, STATUS_INVALID_INFO_CLASS);

    /* We give a bogus info class */
    Status = NtQueryInformationToken(Token,
                                     0xa0a,
                                     &Dummy,
                                     0,
                                     &DummyReturnLength);
    ok_ntstatus(Status, STATUS_INVALID_INFO_CLASS);

    /* Now perform tests for each class */
    QueryTokenUserTests(Token);
    QueryTokenGroupsTests(Token);
    QueryTokenPrivilegesTests(Token);
    QueryTokenOwnerTests(Token);
    QueryTokenPrimaryGroupTests(Token);
    QueryTokenDefaultDaclTests(Token);
    QueryTokenSourceTests(Token);
    QueryTokenTypeTests(Token);
    QueryTokenImpersonationTests(Token);
    QueryTokenStatisticsTests(Token);
    QueryTokenPrivilegesAndGroupsTests(Token);
    QueryTokenRestrictedSidsTest(Token);
    QueryTokenSessionIdTests(Token);
    QueryTokenIsSandboxInert(Token);
    QueryTokenOriginTests(Token);
    QueryTokenLinkedTokenTests(Token);
    TestAllTokenClasses(Token);

    NtClose(Token);
    TestSystemProcessTokenClasses();
}
