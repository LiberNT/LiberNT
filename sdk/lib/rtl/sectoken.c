/*
 * PROJECT:     LiberNT runtime library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a token allows its holder to put into a security descriptor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#define NDEBUG
#include <debug.h>

/* The caller frees the information with RtlFreeHeap */
NTSTATUS
NTAPI
RtlpSecurityQueryToken(
    _In_opt_ HANDLE Token,
    _In_ TOKEN_INFORMATION_CLASS Class,
    _Out_ PVOID *Information)
{
    NTSTATUS Status;
    ULONG Size = 0;
    PVOID Buffer;

    *Information = NULL;
    if (Token == NULL) return STATUS_NO_TOKEN;

    Status = NtQueryInformationToken(Token, Class, NULL, 0, &Size);
    if (Status != STATUS_BUFFER_TOO_SMALL) return NT_SUCCESS(Status) ? STATUS_INVALID_PARAMETER : Status;
    if (Size == 0) return STATUS_INVALID_PARAMETER;

    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    if (Buffer == NULL) return STATUS_NO_MEMORY;

    Status = NtQueryInformationToken(Token, Class, Buffer, Size, &Size);
    if (!NT_SUCCESS(Status))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        return Status;
    }
    *Information = Buffer;
    return STATUS_SUCCESS;
}

/* STATUS_PRIVILEGE_NOT_HELD unless the privilege is enabled in the token */
NTSTATUS
NTAPI
RtlpSecurityCheckPrivilege(
    _In_opt_ HANDLE Token,
    _In_ ULONG Privilege)
{
    PRIVILEGE_SET Required = {0};
    PTOKEN_PRIVILEGES Held;
    BOOLEAN Enabled = FALSE;
    NTSTATUS Status;
    ULONG i;

    if (Token == NULL) return STATUS_NO_TOKEN;

    Required.PrivilegeCount = 1;
    Required.Control = PRIVILEGE_SET_ALL_NECESSARY;
    Required.Privilege[0].Luid = RtlConvertUlongToLuid(Privilege);
    Status = NtPrivilegeCheck(Token, &Required, &Enabled);
    if (Status == STATUS_NO_IMPERSONATION_TOKEN)
    {
        /* NtPrivilegeCheck takes no primary token */
        Status = RtlpSecurityQueryToken(Token, TokenPrivileges, (PVOID *)&Held);
        if (!NT_SUCCESS(Status)) return Status;

        for (i = 0; i < Held->PrivilegeCount && !Enabled; i++)
        {
            Enabled = RtlEqualLuid(&Held->Privileges[i].Luid, &Required.Privilege[0].Luid) &&
                      (Held->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED) != 0;
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Held);
    }
    if (!NT_SUCCESS(Status)) return Status;
    return Enabled ? STATUS_SUCCESS : STATUS_PRIVILEGE_NOT_HELD;
}

/* A token may name its user, a group marked as an owner, or anybody once the restore privilege is enabled */
NTSTATUS
NTAPI
RtlpSecurityValidateOwner(
    _In_opt_ HANDLE Token,
    _In_ PSID Owner)
{
    BOOLEAN Allowed = FALSE;
    PTOKEN_GROUPS Groups;
    PTOKEN_USER User;
    NTSTATUS Status;
    ULONG i;

    ASSERT(RtlValidSid(Owner));

    Status = RtlpSecurityQueryToken(Token, TokenUser, (PVOID *)&User);
    if (!NT_SUCCESS(Status)) return Status;
    Allowed = RtlEqualSid(User->User.Sid, Owner);
    RtlFreeHeap(RtlGetProcessHeap(), 0, User);
    if (Allowed) return STATUS_SUCCESS;

    Status = RtlpSecurityQueryToken(Token, TokenGroups, (PVOID *)&Groups);
    if (!NT_SUCCESS(Status)) return Status;
    for (i = 0; i < Groups->GroupCount && !Allowed; i++)
    {
        Allowed = (Groups->Groups[i].Attributes & (SE_GROUP_OWNER | SE_GROUP_USE_FOR_DENY_ONLY)) == SE_GROUP_OWNER &&
                  RtlEqualSid(Groups->Groups[i].Sid, Owner);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Groups);
    if (Allowed) return STATUS_SUCCESS;

    Status = RtlpSecurityCheckPrivilege(Token, SE_RESTORE_PRIVILEGE);
    return Status == STATUS_PRIVILEGE_NOT_HELD ? STATUS_INVALID_OWNER : Status;
}
