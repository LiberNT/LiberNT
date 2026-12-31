/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Adjusting the privileges and groups of a token
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE TYPES **************************************************************/

/* One change a request asks of one entry of the token */
typedef struct _SEP_TOKEN_CHANGE
{
    ULONG Index;
    ULONG Attributes;
} SEP_TOKEN_CHANGE, *PSEP_TOKEN_CHANGE;

/* PRIVATE FUNCTIONS **********************************************************/

static
ULONG
SepPrivilegeStateLength(
    _In_ ULONG Count)
{
    return (ULONG)(FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges) +
                   (SIZE_T)Count * sizeof(LUID_AND_ATTRIBUTES));
}

/*
 * Takes the privileges a caller asks to change out of its memory, so the
 * token is never adjusted from a buffer the caller can still rewrite.
 */
static
NTSTATUS
SepCaptureRequestedPrivileges(
    _In_ PTOKEN_PRIVILEGES NewState,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Out_ PULONG Count,
    _Outptr_result_maybenull_ PLUID_AND_ATTRIBUTES *Captured)
{
    PLUID_AND_ATTRIBUTES Array;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Entries = 0;
    SIZE_T Size;

    PAGED_CODE();

    *Count = 0;
    *Captured = NULL;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForRead(NewState,
                         FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges),
                         TYPE_ALIGNMENT(TOKEN_PRIVILEGES));
            Entries = NewState->PrivilegeCount;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status)) return Status;
    }
    else
    {
        Entries = NewState->PrivilegeCount;
    }

    if (Entries == 0) return STATUS_SUCCESS;

    if (Entries > SEP_MAX_PRIVILEGE_ENTRIES) return STATUS_INVALID_PARAMETER;

    Size = (SIZE_T)Entries * sizeof(LUID_AND_ATTRIBUTES);

    Array = ExAllocatePoolWithTag(PagedPool, Size, TAG_SE);
    if (Array == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(NewState->Privileges,
                         Size,
                         TYPE_ALIGNMENT(LUID_AND_ATTRIBUTES));
        }

        RtlCopyMemory(Array, NewState->Privileges, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Array, TAG_SE);
        return Status;
    }

    *Count = Entries;
    *Captured = Array;

    return STATUS_SUCCESS;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Enables, disables or removes privileges of a token. What was there before is
 * reported first, so a caller given too small a buffer finds the token
 * untouched and can ask again with the size it was told.
 */
NTSTATUS
NTAPI
NtAdjustPrivilegesToken(
    _In_ HANDLE TokenHandle,
    _In_ BOOLEAN DisableAllPrivileges,
    _In_opt_ PTOKEN_PRIVILEGES NewState,
    _In_ ULONG BufferLength,
    _Out_writes_bytes_to_opt_(BufferLength, *ReturnLength) PTOKEN_PRIVILEGES PreviousState,
    _Out_ PULONG ReturnLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    ACCESS_MASK Required = TOKEN_ADJUST_PRIVILEGES;
    PLUID_AND_ATTRIBUTES Request = NULL;
    PTOKEN_PRIVILEGES OldState = NULL;
    SEP_TOKEN_PRIVILEGES New;
    ULONG64 Allowed;
    BOOLEAN AllAssigned = TRUE;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG RequestCount = 0;
    ULONG ChangeCount = 0;
    ULONG MaxChanges;
    ULONG Needed;
    ULONG Index;
    PTOKEN Token;

    PAGED_CODE();

    /* Without a list and without being told to disable all, there is nothing
     * to act on */
    if (!DisableAllPrivileges && NewState == NULL)
        return STATUS_INVALID_PARAMETER;

    /* Reading back what was there is a read of the token */
    if (PreviousState != NULL) Required |= TOKEN_QUERY;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            if (PreviousState != NULL)
            {
                ProbeForWrite(PreviousState,
                              BufferLength,
                              TYPE_ALIGNMENT(TOKEN_PRIVILEGES));
            }

            if (ReturnLength != NULL) ProbeForWriteUlong(ReturnLength);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status)) return Status;
    }

    Status = ObReferenceObjectByHandle(TokenHandle,
                                       Required,
                                       SeTokenObjectType,
                                       PreviousMode,
                                       (PVOID *)&Token,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    if (!DisableAllPrivileges)
    {
        Status = SepCaptureRequestedPrivileges(NewState,
                                               PreviousMode,
                                               &RequestCount,
                                               &Request);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Token);
            return Status;
        }
    }

    MaxChanges = DisableAllPrivileges ? 64 : RequestCount;
    OldState = ExAllocatePoolWithTag(PagedPool, SepPrivilegeStateLength(MaxChanges), TAG_SE);
    if (OldState == NULL)
    {
        if (Request != NULL) ExFreePoolWithTag(Request, TAG_SE);
        ObDereferenceObject(Token);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    SepAcquireTokenLockExclusive(Token);

    New = Token->Privileges;
    Allowed = SepPrivilegesAllowedByIntegrity(Token);
    ASSERT((New.Enabled & ~Allowed) == 0);

    if (DisableAllPrivileges)
    {
        ChangeCount = SepCountPrivileges(New.Enabled);
        SepListPrivileges(&New, New.Enabled, OldState->Privileges);
        New.Enabled = 0;
    }

    for (Index = 0; Index < RequestCount; Index++)
    {
        ULONG64 Bit = SepPrivilegeBit(&Request[Index].Luid);

        if (!(New.Present & Bit))
        {
            AllAssigned = FALSE;
        }
        else if (Request[Index].Attributes & SE_PRIVILEGE_REMOVED)
        {
            New.Present &= ~Bit;
            New.Enabled &= ~Bit;
            New.EnabledByDefault &= ~Bit;
        }
        else if (!(Request[Index].Attributes & SE_PRIVILEGE_ENABLED) != !(New.Enabled & Bit))
        {
            ASSERT(ChangeCount < MaxChanges);
            OldState->Privileges[ChangeCount].Luid = Request[Index].Luid;
            OldState->Privileges[ChangeCount].Attributes = SepPrivilegeAttributes(&New, Bit);
            ChangeCount++;

            /* One the integrity level forbids is still reported as a change */
            if (Bit & Allowed) New.Enabled ^= Bit;
            else AllAssigned = FALSE;
        }
    }

    ASSERT(ChangeCount <= MaxChanges);
    OldState->PrivilegeCount = ChangeCount;
    Needed = SepPrivilegeStateLength(max(ChangeCount, 1));

    if (PreviousState != NULL && BufferLength < Needed)
    {
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    else
    {
        Token->Privileges = New;
        SepNoteTokenPrivilegeFlags(Token);

        /* Windows 11 does not count the removal of a privilege as a change */
        if (ChangeCount != 0) ExAllocateLocallyUniqueId(&Token->ModifiedId);
    }

    SepReleaseTokenLock(Token);

    if (Request != NULL) ExFreePoolWithTag(Request, TAG_SE);
    ObDereferenceObject(Token);

    /* Without a previous state to report there is no length to report either */
    if (PreviousState != NULL && ReturnLength != NULL)
    {
        _SEH2_TRY
        {
            *ReturnLength = Needed;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
        }
        _SEH2_END;
    }

    /* A fault here can wait for a file system that is itself waiting for the token lock */
    if (PreviousState != NULL && NT_SUCCESS(Status))
    {
        _SEH2_TRY
        {
            RtlCopyMemory(PreviousState, OldState, SepPrivilegeStateLength(ChangeCount));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    ExFreePoolWithTag(OldState, TAG_SE);

    if (!NT_SUCCESS(Status)) return Status;
    return AllAssigned ? STATUS_SUCCESS : STATUS_NOT_ALL_ASSIGNED;
}

/*
 * Enables or disables groups of a token, or puts them all back to the state
 * they were created with. The token's user is its first entry and is not a
 * group, so it is never touched.
 */
NTSTATUS
NTAPI
NtAdjustGroupsToken(
    _In_ HANDLE TokenHandle,
    _In_ BOOLEAN ResetToDefault,
    _In_opt_ PTOKEN_GROUPS NewState,
    _In_opt_ ULONG BufferLength,
    _Out_writes_bytes_to_opt_(BufferLength, *ReturnLength) PTOKEN_GROUPS PreviousState,
    _When_(PreviousState != NULL, _Out_) PULONG ReturnLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    ACCESS_MASK Required = TOKEN_ADJUST_GROUPS;
    PSID_AND_ATTRIBUTES Request = NULL;
    PTOKEN_GROUPS OldState = NULL;
    PSEP_TOKEN_CHANGE Changes = NULL;
    BOOLEAN AllAssigned = TRUE;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG CapturedLength = 0;
    ULONG RequestCount = 0;
    ULONG ChangeCount = 0;
    ULONG SidsLength = 0;
    ULONG MaxChanges;
    ULONG Needed;
    ULONG Index;
    ULONG Entry;
    PTOKEN Token;
    PUCHAR Cursor;

    PAGED_CODE();

    if (!ResetToDefault && NewState == NULL) return STATUS_INVALID_PARAMETER;

    if (PreviousState != NULL) Required |= TOKEN_QUERY;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            if (PreviousState != NULL)
            {
                ProbeForWrite(PreviousState,
                              BufferLength,
                              TYPE_ALIGNMENT(TOKEN_GROUPS));
            }

            if (ReturnLength != NULL) ProbeForWriteUlong(ReturnLength);

            if (!ResetToDefault)
            {
                ProbeForRead(NewState,
                             FIELD_OFFSET(TOKEN_GROUPS, Groups),
                             TYPE_ALIGNMENT(TOKEN_GROUPS));
                RequestCount = NewState->GroupCount;
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        if (!NT_SUCCESS(Status)) return Status;
    }
    else if (!ResetToDefault)
    {
        RequestCount = NewState->GroupCount;
    }

    Status = ObReferenceObjectByHandle(TokenHandle,
                                       Required,
                                       SeTokenObjectType,
                                       PreviousMode,
                                       (PVOID *)&Token,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    if (!ResetToDefault && RequestCount != 0)
    {
        /* The identifiers arrive as pointers into the caller's memory, so the
         * whole array is taken out of it before the token is touched */
        Status = SeCaptureSidAndAttributesArray(NewState->Groups,
                                                RequestCount,
                                                PreviousMode,
                                                NULL,
                                                0,
                                                PagedPool,
                                                TRUE,
                                                &Request,
                                                &CapturedLength);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Token);
            return Status;
        }
    }

    SepAcquireTokenLockExclusive(Token);

    /* Entry zero is the user, so at most everything after it can change */
    MaxChanges = ResetToDefault ? Token->UserAndGroupCount : RequestCount;
    if (MaxChanges != 0)
    {
        Changes = ExAllocatePoolWithTag(PagedPool,
                                        (SIZE_T)MaxChanges * sizeof(SEP_TOKEN_CHANGE),
                                        TAG_SE);
        if (Changes == NULL)
        {
            SepReleaseTokenLock(Token);
            if (Request != NULL)
                SeReleaseSidAndAttributesArray(Request, PreviousMode, TRUE);
            ObDereferenceObject(Token);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }

    if (ResetToDefault)
    {
        for (Index = 1; Index < Token->UserAndGroupCount; Index++)
        {
            ULONG Attributes = Token->UserAndGroups[Index].Attributes;
            ULONG Wanted = Attributes & ~SE_GROUP_ENABLED;

            if ((Attributes & SE_GROUP_ENABLED_BY_DEFAULT) &&
                !(Attributes & SE_GROUP_USE_FOR_DENY_ONLY))
            {
                Wanted |= SE_GROUP_ENABLED;
            }

            if (Wanted == Attributes) continue;

            Changes[ChangeCount].Index = Index;
            Changes[ChangeCount].Attributes = Wanted;
            ChangeCount++;
        }
    }
    else
    {
        for (Entry = 0; Entry < RequestCount; Entry++)
        {
            BOOLEAN Found = FALSE;

            for (Index = 1; Index < Token->UserAndGroupCount; Index++)
            {
                ULONG Attributes = Token->UserAndGroups[Index].Attributes;

                if (!RtlEqualSid(Token->UserAndGroups[Index].Sid,
                                 Request[Entry].Sid))
                {
                    continue;
                }

                Found = TRUE;

                /* A group the token must always carry cannot be turned off */
                if ((Attributes & SE_GROUP_MANDATORY) &&
                    !(Request[Entry].Attributes & SE_GROUP_ENABLED))
                {
                    SepReleaseTokenLock(Token);
                    ExFreePoolWithTag(Changes, TAG_SE);
                    SeReleaseSidAndAttributesArray(Request, PreviousMode, TRUE);
                    ObDereferenceObject(Token);
                    return STATUS_CANT_DISABLE_MANDATORY;
                }

                if ((Attributes & SE_GROUP_USE_FOR_DENY_ONLY) &&
                    (Request[Entry].Attributes & SE_GROUP_ENABLED))
                {
                    SepReleaseTokenLock(Token);
                    ExFreePoolWithTag(Changes, TAG_SE);
                    SeReleaseSidAndAttributesArray(Request, PreviousMode, TRUE);
                    ObDereferenceObject(Token);
                    return STATUS_CANT_ENABLE_DENY_ONLY;
                }

                Changes[ChangeCount].Index = Index;

                if (Request[Entry].Attributes & SE_GROUP_ENABLED)
                    Changes[ChangeCount].Attributes = Attributes | SE_GROUP_ENABLED;
                else
                    Changes[ChangeCount].Attributes = Attributes & ~SE_GROUP_ENABLED;

                ChangeCount++;
                break;
            }

            /* TODO: a group the token does not carry is reported the way an
             * unheld privilege is, which Windows 11 has not been asked */
            if (!Found) AllAssigned = FALSE;
        }
    }

    /* The answer carries the identifiers themselves, not pointers into the
     * token, so it needs room for them after the array */
    for (Index = 0; Index < ChangeCount; Index++)
    {
        SidsLength += (ULONG)RtlLengthSid(
            Token->UserAndGroups[Changes[Index].Index].Sid);
    }

    Needed = (ULONG)(FIELD_OFFSET(TOKEN_GROUPS, Groups) +
                     (SIZE_T)ChangeCount * sizeof(SID_AND_ATTRIBUTES) +
                     SidsLength);

    if (PreviousState != NULL && BufferLength < Needed)
    {
        SepReleaseTokenLock(Token);

        if (Changes != NULL) ExFreePoolWithTag(Changes, TAG_SE);
        if (Request != NULL)
            SeReleaseSidAndAttributesArray(Request, PreviousMode, TRUE);
        ObDereferenceObject(Token);

        if (ReturnLength != NULL)
        {
            _SEH2_TRY
            {
                *ReturnLength = Needed;
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
            }
            _SEH2_END;
        }

        return STATUS_BUFFER_TOO_SMALL;
    }

    if (PreviousState != NULL)
    {
        OldState = ExAllocatePoolWithTag(PagedPool, Needed, TAG_SE);
        if (OldState == NULL)
        {
            SepReleaseTokenLock(Token);
            if (Changes != NULL) ExFreePoolWithTag(Changes, TAG_SE);
            if (Request != NULL)
                SeReleaseSidAndAttributesArray(Request, PreviousMode, TRUE);
            ObDereferenceObject(Token);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        RtlZeroMemory(OldState, Needed);
        OldState->GroupCount = ChangeCount;

        Cursor = (PUCHAR)&OldState->Groups[ChangeCount];

        for (Index = 0; Index < ChangeCount; Index++)
        {
            PSID_AND_ATTRIBUTES Group =
                &Token->UserAndGroups[Changes[Index].Index];
            ULONG Length = (ULONG)RtlLengthSid(Group->Sid);

            RtlCopyMemory(Cursor, Group->Sid, Length);

            OldState->Groups[Index].Sid =
                (PUCHAR)PreviousState + (Cursor - (PUCHAR)OldState);
            OldState->Groups[Index].Attributes = Group->Attributes;

            Cursor += Length;
        }

        ASSERT(Cursor == (PUCHAR)OldState + Needed);
    }

    for (Index = 0; Index < ChangeCount; Index++)
    {
        Token->UserAndGroups[Changes[Index].Index].Attributes =
            Changes[Index].Attributes;
    }

    if (ChangeCount != 0)
    {
        /* Which groups are on decides what the token may traverse */
        SepNoteTokenPrivilegeFlags(Token);
        ExAllocateLocallyUniqueId(&Token->ModifiedId);
    }

    SepReleaseTokenLock(Token);

    if (Changes != NULL) ExFreePoolWithTag(Changes, TAG_SE);
    if (Request != NULL)
        SeReleaseSidAndAttributesArray(Request, PreviousMode, TRUE);
    ObDereferenceObject(Token);

    if (ReturnLength != NULL)
    {
        _SEH2_TRY
        {
            *ReturnLength = Needed;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
        }
        _SEH2_END;
    }

    /* A fault here can wait for a file system that is itself waiting for the token lock */
    if (OldState != NULL)
    {
        _SEH2_TRY
        {
            RtlCopyMemory(PreviousState, OldState, Needed);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        ExFreePoolWithTag(OldState, TAG_SE);

        if (!NT_SUCCESS(Status)) return Status;
    }

    return AllAssigned ? STATUS_SUCCESS : STATUS_NOT_ALL_ASSIGNED;
}

/* EOF */
