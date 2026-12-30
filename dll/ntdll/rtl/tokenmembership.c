/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether a token's groups hold a security identifier
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

static
NTSTATUS
RtlpQueryTokenBuffer(
    _In_ HANDLE Token,
    _In_ TOKEN_INFORMATION_CLASS Class,
    _Out_ PVOID *Buffer)
{
    ULONG Length = 0;
    NTSTATUS Status;

    *Buffer = NULL;
    Status = NtQueryInformationToken(Token, Class, NULL, 0, &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL && !NT_SUCCESS(Status))
        return Status;
    *Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
    if (!*Buffer)
        return STATUS_NO_MEMORY;
    Status = NtQueryInformationToken(Token, Class, *Buffer, Length, &Length);
    if (!NT_SUCCESS(Status))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, *Buffer);
        *Buffer = NULL;
    }
    return Status;
}

static
BOOLEAN
RtlpSidCountsInGroups(
    _In_ PTOKEN_GROUPS Groups,
    _In_ PSID Sid)
{
    ULONG Index;

    for (Index = 0; Index < Groups->GroupCount; Index++)
    {
        if ((Groups->Groups[Index].Attributes & SE_GROUP_ENABLED) &&
            !(Groups->Groups[Index].Attributes & SE_GROUP_USE_FOR_DENY_ONLY) &&
            RtlEqualSid(Groups->Groups[Index].Sid, Sid))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static
NTSTATUS
RtlpCheckTokenMembership(
    _In_ HANDLE Token,
    _In_ PSID SidToCheck,
    _Out_ PBOOLEAN IsMember)
{
    PTOKEN_USER User;
    PTOKEN_GROUPS Groups;
    PTOKEN_GROUPS Restricted;
    BOOLEAN Member;
    NTSTATUS Status;

    Status = RtlpQueryTokenBuffer(Token, TokenUser, (PVOID*)&User);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlpQueryTokenBuffer(Token, TokenGroups, (PVOID*)&Groups);
    if (!NT_SUCCESS(Status))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, User);
        return Status;
    }
    Status = RtlpQueryTokenBuffer(Token, TokenRestrictedSids, (PVOID*)&Restricted);
    if (NT_SUCCESS(Status))
    {
        Member = (RtlEqualSid(User->User.Sid, SidToCheck) &&
                  !(User->User.Attributes & SE_GROUP_USE_FOR_DENY_ONLY)) ||
                 RtlpSidCountsInGroups(Groups, SidToCheck);
        *IsMember = Member && (Restricted->GroupCount == 0 || RtlpSidCountsInGroups(Restricted, SidToCheck));
        RtlFreeHeap(RtlGetProcessHeap(), 0, Restricted);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Groups);
    RtlFreeHeap(RtlGetProcessHeap(), 0, User);
    return Status;
}

static
NTSTATUS
RtlpCheckMembershipToken(
    _In_ HANDLE Token,
    _In_ SECURITY_IMPERSONATION_LEVEL LowestLevel,
    _In_ PSID SidToCheck,
    _In_ ULONG Flags,
    _Out_ PBOOLEAN IsMember)
{
    SECURITY_IMPERSONATION_LEVEL Level;
    ULONG IsContainer = 0;
    ULONG Length;
    NTSTATUS Status;

    if (LowestLevel != SecurityAnonymous)
    {
        Status = NtQueryInformationToken(Token, TokenImpersonationLevel, &Level, sizeof(Level), &Length);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Level < LowestLevel)
            return STATUS_BAD_IMPERSONATION_LEVEL;
    }

    Status = NtQueryInformationToken(Token, TokenIsAppContainer, &IsContainer, sizeof(IsContainer), &Length);
    if (!NT_SUCCESS(Status))
        return Status;

    /* An app container counts only for a caller that names one of the flags */
    /* TODO: a less privileged container needs CTMF_INCLUDE_LPAC; the kernel does not tell its kind to user mode, so any flag does */
    if (IsContainer && Flags == 0)
        return STATUS_SUCCESS;

    return RtlpCheckTokenMembership(Token, SidToCheck, IsMember);
}

NTSTATUS
NTAPI
RtlCheckTokenMembershipEx(
    _In_opt_ HANDLE TokenHandle,
    _In_ PSID SidToCheck,
    _In_ ULONG Flags,
    _Out_ PBOOLEAN IsMember)
{
    SECURITY_IMPERSONATION_LEVEL LowestLevel = SecurityImpersonation;
    TOKEN_TYPE Type;
    HANDLE Token;
    ULONG Length;
    NTSTATUS Status;

    if (!IsMember || !SidToCheck || (Flags & ~CTMF_VALID_FLAGS))
        return STATUS_INVALID_PARAMETER;
    *IsMember = FALSE;

    if (TokenHandle)
    {
        Status = NtQueryInformationToken(TokenHandle, TokenType, &Type, sizeof(Type), &Length);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Type != TokenImpersonation)
            return STATUS_NO_IMPERSONATION_TOKEN;
        return RtlpCheckMembershipToken(TokenHandle, SecurityIdentification, SidToCheck, Flags, IsMember);
    }

    Status = NtOpenThreadTokenEx(NtCurrentThread(), TOKEN_QUERY, FALSE, 0, &Token);
    if (Status == STATUS_NO_TOKEN)
    {
        LowestLevel = SecurityAnonymous;
        Status = NtOpenProcessTokenEx(NtCurrentProcess(), TOKEN_QUERY, 0, &Token);
    }
    if (!NT_SUCCESS(Status))
        return Status;

    Status = RtlpCheckMembershipToken(Token, LowestLevel, SidToCheck, Flags, IsMember);
    NtClose(Token);
    return Status;
}
