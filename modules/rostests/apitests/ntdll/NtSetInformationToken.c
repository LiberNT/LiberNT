/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:         Tests for the NtSetInformationToken API
 * COPYRIGHT:       Copyright 2022 George Bișoc <george.bisoc@reactos.org>
 *                  Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static
HANDLE
OpenCurrentToken(VOID)
{
    BOOL Success;
    HANDLE Token;

    Success = OpenProcessToken(GetCurrentProcess(),
                               TOKEN_READ | TOKEN_DUPLICATE | TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID,
                               &Token);
    if (!Success)
    {
        ok(0, "OpenProcessToken() has failed to get the process' token (error code: %lu)!\n", GetLastError());
        return NULL;
    }

    return Token;
}

static
PTOKEN_DEFAULT_DACL
QueryOriginalDefaultDacl(
    _In_ HANDLE Token,
    _Out_ PULONG DaclLength)
{
    NTSTATUS Status;
    PTOKEN_DEFAULT_DACL Dacl;
    ULONG BufferLength;

    *DaclLength = 0;

    Status = NtQueryInformationToken(Token,
                                     TokenDefaultDacl,
                                     NULL,
                                     0,
                                     &BufferLength);
    if (!NT_SUCCESS(Status) && (Status != STATUS_BUFFER_TOO_SMALL))
    {
        ok(0, "Failed to query buffer length, STATUS_BUFFER_TOO_SMALL has to be expected (Status code %lx)!\n", Status);
        return NULL;
    }

    Dacl = RtlAllocateHeap(RtlGetProcessHeap(), 0, BufferLength);
    if (!Dacl)
    {
        ok(0, "Failed to allocate from heap for token default DACL (required buffer length %lu)!\n", BufferLength);
        return NULL;
    }

    Status = NtQueryInformationToken(Token,
                                     TokenDefaultDacl,
                                     Dacl,
                                     BufferLength,
                                     &BufferLength);
    if (!NT_SUCCESS(Status))
    {
        ok(0, "Failed to query default DACL (Status code %lx)!\n", Status);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Dacl);
        return NULL;
    }

    *DaclLength = BufferLength;
    return Dacl;
}

static
PACL
CreateNewDefaultDacl(
    _Out_ PULONG DaclLength)
{
    NTSTATUS Status;
    PACL Dacl;
    ULONG Length;
    PSID LocalSystemSid;
    static SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};

    *DaclLength = 0;

    Status = RtlAllocateAndInitializeSid(&NtAuthority,
                                         1,
                                         SECURITY_LOCAL_SYSTEM_RID,
                                         0, 0, 0, 0, 0, 0, 0,
                                         &LocalSystemSid);
    if (!NT_SUCCESS(Status))
    {
        ok(0, "Failed to allocate Local System SID (Status code %lx)!\n", Status);
        return NULL;
    }

    Length = sizeof(ACL) +
                 sizeof(ACCESS_ALLOWED_ACE) + RtlLengthSid(LocalSystemSid);

    Dacl = RtlAllocateHeap(RtlGetProcessHeap(),
                           HEAP_ZERO_MEMORY,
                           Length);
    if (!Dacl)
    {
        ok(0, "Failed to allocate from heap for DACL!\n");
        RtlFreeHeap(RtlGetProcessHeap(), 0, LocalSystemSid);
        return NULL;
    }

    Status = RtlCreateAcl(Dacl,
                          Length,
                          ACL_REVISION);
    if (!NT_SUCCESS(Status))
    {
        ok(0, "Failed to create ACL (Status code %lx)!\n", Status);
        RtlFreeHeap(RtlGetProcessHeap(), 0, LocalSystemSid);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Dacl);
        return NULL;
    }

    Status = RtlAddAccessAllowedAce(Dacl,
                                    ACL_REVISION,
                                    GENERIC_ALL,
                                    LocalSystemSid);
    if (!NT_SUCCESS(Status))
    {
        ok(0, "Failed to add access allowed ACE (Status code %lx)!\n", Status);
        RtlFreeHeap(RtlGetProcessHeap(), 0, LocalSystemSid);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Dacl);
        return NULL;
    }

    *DaclLength = Length;
    RtlFreeHeap(RtlGetProcessHeap(), 0, LocalSystemSid);
    return Dacl;
}

static
VOID
SetTokenDefaultDaclTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    PACL NewDacl;
    TOKEN_DEFAULT_DACL NewDefaultDacl;
    PTOKEN_DEFAULT_DACL DefaultDacl;
    ULONG OriginalDaclLength, NewDaclLength;

    /*
     * Query the original DACL of the token first,
     * we don't want to leave the token tampered
     * later on.
     */
    DefaultDacl = QueryOriginalDefaultDacl(Token, &OriginalDaclLength);
    if (!DefaultDacl)
    {
        ok(0, "Failed to query token's default DACL!\n");
        return;
    }

    /* Allocate new DACL */
    NewDacl = CreateNewDefaultDacl(&NewDaclLength);
    if (!DefaultDacl)
    {
        ok(0, "Failed to allocate buffer for new DACL!\n");
        RtlFreeHeap(RtlGetProcessHeap(), 0, DefaultDacl);
        return;
    }

    NewDefaultDacl.DefaultDacl = NewDacl;

    /*
     * Set a new DACL for the token.
     */
    Status = NtSetInformationToken(Token,
                                   TokenDefaultDacl,
                                   &NewDefaultDacl,
                                   NewDaclLength);
    ok_ntstatus(Status, STATUS_SUCCESS);

    /* Now set the original DACL */
    Status = NtSetInformationToken(Token,
                                   TokenDefaultDacl,
                                   DefaultDacl,
                                   OriginalDaclLength);
    ok_ntstatus(Status, STATUS_SUCCESS);

    RtlFreeHeap(RtlGetProcessHeap(), 0, DefaultDacl);
    RtlFreeHeap(RtlGetProcessHeap(), 0, NewDacl);
}

static
VOID
SetTokenSessionIdTests(
    _In_ HANDLE Token)
{
    NTSTATUS Status;
    ULONG SessionId, OriginalSessionId, QueriedSessionId, Length;
    HANDLE Caller = NULL, Target = NULL, Previous = NULL;
    TOKEN_PRIVILEGES Privileges;
    BOOL Success, Impersonating = FALSE;
    DWORD Error;

    Status = NtQueryInformationToken(Token, TokenSessionId, &OriginalSessionId,
                                     sizeof(OriginalSessionId), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    SessionId = OriginalSessionId ^ 1;
    Success = OpenThreadToken(GetCurrentThread(), TOKEN_IMPERSONATE, TRUE, &Previous);
    Error = GetLastError();
    if (!Success && Error != ERROR_NO_TOKEN)
    {
        ok(FALSE, "OpenThreadToken failed: %lu\n", Error);
        return;
    }
    Success = DuplicateTokenEx(Token, TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES | TOKEN_IMPERSONATE,
                              NULL, SecurityImpersonation, TokenImpersonation, &Caller);
    ok(Success, "Caller token duplication failed: %lu\n", GetLastError());
    if (!Success) goto Done;
    Success = DuplicateTokenEx(Token, TOKEN_QUERY | TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID,
                              NULL, SecurityImpersonation, TokenPrimary, &Target);
    ok(Success, "Target token duplication failed: %lu\n", GetLastError());
    if (!Success) goto Done;
    Success = AdjustTokenPrivileges(Caller, TRUE, NULL, 0, NULL, NULL);
    ok(Success, "Disabling private caller privileges failed: %lu\n", GetLastError());
    if (!Success) goto Done;
    Success = SetThreadToken(NULL, Caller);
    ok(Success, "Setting caller token failed: %lu\n", GetLastError());
    if (!Success) goto Done;
    Impersonating = TRUE;
    Status = NtSetInformationToken(Target, TokenSessionId, &SessionId, sizeof(SessionId));
    ok_ntstatus(Status, STATUS_PRIVILEGE_NOT_HELD);
    Status = NtQueryInformationToken(Target, TokenSessionId, &QueriedSessionId,
                                     sizeof(QueriedSessionId), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok(QueriedSessionId == OriginalSessionId, "Denied update changed session %lu to %lu\n",
           OriginalSessionId, QueriedSessionId);

    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Success = LookupPrivilegeValue(NULL, SE_TCB_NAME, &Privileges.Privileges[0].Luid);
    ok(Success, "SeTcbPrivilege lookup failed: %lu\n", GetLastError());
    if (!Success) goto Done;
    Success = AdjustTokenPrivileges(Caller, FALSE, &Privileges, 0, NULL, NULL);
    Error = GetLastError();
    ok(Success, "Enabling private caller TCB privilege failed: %lu\n", Error);
    if (!Success) goto Done;
    if (Error == ERROR_NOT_ALL_ASSIGNED)
    {
        skip("The caller has no SeTcbPrivilege for the privileged session cases\n");
        goto Done;
    }
    ok(Error == ERROR_SUCCESS, "Enabling SeTcbPrivilege returned %lu\n", Error);
    if (Error != ERROR_SUCCESS) goto Done;
    Status = NtSetInformationToken(Token, TokenSessionId, &SessionId, sizeof(SessionId));
    ok_ntstatus(Status, STATUS_TOKEN_ALREADY_IN_USE);
    Status = NtQueryInformationToken(Token, TokenSessionId, &QueriedSessionId,
                                     sizeof(QueriedSessionId), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok(QueriedSessionId == OriginalSessionId, "Assigned token session changed to %lu\n", QueriedSessionId);
    Status = NtSetInformationToken(Token, TokenSessionId, &OriginalSessionId, sizeof(OriginalSessionId));
    ok_ntstatus(Status, STATUS_TOKEN_ALREADY_IN_USE);
    Status = NtSetInformationToken(Target, TokenSessionId, &SessionId, sizeof(SessionId));
    ok_ntstatus(Status, STATUS_SUCCESS);
    Status = NtQueryInformationToken(Target, TokenSessionId, &QueriedSessionId,
                                     sizeof(QueriedSessionId), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok(QueriedSessionId == SessionId, "Private token session %lu expected %lu\n", QueriedSessionId, SessionId);

Done:
    if (Impersonating)
    {
        Success = SetThreadToken(NULL, Previous);
        ok(Success, "Restoring caller token failed: %lu\n", GetLastError());
    }
    if (Target) CloseHandle(Target);
    if (Caller) CloseHandle(Caller);
    if (Previous) CloseHandle(Previous);
}

static
VOID
SetTokenBadPointerTests(
    _In_ HANDLE Token)
{
    TOKEN_MANDATORY_LABEL Label;
    TOKEN_OWNER Owner;
    NTSTATUS Status;

    Owner.Owner = (PSID)(ULONG_PTR)0x10;
    Status = NtSetInformationToken(Token, TokenOwner, &Owner, sizeof(Owner));
    ok_ntstatus(Status, STATUS_ACCESS_VIOLATION);

    Label.Label.Sid = (PSID)(ULONG_PTR)0x10;
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    Status = NtSetInformationToken(Token, TokenIntegrityLevel, &Label, sizeof(Label));
    ok_ntstatus(Status, STATUS_ACCESS_VIOLATION);
}

static
VOID
SetTokenNullSidTests(
    _In_ HANDLE Token)
{
    TOKEN_PRIMARY_GROUP Group;
    TOKEN_MANDATORY_LABEL Label;
    TOKEN_OWNER Owner;
    NTSTATUS Status;

    Owner.Owner = NULL;
    Status = NtSetInformationToken(Token, TokenOwner, &Owner, sizeof(Owner));
    ok_ntstatus(Status, STATUS_ACCESS_VIOLATION);

    Group.PrimaryGroup = NULL;
    Status = NtSetInformationToken(Token, TokenPrimaryGroup, &Group, sizeof(Group));
    ok_ntstatus(Status, STATUS_ACCESS_VIOLATION);

    Label.Label.Sid = NULL;
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    Status = NtSetInformationToken(Token, TokenIntegrityLevel, &Label, sizeof(Label));
    ok_ntstatus(Status, STATUS_ACCESS_VIOLATION);
}

static
VOID
SetTokenEmptyLabelTests(
    _In_ HANDLE Token)
{
    static SID_IDENTIFIER_AUTHORITY MandatoryAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    UCHAR Buffer[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    PTOKEN_MANDATORY_LABEL Queried = (PTOKEN_MANDATORY_LABEL)Buffer;
    ULONG EmptySid[FIELD_OFFSET(SID, SubAuthority) / sizeof(ULONG)];
    TOKEN_MANDATORY_LABEL Label;
    HANDLE Copy;
    ULONG Length;
    NTSTATUS Status;

    if (!DuplicateTokenEx(Token, TOKEN_QUERY | TOKEN_ADJUST_DEFAULT, NULL, SecurityImpersonation, TokenPrimary, &Copy))
    {
        ok(0, "DuplicateTokenEx failed with %lu\n", GetLastError());
        return;
    }

    RtlInitializeSid((PSID)EmptySid, &MandatoryAuthority, 0);
    Label.Label.Sid = (PSID)EmptySid;
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    Status = NtSetInformationToken(Copy, TokenIntegrityLevel, &Label, sizeof(Label));
    ok_ntstatus(Status, STATUS_SUCCESS);

    Status = NtQueryInformationToken(Copy, TokenIntegrityLevel, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(RtlEqualMemory(RtlIdentifierAuthoritySid(Queried->Label.Sid), &MandatoryAuthority, sizeof(MandatoryAuthority)),
           "the label left the mandatory label authority\n");
        ok(*RtlSubAuthorityCountSid(Queried->Label.Sid) == 1, "label has %u sub-authorities\n",
           *RtlSubAuthorityCountSid(Queried->Label.Sid));
        if (*RtlSubAuthorityCountSid(Queried->Label.Sid) == 1)
            ok_eq_ulong(*RtlSubAuthoritySid(Queried->Label.Sid, 0), (ULONG)SECURITY_MANDATORY_UNTRUSTED_RID);
    }

    CloseHandle(Copy);
}

static
HANDLE
DuplicatePrimaryToken(
    _In_ HANDLE Token)
{
    HANDLE Copy;

    if (!DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Copy))
    {
        ok(0, "DuplicateTokenEx failed with %lu\n", GetLastError());
        return NULL;
    }

    return Copy;
}

/* The privileges of the process depend on who runs the test, so the refusals are checked with none */
static
BOOL
DropPrivileges(
    _In_ HANDLE Token)
{
    HANDLE Caller;
    BOOL Success;

    Success = DuplicateTokenEx(Token, TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES | TOKEN_IMPERSONATE,
                               NULL, SecurityImpersonation, TokenImpersonation, &Caller);
    ok(Success, "DuplicateTokenEx failed with %lu\n", GetLastError());
    if (!Success) return FALSE;

    Success = AdjustTokenPrivileges(Caller, TRUE, NULL, 0, NULL, NULL) && SetThreadToken(NULL, Caller);
    ok(Success, "Impersonating without privileges failed with %lu\n", GetLastError());
    CloseHandle(Caller);
    return Success;
}

static
PVOID
QueryTokenAlloc(
    _In_ HANDLE Token,
    _In_ TOKEN_INFORMATION_CLASS Class)
{
    NTSTATUS Status;
    PVOID Buffer;
    ULONG Length = 0;

    Status = NtQueryInformationToken(Token, Class, NULL, 0, &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL || Length == 0)
    {
        ok(0, "Size query of class %d returned 0x%lx\n", Class, Status);
        return NULL;
    }

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
    if (!Buffer)
    {
        ok(0, "Failed to allocate %lu bytes\n", Length);
        return NULL;
    }

    Status = NtQueryInformationToken(Token, Class, Buffer, Length, &Length);
    if (!NT_SUCCESS(Status))
    {
        ok(0, "Query of class %d returned 0x%lx\n", Class, Status);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        return NULL;
    }

    return Buffer;
}

static
VOID
SetTokenOwnerAndPrimaryGroupTests(
    _In_ HANDLE Token)
{
    static SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    ULONG Foreign[(FIELD_OFFSET(SID, SubAuthority) + 4 * sizeof(ULONG)) / sizeof(ULONG)];
    PTOKEN_USER User = NULL;
    PTOKEN_GROUPS Groups = NULL;
    PTOKEN_OWNER QueriedOwner;
    PTOKEN_PRIMARY_GROUP QueriedGroup;
    TOKEN_OWNER Owner;
    TOKEN_PRIMARY_GROUP Group;
    PSID NotOwner = NULL, CanOwn = NULL;
    HANDLE Copy;
    NTSTATUS Status;
    ULONG i;

    Copy = DuplicatePrimaryToken(Token);
    if (!Copy) return;

    User = QueryTokenAlloc(Copy, TokenUser);
    Groups = QueryTokenAlloc(Copy, TokenGroups);
    if (!User || !Groups) goto Done;

    for (i = 0; i < Groups->GroupCount; i++)
    {
        ULONG Attributes = Groups->Groups[i].Attributes;

        if (Attributes & (SE_GROUP_USE_FOR_DENY_ONLY | SE_GROUP_INTEGRITY | SE_GROUP_LOGON_ID)) continue;
        if (!(Attributes & SE_GROUP_ENABLED)) continue;
        if (RtlEqualSid(Groups->Groups[i].Sid, User->User.Sid)) continue;

        if ((Attributes & SE_GROUP_OWNER) && !CanOwn) CanOwn = Groups->Groups[i].Sid;
        if (!(Attributes & SE_GROUP_OWNER) && !NotOwner) NotOwner = Groups->Groups[i].Sid;
    }

    RtlInitializeSid((PSID)Foreign, &NtAuthority, 4);
    *RtlSubAuthoritySid((PSID)Foreign, 0) = SECURITY_NT_NON_UNIQUE;
    *RtlSubAuthoritySid((PSID)Foreign, 1) = 0x4c4e5401;
    *RtlSubAuthoritySid((PSID)Foreign, 2) = 0x4c4e5402;
    *RtlSubAuthoritySid((PSID)Foreign, 3) = 0x4c4e5403;

    Owner.Owner = User->User.Sid;
    Status = NtSetInformationToken(Copy, TokenOwner, &Owner, sizeof(Owner));
    ok_ntstatus(Status, STATUS_SUCCESS);

    if (CanOwn)
    {
        Owner.Owner = CanOwn;
        Status = NtSetInformationToken(Copy, TokenOwner, &Owner, sizeof(Owner));
        ok_ntstatus(Status, STATUS_SUCCESS);

        Owner.Owner = User->User.Sid;
        Status = NtSetInformationToken(Copy, TokenOwner, &Owner, sizeof(Owner));
        ok_ntstatus(Status, STATUS_SUCCESS);
    }
    else
    {
        skip("The token has no group that may own objects\n");
    }

    Owner.Owner = (PSID)Foreign;
    Status = NtSetInformationToken(Copy, TokenOwner, &Owner, sizeof(Owner));
    ok_ntstatus(Status, STATUS_INVALID_OWNER);

    if (NotOwner)
    {
        Owner.Owner = NotOwner;
        Status = NtSetInformationToken(Copy, TokenOwner, &Owner, sizeof(Owner));
        ok_ntstatus(Status, STATUS_INVALID_OWNER);
    }
    else
    {
        skip("The token has no enabled group without SE_GROUP_OWNER\n");
    }

    QueriedOwner = QueryTokenAlloc(Copy, TokenOwner);
    if (QueriedOwner)
    {
        ok(RtlEqualSid(QueriedOwner->Owner, User->User.Sid), "A refused owner replaced the user\n");
        RtlFreeHeap(RtlGetProcessHeap(), 0, QueriedOwner);
    }

    if (!NotOwner) goto Done;

    Group.PrimaryGroup = NotOwner;
    Status = NtSetInformationToken(Copy, TokenPrimaryGroup, &Group, sizeof(Group));
    ok_ntstatus(Status, STATUS_SUCCESS);

    Group.PrimaryGroup = (PSID)Foreign;
    Status = NtSetInformationToken(Copy, TokenPrimaryGroup, &Group, sizeof(Group));
    ok_ntstatus(Status, STATUS_INVALID_PRIMARY_GROUP);

    QueriedGroup = QueryTokenAlloc(Copy, TokenPrimaryGroup);
    if (QueriedGroup)
    {
        ok(RtlEqualSid(QueriedGroup->PrimaryGroup, NotOwner), "A refused primary group replaced the group\n");
        RtlFreeHeap(RtlGetProcessHeap(), 0, QueriedGroup);
    }

    Group.PrimaryGroup = User->User.Sid;
    Status = NtSetInformationToken(Copy, TokenPrimaryGroup, &Group, sizeof(Group));
    ok_ntstatus(Status, STATUS_SUCCESS);

Done:
    if (Groups) RtlFreeHeap(RtlGetProcessHeap(), 0, Groups);
    if (User) RtlFreeHeap(RtlGetProcessHeap(), 0, User);
    CloseHandle(Copy);
}

static
VOID
SetTokenIntegrityLevelTests(
    _In_ HANDLE Token)
{
    static SID_IDENTIFIER_AUTHORITY MandatoryAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    static SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    ULONG LabelSid[(FIELD_OFFSET(SID, SubAuthority) + sizeof(ULONG)) / sizeof(ULONG)];
    ULONG OtherSid[(FIELD_OFFSET(SID, SubAuthority) + sizeof(ULONG)) / sizeof(ULONG)];
    PTOKEN_MANDATORY_LABEL Queried;
    TOKEN_MANDATORY_LABEL Label;
    HANDLE Copy;
    NTSTATUS Status;

    Copy = DuplicatePrimaryToken(Token);
    if (!Copy) return;

    RtlInitializeSid((PSID)LabelSid, &MandatoryAuthority, 1);
    *RtlSubAuthoritySid((PSID)LabelSid, 0) = SECURITY_MANDATORY_LOW_RID;
    Label.Label.Sid = (PSID)LabelSid;
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    Status = NtSetInformationToken(Copy, TokenIntegrityLevel, &Label, sizeof(Label));
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) goto Done;

    if (!DropPrivileges(Token)) goto Done;
    *RtlSubAuthoritySid((PSID)LabelSid, 0) = SECURITY_MANDATORY_MEDIUM_RID;
    Status = NtSetInformationToken(Copy, TokenIntegrityLevel, &Label, sizeof(Label));
    ok_ntstatus(Status, STATUS_PRIVILEGE_NOT_HELD);
    RevertToSelf();

    RtlInitializeSid((PSID)OtherSid, &NtAuthority, 1);
    *RtlSubAuthoritySid((PSID)OtherSid, 0) = SECURITY_LOCAL_SYSTEM_RID;
    Label.Label.Sid = (PSID)OtherSid;
    Status = NtSetInformationToken(Copy, TokenIntegrityLevel, &Label, sizeof(Label));
    ok_ntstatus(Status, STATUS_INVALID_LABEL);

    Queried = QueryTokenAlloc(Copy, TokenIntegrityLevel);
    if (Queried)
    {
        ok(RtlEqualMemory(RtlIdentifierAuthoritySid(Queried->Label.Sid), &MandatoryAuthority, sizeof(MandatoryAuthority)),
           "the label left the mandatory label authority\n");
        ok(*RtlSubAuthorityCountSid(Queried->Label.Sid) == 1, "label has %u sub-authorities\n",
           *RtlSubAuthorityCountSid(Queried->Label.Sid));
        if (*RtlSubAuthorityCountSid(Queried->Label.Sid) == 1)
            ok(*RtlSubAuthoritySid(Queried->Label.Sid, 0) <= SECURITY_MANDATORY_LOW_RID,
               "label rose to 0x%lx\n", *RtlSubAuthoritySid(Queried->Label.Sid, 0));
        RtlFreeHeap(RtlGetProcessHeap(), 0, Queried);
    }

Done:
    CloseHandle(Copy);
}

static
VOID
SetTokenPrivilegedClassTraces(
    _In_ HANDLE Token)
{
    TOKEN_MANDATORY_POLICY Policy;
    TOKEN_ORIGIN Origin;
    ULONG Value, Length;
    HANDLE Copy;
    NTSTATUS Status;

    Copy = DuplicatePrimaryToken(Token);
    if (!Copy) return;

    Status = NtQueryInformationToken(Copy, TokenMandatoryPolicy, &Policy, sizeof(Policy), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = NtSetInformationToken(Copy, TokenMandatoryPolicy, &Policy, sizeof(Policy));
        trace("TokenMandatoryPolicy returned 0x%lx\n", Status);
    }

    if (!DropPrivileges(Token))
    {
        CloseHandle(Copy);
        return;
    }

    Status = NtQueryInformationToken(Copy, TokenOrigin, &Origin, sizeof(Origin), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = NtSetInformationToken(Copy, TokenOrigin, &Origin, sizeof(Origin));
        ok_ntstatus(Status, STATUS_PRIVILEGE_NOT_HELD);
    }

    Value = 1;
    Status = NtSetInformationToken(Copy, TokenVirtualizationAllowed, &Value, sizeof(Value));
    ok_ntstatus(Status, STATUS_PRIVILEGE_NOT_HELD);

    Value = 1;
    Status = NtSetInformationToken(Copy, TokenVirtualizationEnabled, &Value, sizeof(Value));
    ok_ntstatus(Status, STATUS_SUCCESS);

    Value = 1;
    Status = NtSetInformationToken(Copy, TokenUIAccess, &Value, sizeof(Value));
    ok_ntstatus(Status, STATUS_PRIVILEGE_NOT_HELD);

    RevertToSelf();
    CloseHandle(Copy);
}

static
VOID
SetTokenLengthTests(
    _In_ HANDLE Token)
{
    static const struct { ULONG Class; ULONG Size; } Cases[] =
    {
        { TokenSessionId, sizeof(ULONG) },
        { TokenSessionReference, sizeof(ULONG) },
        { TokenOrigin, sizeof(TOKEN_ORIGIN) },
        { TokenVirtualizationAllowed, sizeof(ULONG) },
        { TokenVirtualizationEnabled, sizeof(ULONG) },
        { TokenUIAccess, sizeof(ULONG) },
        { TokenMandatoryPolicy, sizeof(ULONG) },
    };
    ULONG64 Space[2] = {0};
    TOKEN_LINKED_TOKEN Linked;
    ULONG Index, Length;
    NTSTATUS Status;
    HANDLE Copy;

    Copy = DuplicatePrimaryToken(Token);
    if (!Copy) return;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        for (Length = 0; Length <= sizeof(Space); Length++)
        {
            if (Length == Cases[Index].Size) continue;
            Status = NtSetInformationToken(Copy, Cases[Index].Class, Space, Length);
            ok(Status == STATUS_INFO_LENGTH_MISMATCH, "class %lu with %lu bytes returned 0x%lx\n", Cases[Index].Class, Length, Status);
        }

        Status = NtSetInformationToken(Copy, Cases[Index].Class, NULL, sizeof(Space));
        ok(Status == STATUS_INFO_LENGTH_MISMATCH, "class %lu without a buffer returned 0x%lx\n", Cases[Index].Class, Status);
        Status = NtSetInformationToken(Copy, Cases[Index].Class, (PUCHAR)Space + 1, sizeof(Space) - 1);
        ok(Status == STATUS_DATATYPE_MISALIGNMENT, "class %lu, unaligned and too long, returned 0x%lx\n", Cases[Index].Class, Status);
        Status = NtSetInformationToken(NULL, Cases[Index].Class, Space, sizeof(Space));
        ok(Status == STATUS_INVALID_HANDLE, "class %lu, no token and too long, returned 0x%lx\n", Cases[Index].Class, Status);
    }

    for (Length = 0; Length < sizeof(Linked); Length++)
    {
        Status = NtSetInformationToken(Copy, TokenLinkedToken, Space, Length);
        ok(Status == STATUS_INFO_LENGTH_MISMATCH, "TokenLinkedToken with %lu bytes returned 0x%lx\n", Length, Status);
    }

    Linked.LinkedToken = Token;
    Status = NtSetInformationToken(Copy, TokenLinkedToken, &Linked, sizeof(Linked));
    ok_ntstatus(Status, STATUS_PRIVILEGE_NOT_HELD);

    CloseHandle(Copy);
}

START_TEST(NtSetInformationToken)
{
    NTSTATUS Status;
    ULONG DummyReturnLength = 0;
    HANDLE Token;
    BOOL Wow64 = FALSE;

    IsWow64Process(GetCurrentProcess(), &Wow64);

    /* Everything else is NULL */
    Status = NtSetInformationToken(NULL,
                                   TokenOwner,
                                   NULL,
                                   0);
    ok_ntstatus(Status, Wow64 ? STATUS_INFO_LENGTH_MISMATCH : STATUS_INVALID_HANDLE);

    /* We don't give a token */
    Status = NtSetInformationToken(NULL,
                                   TokenOwner,
                                   NULL,
                                   DummyReturnLength);
    ok_ntstatus(Status, Wow64 ? STATUS_INFO_LENGTH_MISMATCH : STATUS_INVALID_HANDLE);

    Token = OpenCurrentToken();

    /* We give a bogus token class */
    Status = NtSetInformationToken(Token,
                                   0xa0a,
                                   NULL,
                                   DummyReturnLength);
    ok_ntstatus(Status, STATUS_INVALID_INFO_CLASS);

    /* Now perform tests for each class */
    SetTokenDefaultDaclTests(Token);
    SetTokenSessionIdTests(Token);
    SetTokenBadPointerTests(Token);
    SetTokenNullSidTests(Token);
    SetTokenEmptyLabelTests(Token);
    SetTokenOwnerAndPrimaryGroupTests(Token);
    SetTokenIntegrityLevelTests(Token);
    SetTokenPrivilegedClassTraces(Token);
    SetTokenLengthTests(Token);

    CloseHandle(Token);
}
