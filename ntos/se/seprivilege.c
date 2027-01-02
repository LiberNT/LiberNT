/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Privileges and the checks made against them
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

/* Each privilege is the constant that names it, so none of these is a number */
const LUID SeCreateTokenPrivilege = {SE_CREATE_TOKEN_PRIVILEGE, 0};
const LUID SeAssignPrimaryTokenPrivilege = {SE_ASSIGNPRIMARYTOKEN_PRIVILEGE, 0};
const LUID SeLockMemoryPrivilege = {SE_LOCK_MEMORY_PRIVILEGE, 0};
const LUID SeIncreaseQuotaPrivilege = {SE_INCREASE_QUOTA_PRIVILEGE, 0};
const LUID SeUnsolicitedInputPrivilege = {SE_UNSOLICITED_INPUT_PRIVILEGE, 0};
const LUID SeTcbPrivilege = {SE_TCB_PRIVILEGE, 0};
const LUID SeSecurityPrivilege = {SE_SECURITY_PRIVILEGE, 0};
const LUID SeTakeOwnershipPrivilege = {SE_TAKE_OWNERSHIP_PRIVILEGE, 0};
const LUID SeLoadDriverPrivilege = {SE_LOAD_DRIVER_PRIVILEGE, 0};
const LUID SeSystemProfilePrivilege = {SE_SYSTEM_PROFILE_PRIVILEGE, 0};
const LUID SeSystemtimePrivilege = {SE_SYSTEMTIME_PRIVILEGE, 0};
const LUID SeProfileSingleProcessPrivilege = {SE_PROF_SINGLE_PROCESS_PRIVILEGE, 0};
const LUID SeIncreaseBasePriorityPrivilege = {SE_INC_BASE_PRIORITY_PRIVILEGE, 0};
const LUID SeCreatePagefilePrivilege = {SE_CREATE_PAGEFILE_PRIVILEGE, 0};
const LUID SeCreatePermanentPrivilege = {SE_CREATE_PERMANENT_PRIVILEGE, 0};
const LUID SeBackupPrivilege = {SE_BACKUP_PRIVILEGE, 0};
const LUID SeRestorePrivilege = {SE_RESTORE_PRIVILEGE, 0};
const LUID SeShutdownPrivilege = {SE_SHUTDOWN_PRIVILEGE, 0};
const LUID SeDebugPrivilege = {SE_DEBUG_PRIVILEGE, 0};
const LUID SeAuditPrivilege = {SE_AUDIT_PRIVILEGE, 0};
const LUID SeSystemEnvironmentPrivilege = {SE_SYSTEM_ENVIRONMENT_PRIVILEGE, 0};
const LUID SeChangeNotifyPrivilege = {SE_CHANGE_NOTIFY_PRIVILEGE, 0};
const LUID SeRemoteShutdownPrivilege = {SE_REMOTE_SHUTDOWN_PRIVILEGE, 0};
const LUID SeUndockPrivilege = {SE_UNDOCK_PRIVILEGE, 0};
const LUID SeSyncAgentPrivilege = {SE_SYNC_AGENT_PRIVILEGE, 0};
const LUID SeEnableDelegationPrivilege = {SE_ENABLE_DELEGATION_PRIVILEGE, 0};
const LUID SeManageVolumePrivilege = {SE_MANAGE_VOLUME_PRIVILEGE, 0};
const LUID SeImpersonatePrivilege = {SE_IMPERSONATE_PRIVILEGE, 0};
const LUID SeCreateGlobalPrivilege = {SE_CREATE_GLOBAL_PRIVILEGE, 0};
const LUID SeTrustedCredmanPrivilege = {SE_TRUSTED_CREDMAN_ACCESS_PRIVILEGE, 0};
const LUID SeRelabelPrivilege = {SE_RELABEL_PRIVILEGE, 0};
const LUID SeIncreaseWorkingSetPrivilege = {SE_INC_WORKING_SET_PRIVILEGE, 0};
const LUID SeTimeZonePrivilege = {SE_TIME_ZONE_PRIVILEGE, 0};
const LUID SeCreateSymbolicLinkPrivilege = {SE_CREATE_SYMBOLIC_LINK_PRIVILEGE, 0};
const LUID SeDelegateSessionUserImpersonatePrivilege =
    {SE_DELEGATE_SESSION_USER_IMPERSONATE_PRIVILEGE, 0};

/* PRIVATE FUNCTIONS **********************************************************/

CODE_SEG("INIT")
VOID
NTAPI
SepInitPrivileges(VOID)
{
    /* Every privilege is a constant of its own, so there is nothing to build */
}

/* The errors are the ones Windows 11 gives, and the first entry that has one decides */
NTSTATUS
SepPackPrivileges(
    _In_reads_(Count) const LUID_AND_ATTRIBUTES *Privileges,
    _In_ ULONG Count,
    _Out_ PSEP_TOKEN_PRIVILEGES Packed)
{
    ULONG64 Bit;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Count == 0 || Privileges != NULL);

    RtlZeroMemory(Packed, sizeof(*Packed));

    for (Index = 0; Index < Count; Index++)
    {
        if (Privileges[Index].Attributes & ~SE_PRIVILEGE_VALID_ATTRIBUTES) return STATUS_INVALID_PARAMETER;
        if (Privileges[Index].Luid.LowPart > SE_MAX_WELL_KNOWN_PRIVILEGE) return STATUS_NO_SUCH_PRIVILEGE;

        Bit = SepPrivilegeBit(&Privileges[Index].Luid);
        if (Packed->Present & Bit) return STATUS_DUPLICATE_PRIVILEGES;

        Packed->Present |= Bit;
        if (Privileges[Index].Attributes & SE_PRIVILEGE_ENABLED) Packed->Enabled |= Bit;
        if (Privileges[Index].Attributes & SE_PRIVILEGE_ENABLED_BY_DEFAULT) Packed->EnabledByDefault |= Bit;
    }

    ASSERT(SepCountPrivileges(Packed->Present) == Count);
    return STATUS_SUCCESS;
}

ULONG
SepCountPrivileges(
    _In_ ULONG64 Privileges)
{
    ULONG Count = 0;

    for (; Privileges != 0; Privileges &= Privileges - 1) Count++;

    return Count;
}

ULONG
SepPrivilegeAttributes(
    _In_ const SEP_TOKEN_PRIVILEGES *Privileges,
    _In_ ULONG64 Bit)
{
    ASSERT((Privileges->Enabled & ~Privileges->Present) == 0);
    ASSERT((Privileges->EnabledByDefault & ~Privileges->Present) == 0);
    ASSERT(Privileges->Present & Bit);

    return ((Privileges->Enabled & Bit) ? SE_PRIVILEGE_ENABLED : 0) |
           ((Privileges->EnabledByDefault & Bit) ? SE_PRIVILEGE_ENABLED_BY_DEFAULT : 0);
}

VOID
SepListPrivileges(
    _In_ const SEP_TOKEN_PRIVILEGES *Privileges,
    _In_ ULONG64 Listed,
    _Out_ PLUID_AND_ATTRIBUTES List)
{
    ULONG Privilege;

    ASSERT((Listed & ~Privileges->Present) == 0);

    for (Privilege = 0; Listed != 0; Privilege++, Listed >>= 1)
    {
        if (!(Listed & 1)) continue;

        List->Luid.LowPart = Privilege;
        List->Luid.HighPart = 0;
        List->Attributes = SepPrivilegeAttributes(Privileges, SEP_PRIVILEGE_BIT(Privilege));
        List++;
    }
}

/*
 * Decides a set of privileges against a token and marks the ones that carried
 * the decision, so a caller can audit what it used. A set that must be held in
 * full fails when one is missing; otherwise one is enough. The kernel is
 * trusted with every privilege, and used none of those it was asked about.
 */
BOOLEAN
NTAPI
SepPrivilegeCheck(
    _In_ PTOKEN Token,
    _In_ PLUID_AND_ATTRIBUTES Privileges,
    _In_ ULONG PrivilegeCount,
    _In_ ULONG PrivilegeControl,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    ULONG Held = 0;
    ULONG Index;

    PAGED_CODE();

    if (PreviousMode == KernelMode) return TRUE;

    for (Index = 0; Index < PrivilegeCount; Index++)
    {
        if (Token != NULL && (Token->Privileges.Enabled & SepPrivilegeBit(&Privileges[Index].Luid)) != 0)
        {
            Privileges[Index].Attributes |= SE_PRIVILEGE_USED_FOR_ACCESS;
            Held++;
        }
        else
        {
            Privileges[Index].Attributes &= ~SE_PRIVILEGE_USED_FOR_ACCESS;
        }
    }

    if (PrivilegeControl & PRIVILEGE_SET_ALL_NECESSARY)
        return (Held == PrivilegeCount);

    return (Held != 0);
}

/*
 * A thread acts with the privileges of the client whose token it wears. A
 * client that may only be identified lends it none, and those of the process
 * behind it do not count either.
 */
static
BOOLEAN
SepSubjectPrivilegeCheck(
    _In_ PSECURITY_SUBJECT_CONTEXT Subject,
    _Inout_updates_(PrivilegeCount) PLUID_AND_ATTRIBUTES Privileges,
    _In_ ULONG PrivilegeCount,
    _In_ ULONG PrivilegeControl,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    if (PreviousMode != KernelMode && !SepCanActForClient(Subject)) return FALSE;

    return SepPrivilegeCheck((PTOKEN)SeQuerySubjectContextToken(Subject),
                             Privileges,
                             PrivilegeCount,
                             PrivilegeControl,
                             PreviousMode);
}

static
BOOLEAN
SepHoldsPrivilege(
    _In_opt_ PTOKEN Token,
    _In_ LUID Privilege,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    LUID_AND_ATTRIBUTES Wanted = {Privilege, 0};

    return SepPrivilegeCheck(Token, &Wanted, 1, PRIVILEGE_SET_ALL_NECESSARY, PreviousMode);
}

PTOKEN
NTAPI
SepQueryDecidingToken(
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectContext)
{
    PAGED_CODE();

    ASSERT(SubjectContext->ClientToken == NULL || SubjectContext->ImpersonationLevel <= SecurityDelegation);

    if (!SepCanActForClient(SubjectContext))
    {
        return NULL;
    }

    return (PTOKEN)SeQuerySubjectContextToken(SubjectContext);
}

/* PUBLIC FUNCTIONS ***********************************************************/

BOOLEAN
NTAPI
SePrivilegeCheck(
    _Inout_ PPRIVILEGE_SET RequiredPrivileges,
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectContext,
    _In_ KPROCESSOR_MODE AccessMode)
{
    PAGED_CODE();

    /* The caller holds the context still, so what it reports is used as is */
    return SepSubjectPrivilegeCheck(SubjectContext,
                                    RequiredPrivileges->Privilege,
                                    RequiredPrivileges->PrivilegeCount,
                                    RequiredPrivileges->Control,
                                    AccessMode);
}

BOOLEAN
NTAPI
SeSinglePrivilegeCheck(
    _In_ LUID PrivilegeValue,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    SECURITY_SUBJECT_CONTEXT SubjectContext;
    LUID_AND_ATTRIBUTES Privilege;
    BOOLEAN Result;

    PAGED_CODE();

    Privilege.Luid = PrivilegeValue;
    Privilege.Attributes = 0;

    SeCaptureSubjectContext(&SubjectContext);
    SeLockSubjectContext(&SubjectContext);

    Result = SepSubjectPrivilegeCheck(&SubjectContext,
                                      &Privilege,
                                      1,
                                      PRIVILEGE_SET_ALL_NECESSARY,
                                      PreviousMode);

    SeUnlockSubjectContext(&SubjectContext);
    SeReleaseSubjectContext(&SubjectContext);

    return Result;
}

/* The process is asked, so that it may impersonate the client it audits for */
BOOLEAN
NTAPI
SeCheckAuditPrivilege(
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectContext,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PAGED_CODE();

    return SepHoldsPrivilege((PTOKEN)SubjectContext->PrimaryToken, SeAuditPrivilege, PreviousMode);
}

/* TODO: the use of the privilege against the object is not audited */
BOOLEAN
NTAPI
SeCheckPrivilegedObject(
    _In_ LUID PrivilegeValue,
    _In_ HANDLE ObjectHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(ObjectHandle);
    UNREFERENCED_PARAMETER(DesiredAccess);

    return SeSinglePrivilegeCheck(PrivilegeValue, PreviousMode);
}

/*
 * Two kinds of access are not decided by a descriptor at all: reading or
 * writing a system ACL takes the security privilege, and taking ownership of
 * something takes the privilege for it or the one to relabel. What is allowed
 * that way moves out of what is still wanted and into what has been granted.
 * Whether the thread may act for its client at all is the caller's to check.
 */
NTSTATUS
NTAPI
SePrivilegePolicyCheck(
    _Inout_ PACCESS_MASK DesiredAccess,
    _Inout_ PACCESS_MASK GrantedAccess,
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectContext,
    _In_ PTOKEN Token,
    _Out_opt_ PPRIVILEGE_SET *OutPrivilegeSet,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    BOOLEAN Security = FALSE, TakeOwnership = FALSE, Relabel = FALSE;
    LUID Used[2];
    PPRIVILEGE_SET Set;
    PTOKEN Subject = Token;
    ULONG Count = 0;
    ULONG Size;

    PAGED_CODE();

    if (OutPrivilegeSet != NULL) *OutPrivilegeSet = NULL;

    if (Subject == NULL && SubjectContext != NULL)
        Subject = (PTOKEN)SeQuerySubjectContextToken(SubjectContext);

    if (*DesiredAccess & ACCESS_SYSTEM_SECURITY)
    {
        Security = SepHoldsPrivilege(Subject, SeSecurityPrivilege, PreviousMode);
        if (!Security) return STATUS_PRIVILEGE_NOT_HELD;

        *DesiredAccess &= ~ACCESS_SYSTEM_SECURITY;
        *GrantedAccess |= ACCESS_SYSTEM_SECURITY;
    }

    if (*DesiredAccess & WRITE_OWNER)
    {
        TakeOwnership = SepHoldsPrivilege(Subject, SeTakeOwnershipPrivilege, PreviousMode);
        if (!TakeOwnership) Relabel = SepHoldsPrivilege(Subject, SeRelabelPrivilege, PreviousMode);

        /* Holding neither is no refusal: the descriptor may allow it anyway */
        if (TakeOwnership || Relabel)
        {
            *DesiredAccess &= ~WRITE_OWNER;
            *GrantedAccess |= WRITE_OWNER;
        }
    }

    /* The caller is told of them in this order */
    if (TakeOwnership) Used[Count++] = SeTakeOwnershipPrivilege;
    if (Security) Used[Count++] = SeSecurityPrivilege;
    if (Relabel) Used[Count++] = SeRelabelPrivilege;
    ASSERT(Count <= RTL_NUMBER_OF(Used));

    if (Count == 0 || OutPrivilegeSet == NULL) return STATUS_SUCCESS;

    Size = (ULONG)(FIELD_OFFSET(PRIVILEGE_SET, Privilege) +
                   (SIZE_T)Count * sizeof(LUID_AND_ATTRIBUTES));

    Set = ExAllocatePoolWithTag(PagedPool, Size, TAG_PRIVILEGE_SET);
    if (Set == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Set->PrivilegeCount = Count;
    Set->Control = 0;

    while (Count-- != 0)
    {
        Set->Privilege[Count].Luid = Used[Count];
        Set->Privilege[Count].Attributes = SE_PRIVILEGE_USED_FOR_ACCESS;
    }

    *OutPrivilegeSet = Set;

    return STATUS_SUCCESS;
}

/*
 * Records privileges a check used in the state that carried it. The state
 * holds a few itself and only moves to one of its own when it runs out, which
 * is what tells the delete whether there is anything to give back.
 */
NTSTATUS
NTAPI
SeAppendPrivileges(
    _Inout_ PACCESS_STATE AccessState,
    _In_ PPRIVILEGE_SET Privileges)
{
    PAUX_ACCESS_DATA AuxData = AccessState->AuxData;
    PPRIVILEGE_SET Existing;
    PPRIVILEGE_SET Bigger;
    ULONG Total;
    ULONG Size;

    PAGED_CODE();

    if (AuxData == NULL || AuxData->PrivilegesUsed == NULL)
        return STATUS_INVALID_PARAMETER;

    Existing = AuxData->PrivilegesUsed;
    Total = Existing->PrivilegeCount + Privileges->PrivilegeCount;

    if (Total <= INITIAL_PRIVILEGE_COUNT)
    {
        RtlCopyMemory(&Existing->Privilege[Existing->PrivilegeCount],
                      Privileges->Privilege,
                      Privileges->PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES));
        Existing->PrivilegeCount = Total;

        return STATUS_SUCCESS;
    }

    Size = (ULONG)(FIELD_OFFSET(PRIVILEGE_SET, Privilege) +
                   (SIZE_T)Total * sizeof(LUID_AND_ATTRIBUTES));

    Bigger = ExAllocatePoolWithTag(PagedPool, Size, TAG_PRIVILEGE_SET);
    if (Bigger == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Bigger->PrivilegeCount = Total;
    Bigger->Control = Existing->Control;

    RtlCopyMemory(Bigger->Privilege,
                  Existing->Privilege,
                  Existing->PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES));
    RtlCopyMemory(&Bigger->Privilege[Existing->PrivilegeCount],
                  Privileges->Privilege,
                  Privileges->PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES));

    /* Only a set the state already owned is ours to free */
    if (AccessState->PrivilegesAllocated)
        ExFreePoolWithTag(Existing, TAG_PRIVILEGE_SET);

    AuxData->PrivilegesUsed = Bigger;
    AccessState->PrivilegesAllocated = TRUE;

    return STATUS_SUCCESS;
}

VOID
NTAPI
SeFreePrivileges(
    _In_ PPRIVILEGE_SET Privileges)
{
    PAGED_CODE();

    if (Privileges != NULL) ExFreePoolWithTag(Privileges, TAG_PRIVILEGE_SET);
}

NTSTATUS
NTAPI
SeCaptureLuidAndAttributesArray(
    _In_ PLUID_AND_ATTRIBUTES Src,
    _In_ ULONG PrivilegeCount,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ PLUID_AND_ATTRIBUTES AllocatedMem,
    _In_ ULONG AllocatedLength,
    _In_ POOL_TYPE PoolType,
    _In_ BOOLEAN CaptureIfKernel,
    _Out_ PLUID_AND_ATTRIBUTES *Dest,
    _Inout_ PULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PLUID_AND_ATTRIBUTES Copy;
    SIZE_T Size;

    PAGED_CODE();

    *Dest = NULL;
    *Length = 0;

    if (PrivilegeCount == 0) return STATUS_SUCCESS;

    if (PreviousMode == KernelMode && !CaptureIfKernel)
    {
        *Dest = Src;
        return STATUS_SUCCESS;
    }

    if (PrivilegeCount > MAXULONG / sizeof(LUID_AND_ATTRIBUTES))
        return STATUS_INVALID_PARAMETER;

    Size = (SIZE_T)PrivilegeCount * sizeof(LUID_AND_ATTRIBUTES);

    if (AllocatedMem != NULL)
    {
        if (AllocatedLength < Size) return STATUS_BUFFER_TOO_SMALL;
        Copy = AllocatedMem;
    }
    else
    {
        Copy = ExAllocatePoolWithTag(PoolType, Size, TAG_PRIVILEGE_SET);
        if (Copy == NULL) return STATUS_INSUFFICIENT_RESOURCES;
    }

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForRead(Src, Size, TYPE_ALIGNMENT(LUID_AND_ATTRIBUTES));
        }

        RtlCopyMemory(Copy, Src, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        if (AllocatedMem == NULL) ExFreePoolWithTag(Copy, TAG_PRIVILEGE_SET);
        return Status;
    }

    *Dest = Copy;
    *Length = (ULONG)Size;

    return STATUS_SUCCESS;
}

VOID
NTAPI
SeReleaseLuidAndAttributesArray(
    _In_ PLUID_AND_ATTRIBUTES Privilege,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ BOOLEAN CaptureIfKernel)
{
    PAGED_CODE();

    if (Privilege == NULL) return;
    if (PreviousMode == KernelMode && !CaptureIfKernel) return;

    ExFreePoolWithTag(Privilege, TAG_PRIVILEGE_SET);
}

/*
 * Answers, for a token a caller names, which of the privileges it asks about
 * that token holds. The set it passes is both the question and the answer.
 */
NTSTATUS
NTAPI
NtPrivilegeCheck(
    _In_ HANDLE ClientToken,
    _Inout_ PPRIVILEGE_SET RequiredPrivileges,
    _Out_ PBOOLEAN Result)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PLUID_AND_ATTRIBUTES Captured = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG CapturedLength = 0;
    BOOLEAN Holds = FALSE;
    ULONG Control = 0;
    ULONG Count = 0;
    PTOKEN Token;

    PAGED_CODE();

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWrite(RequiredPrivileges,
                          FIELD_OFFSET(PRIVILEGE_SET, Privilege),
                          TYPE_ALIGNMENT(PRIVILEGE_SET));
            ProbeForWriteBoolean(Result);

            Count = RequiredPrivileges->PrivilegeCount;
            Control = RequiredPrivileges->Control;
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
        Count = RequiredPrivileges->PrivilegeCount;
        Control = RequiredPrivileges->Control;
    }

    if (Count > SEP_MAX_PRIVILEGE_ENTRIES) return STATUS_INVALID_PARAMETER;

    Status = ObReferenceObjectByHandle(ClientToken,
                                       TOKEN_QUERY,
                                       SeTokenObjectType,
                                       PreviousMode,
                                       (PVOID *)&Token,
                                       NULL);
    if (!NT_SUCCESS(Status)) return Status;

    if (Token->TokenType == TokenImpersonation &&
        Token->ImpersonationLevel < SecurityIdentification)
    {
        ObDereferenceObject(Token);
        return STATUS_BAD_IMPERSONATION_LEVEL;
    }

    if (Count != 0)
    {
        Status = SeCaptureLuidAndAttributesArray(RequiredPrivileges->Privilege,
                                                 Count,
                                                 PreviousMode,
                                                 NULL,
                                                 0,
                                                 PagedPool,
                                                 TRUE,
                                                 &Captured,
                                                 &CapturedLength);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(Token);
            return Status;
        }
    }

    SepAcquireTokenLockShared(Token);
    Holds = SepPrivilegeCheck(Token, Captured, Count, Control, PreviousMode);
    SepReleaseTokenLock(Token);

    /* The caller is told which privileges carried the answer */
    _SEH2_TRY
    {
        if (Count != 0)
        {
            RtlCopyMemory(RequiredPrivileges->Privilege,
                          Captured,
                          CapturedLength);
        }

        *Result = Holds;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Captured != NULL)
        SeReleaseLuidAndAttributesArray(Captured, PreviousMode, TRUE);

    ObDereferenceObject(Token);

    return Status;
}

/* EOF */
