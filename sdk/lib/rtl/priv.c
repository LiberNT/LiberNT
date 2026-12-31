/*
 * COPYRIGHT:         See COPYING in the top level directory
 * PROJECT:           ReactOS system libraries
 * FILE:              lib/rtl/priv.c
 * PURPOSE:           Security related functions and Security Objects
 * PROGRAMMER:        Eric Kohl
 *                    Pierre Schweitzer (pierre@reactos.org)
 * COPYRIGHT:         Copyright 2026 LiberNT
 */

#include <rtl.h>
#define NDEBUG
#include <debug.h>

#define TAG_PRIVILEGE 'vrPR'
#define RTLP_RESTORE_PRIVILEGES 0x1
#define RTLP_RESTORE_TOKEN      0x2
#define RTLP_PRIVILEGE_ACCESS (TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY)

typedef struct _RTLP_PRIVILEGE_STATE
{
    HANDLE Token;
    HANDLE OldThreadToken;
    PTOKEN_PRIVILEGES OldPrivileges;
    ULONG Flags;
    TOKEN_PRIVILEGES Privileges;
} RTLP_PRIVILEGE_STATE, *PRTLP_PRIVILEGE_STATE;

static
NTSTATUS
RtlpSetThreadToken(
    _In_opt_ HANDLE Token)
{
    return ZwSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
}

NTSTATUS
NTAPI
RtlImpersonateSelfEx(
    _In_ SECURITY_IMPERSONATION_LEVEL ImpersonationLevel,
    _In_ ACCESS_MASK AdditionalAccess,
    _Out_opt_ PHANDLE ThreadToken)
{
    SECURITY_QUALITY_OF_SERVICE Quality;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE ProcessToken, Token;
    NTSTATUS Status;

    PAGED_CODE_RTL();
    if (AdditionalAccess != 0 && ThreadToken == NULL)
        return STATUS_INVALID_PARAMETER_2;

    Status = ZwOpenProcessToken(NtCurrentProcess(), TOKEN_DUPLICATE, &ProcessToken);
    if (!NT_SUCCESS(Status))
        return Status;

    Quality.Length = sizeof(Quality);
    Quality.ImpersonationLevel = ImpersonationLevel;
    Quality.ContextTrackingMode = SECURITY_DYNAMIC_TRACKING;
    Quality.EffectiveOnly = FALSE;
    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Quality;

    Status = ZwDuplicateToken(ProcessToken, TOKEN_IMPERSONATE | AdditionalAccess, &ObjectAttributes, FALSE,
                              TokenImpersonation, &Token);
    ZwClose(ProcessToken);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = RtlpSetThreadToken(Token);
    if (NT_SUCCESS(Status) && ThreadToken != NULL)
        *ThreadToken = Token;
    else
        ZwClose(Token);
    return Status;
}

NTSTATUS
NTAPI
RtlImpersonateSelf(
    _In_ SECURITY_IMPERSONATION_LEVEL ImpersonationLevel)
{
    return RtlImpersonateSelfEx(ImpersonationLevel, 0, NULL);
}

/* The new privileges take effect on a token of the thread's own, or on that of the process */
static
NTSTATUS
RtlpOpenPrivilegeToken(
    _In_ ULONG Flags,
    _Inout_ PRTLP_PRIVILEGE_STATE State)
{
    NTSTATUS Status;

    Status = ZwOpenThreadToken(NtCurrentThread(), RTLP_PRIVILEGE_ACCESS | TOKEN_IMPERSONATE, TRUE, &State->Token);
    if (NT_SUCCESS(Status))
    {
        if (!(Flags & (RTL_ACQUIRE_PRIVILEGE_REVERT | RTL_ACQUIRE_PRIVILEGE_PROCESS)))
        {
            State->Flags = RTLP_RESTORE_PRIVILEGES;
            return STATUS_SUCCESS;
        }

        State->OldThreadToken = State->Token;
        State->Token = NULL;
        Status = RtlpSetThreadToken(NULL);
        if (!NT_SUCCESS(Status))
            return Status;
        State->Flags = RTLP_RESTORE_TOKEN;
    }
    else if (Status != STATUS_NO_TOKEN)
    {
        return Status;
    }

    if (Flags & RTL_ACQUIRE_PRIVILEGE_PROCESS)
    {
        State->Flags |= RTLP_RESTORE_PRIVILEGES;
        return ZwOpenProcessToken(NtCurrentProcess(), RTLP_PRIVILEGE_ACCESS, &State->Token);
    }

    Status = RtlImpersonateSelfEx(SecurityDelegation, RTLP_PRIVILEGE_ACCESS, &State->Token);
    if (NT_SUCCESS(Status))
        State->Flags |= RTLP_RESTORE_TOKEN;
    return Status;
}

static
VOID
RtlpFreePrivilegeState(
    _In_ PRTLP_PRIVILEGE_STATE State)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (State->Flags & RTLP_RESTORE_TOKEN)
        Status = RtlpSetThreadToken(State->OldThreadToken);

    if (State->OldThreadToken != NULL)
        ZwClose(State->OldThreadToken);
    if (State->Token != NULL)
        ZwClose(State->Token);
    RtlpFreeMemory(State, TAG_PRIVILEGE);

    if (!NT_SUCCESS(Status))
        RtlRaiseStatus(Status);
}

NTSTATUS
NTAPI
RtlAcquirePrivilege(
    _In_reads_(NumPriv) PULONG Privilege,
    _In_ ULONG NumPriv,
    _In_ ULONG Flags,
    _Outptr_ PVOID *ReturnedState)
{
    PRTLP_PRIVILEGE_STATE State;
    ULONG Index, ListSize, Needed;
    NTSTATUS Status;

    PAGED_CODE_RTL();
    if (Flags & ~(RTL_ACQUIRE_PRIVILEGE_REVERT | RTL_ACQUIRE_PRIVILEGE_PROCESS))
        return STATUS_INVALID_PARAMETER;
    if (NumPriv == 0 || NumPriv > (MAXLONG - sizeof(*State)) / (2 * sizeof(LUID_AND_ATTRIBUTES)))
        return STATUS_NO_MEMORY;

    ListSize = FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges) + NumPriv * sizeof(LUID_AND_ATTRIBUTES);
    State = RtlpAllocateMemory(FIELD_OFFSET(RTLP_PRIVILEGE_STATE, Privileges) + 2 * ListSize, TAG_PRIVILEGE);
    if (State == NULL)
        return STATUS_NO_MEMORY;

    RtlZeroMemory(State, sizeof(*State));
    State->OldPrivileges = (PTOKEN_PRIVILEGES)((PUCHAR)&State->Privileges + ListSize);
    State->OldPrivileges->PrivilegeCount = 0;
    State->Privileges.PrivilegeCount = NumPriv;
    for (Index = 0; Index < NumPriv; Index++)
    {
        State->Privileges.Privileges[Index].Luid = RtlConvertUlongToLuid(Privilege[Index]);
        State->Privileges.Privileges[Index].Attributes = SE_PRIVILEGE_ENABLED;
    }

    Status = RtlpOpenPrivilegeToken(Flags, State);
    if (NT_SUCCESS(Status))
    {
        Status = ZwAdjustPrivilegesToken(State->Token, FALSE, &State->Privileges, ListSize, State->OldPrivileges, &Needed);
        if (Status == STATUS_NOT_ALL_ASSIGNED)
            Status = NumPriv == 1 ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(Status))
    {
        RtlpFreePrivilegeState(State);
        return Status;
    }

    *ReturnedState = State;
    return STATUS_SUCCESS;
}

VOID
NTAPI
RtlReleasePrivilege(
    _In_ PVOID ReturnedState)
{
    PRTLP_PRIVILEGE_STATE State = ReturnedState;
    NTSTATUS Status;

    PAGED_CODE_RTL();
    if (State->Flags & RTLP_RESTORE_PRIVILEGES)
    {
        Status = ZwAdjustPrivilegesToken(State->Token, FALSE, State->OldPrivileges, 0, NULL, NULL);
        if (!NT_SUCCESS(Status))
            RtlRaiseStatus(Status);
    }
    RtlpFreePrivilegeState(State);
}

NTSTATUS
NTAPI
RtlAdjustPrivilege(
    _In_ ULONG Privilege,
    _In_ BOOLEAN NewValue,
    _In_ BOOLEAN ForThread,
    _Out_ PBOOLEAN OldValue)
{
    TOKEN_PRIVILEGES New, Old;
    ULONG Needed;
    HANDLE Token;
    NTSTATUS Status;

    PAGED_CODE_RTL();
    if (ForThread)
        Status = ZwOpenThreadToken(NtCurrentThread(), RTLP_PRIVILEGE_ACCESS, FALSE, &Token);
    else
        Status = ZwOpenProcessToken(NtCurrentProcess(), RTLP_PRIVILEGE_ACCESS, &Token);
    if (!NT_SUCCESS(Status))
        return Status;

    New.PrivilegeCount = 1;
    New.Privileges[0].Luid = RtlConvertUlongToLuid(Privilege);
    New.Privileges[0].Attributes = NewValue ? SE_PRIVILEGE_ENABLED : 0;
    Old.PrivilegeCount = 0;
    Status = ZwAdjustPrivilegesToken(Token, FALSE, &New, sizeof(Old), &Old, &Needed);
    ZwClose(Token);
    if (Status == STATUS_NOT_ALL_ASSIGNED)
        return STATUS_PRIVILEGE_NOT_HELD;
    if (!NT_SUCCESS(Status))
        return Status;

    /* The old list is empty when the state did not change */
    if (Old.PrivilegeCount == 0)
        *OldValue = NewValue;
    else
        *OldValue = (Old.Privileges[0].Attributes & SE_PRIVILEGE_ENABLED) != 0;
    return STATUS_SUCCESS;
}

static
BOOLEAN
RtlpKeepPrivilege(
    _In_ const LUID *Luid,
    _In_reads_(Count) const ULONG *Keep,
    _In_ ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Luid->HighPart == 0 && Luid->LowPart == Keep[Index])
            return TRUE;
    }
    return FALSE;
}

NTSTATUS
NTAPI
RtlRemovePrivileges(
    _In_ HANDLE TokenHandle,
    _In_reads_opt_(PrivilegeCount) PULONG PrivilegesToKeep,
    _In_ ULONG PrivilegeCount)
{
    PTOKEN_PRIVILEGES Privileges = NULL;
    ULONG Size = 0, Index, Inner;
    NTSTATUS Status;

    PAGED_CODE_RTL();
    while ((Status = ZwQueryInformationToken(TokenHandle, TokenPrivileges, Privileges, Size, &Size)) == STATUS_BUFFER_TOO_SMALL)
    {
        if (Privileges != NULL)
            RtlpFreeMemory(Privileges, TAG_PRIVILEGE);
        Privileges = RtlpAllocateMemory(Size, TAG_PRIVILEGE);
        if (Privileges == NULL)
            return STATUS_NO_MEMORY;
    }
    if (!NT_SUCCESS(Status))
        goto Done;
    ASSERT(Privileges != NULL);

    for (Index = 0; Index < PrivilegeCount; Index++)
    {
        for (Inner = 0; Inner < Privileges->PrivilegeCount; Inner++)
        {
            if (RtlpKeepPrivilege(&Privileges->Privileges[Inner].Luid, &PrivilegesToKeep[Index], 1))
                break;
        }
        if (Inner == Privileges->PrivilegeCount)
        {
            Status = STATUS_NOT_ALL_ASSIGNED;
            goto Done;
        }
    }

    for (Index = 0; Index < Privileges->PrivilegeCount; Index++)
    {
        if (!RtlpKeepPrivilege(&Privileges->Privileges[Index].Luid, PrivilegesToKeep, PrivilegeCount))
            Privileges->Privileges[Index].Attributes = SE_PRIVILEGE_REMOVED;
    }
    Status = ZwAdjustPrivilegesToken(TokenHandle, FALSE, Privileges, Size, NULL, NULL);

Done:
    if (Privileges != NULL)
        RtlpFreeMemory(Privileges, TAG_PRIVILEGE);
    return Status;
}
