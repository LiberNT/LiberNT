/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Access checks from token state, descriptor adjustment, critical ACEs and image verification callbacks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define SEP_IMAGE_CALLBACK_TAG 'cIeS'

typedef struct _SEP_IMAGE_CALLBACK
{
    LIST_ENTRY Links;
    SE_IMAGE_TYPE ImageType;
    SE_IMAGE_VERIFICATION_CALLBACK_TYPE CallbackType;
    PSE_IMAGE_VERIFICATION_CALLBACK_FUNCTION Function;
    PVOID Context;
} SEP_IMAGE_CALLBACK, *PSEP_IMAGE_CALLBACK;

static LIST_ENTRY SepImageCallbacks = { &SepImageCallbacks, &SepImageCallbacks };
static KSPIN_LOCK SepImageCallbackLock;

BOOLEAN
NTAPI
SeAccessCheckFromStateEx(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ PACCESS_TOKEN PrimaryToken,
    _In_opt_ PACCESS_TOKEN ClientToken,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ACCESS_MASK PreviouslyGrantedAccess,
    _Outptr_opt_result_maybenull_ PPRIVILEGE_SET *Privileges,
    _In_ PGENERIC_MAPPING GenericMapping,
    _In_ KPROCESSOR_MODE AccessMode,
    _Out_ PACCESS_MASK GrantedAccess,
    _Out_ PNTSTATUS AccessStatus)
{
    SECURITY_SUBJECT_CONTEXT Subject;

    PAGED_CODE();

    if (Privileges != NULL)
        *Privileges = NULL;
    if (SecurityDescriptor == NULL || PrimaryToken == NULL || GenericMapping == NULL)
    {
        *GrantedAccess = 0;
        *AccessStatus = STATUS_INVALID_PARAMETER;
        return FALSE;
    }

    RtlZeroMemory(&Subject, sizeof(Subject));
    Subject.PrimaryToken = PrimaryToken;
    Subject.ClientToken = ClientToken;
    Subject.ImpersonationLevel = SecurityImpersonation;

    return SeAccessCheck(SecurityDescriptor, &Subject, TRUE, DesiredAccess, PreviouslyGrantedAccess,
                         Privileges, GenericMapping, AccessMode, GrantedAccess, AccessStatus);
}

BOOLEAN
NTAPI
SeAccessCheckFromState(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ PTOKEN_ACCESS_INFORMATION PrimaryTokenInformation,
    _In_opt_ PTOKEN_ACCESS_INFORMATION ClientTokenInformation,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ACCESS_MASK PreviouslyGrantedAccess,
    _Outptr_opt_result_maybenull_ PPRIVILEGE_SET *Privileges,
    _In_ PGENERIC_MAPPING GenericMapping,
    _In_ KPROCESSOR_MODE AccessMode,
    _Out_ PACCESS_MASK GrantedAccess,
    _Out_ PNTSTATUS AccessStatus)
{
    UNREFERENCED_PARAMETER(SecurityDescriptor);
    UNREFERENCED_PARAMETER(PrimaryTokenInformation);
    UNREFERENCED_PARAMETER(ClientTokenInformation);
    UNREFERENCED_PARAMETER(DesiredAccess);
    UNREFERENCED_PARAMETER(PreviouslyGrantedAccess);
    UNREFERENCED_PARAMETER(GenericMapping);
    UNREFERENCED_PARAMETER(AccessMode);

    PAGED_CODE();

    if (Privileges != NULL)
        *Privileges = NULL;
    *GrantedAccess = 0;
    /* FIXME: no token can be built from captured access information yet, see SeTokenFromAccessInformation */
    *AccessStatus = STATUS_NOT_SUPPORTED;
    return FALSE;
}

NTSTATUS
NTAPI
SeTokenFromAccessInformation(
    _In_opt_ PTOKEN_ACCESS_INFORMATION AccessInformation,
    _Inout_opt_ PACCESS_TOKEN Token,
    _In_ ULONG Length,
    _Out_ PULONG RequiredLength)
{
    UNREFERENCED_PARAMETER(AccessInformation);
    UNREFERENCED_PARAMETER(Token);
    UNREFERENCED_PARAMETER(Length);

    PAGED_CODE();

    if (RequiredLength == NULL)
        return STATUS_INVALID_PARAMETER;
    *RequiredLength = 0;
    /* FIXME: token objects are not laid out from captured access information */
    return STATUS_NOT_SUPPORTED;
}

VOID
NTAPI
SeAdjustAccessStateForTrustLabel(
    _In_ PVOID ObjectType,
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PACCESS_STATE AccessState)
{
    UNREFERENCED_PARAMETER(ObjectType);
    UNREFERENCED_PARAMETER(SecurityDescriptor);
    ASSERT(AccessState != NULL);
    UNREFERENCED_PARAMETER(AccessState);
    /* TODO: process trust label ACEs do not narrow the granted access yet */
}

VOID
NTAPI
SeAdjustAccessStateForAccessConstraints(
    _In_ PVOID ObjectType,
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PACCESS_STATE AccessState)
{
    UNREFERENCED_PARAMETER(ObjectType);
    UNREFERENCED_PARAMETER(SecurityDescriptor);
    ASSERT(AccessState != NULL);
    UNREFERENCED_PARAMETER(AccessState);
    /* TODO: access filter ACEs do not narrow the granted access yet */
}

BOOLEAN
NTAPI
SeShouldCheckForAccessRightsFromParent(
    _In_ PVOID ObjectType,
    _In_ PSECURITY_DESCRIPTOR ChildDescriptor,
    _In_ PACCESS_STATE AccessState)
{
    UNREFERENCED_PARAMETER(ObjectType);
    UNREFERENCED_PARAMETER(ChildDescriptor);
    UNREFERENCED_PARAMETER(AccessState);
    return TRUE;
}

NTSTATUS
NTAPI
SeAdjustObjectSecurity(
    _In_ PUNICODE_STRING ObjectName,
    _In_ PSECURITY_DESCRIPTOR OriginalDescriptor,
    _In_ PSECURITY_DESCRIPTOR ProposedDescriptor,
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectSecurityContext,
    _Out_ PSECURITY_DESCRIPTOR *AdjustedDescriptor,
    _Out_ PBOOLEAN ApplyAdjustedDescriptor)
{
    UNREFERENCED_PARAMETER(ObjectName);
    UNREFERENCED_PARAMETER(OriginalDescriptor);
    UNREFERENCED_PARAMETER(SubjectSecurityContext);

    PAGED_CODE();

    if (ProposedDescriptor == NULL || AdjustedDescriptor == NULL || ApplyAdjustedDescriptor == NULL)
        return STATUS_INVALID_PARAMETER;
    *AdjustedDescriptor = NULL;
    *ApplyAdjustedDescriptor = FALSE;
    /* FIXME: the object security adjustment policy is not modeled; Windows 11 answers STATUS_NOT_IMPLEMENTED for an unnamed object */
    return STATUS_NOT_IMPLEMENTED;
}

static
BOOLEAN
SepDaclHasCriticalAce(
    _In_ PACL Dacl,
    _In_ PACE_HEADER Wanted)
{
    PACE_HEADER Ace;
    ULONG Index;

    if (Dacl == NULL)
        return FALSE;
    for (Index = 0; Index < Dacl->AceCount; Index++)
    {
        if (!NT_SUCCESS(RtlGetAce(Dacl, Index, (PVOID *)&Ace)))
            continue;
        if (Ace->AceSize == Wanted->AceSize && RtlCompareMemory(Ace, Wanted, Wanted->AceSize) == Wanted->AceSize)
            return TRUE;
    }
    return FALSE;
}

VOID
NTAPI
SeCheckForCriticalAceRemoval(
    _In_ PSECURITY_DESCRIPTOR CurrentDescriptor,
    _In_ PSECURITY_DESCRIPTOR NewDescriptor,
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectSecurityContext,
    _Out_ PBOOLEAN AceRemoved)
{
    PACL Current = NULL, New = NULL;
    BOOLEAN Present = FALSE, Defaulted;
    PACE_HEADER Ace;
    ULONG Index;

    PAGED_CODE();

    *AceRemoved = FALSE;
    if (SubjectSecurityContext != NULL)
    {
        PRIVILEGE_SET Privileges;

        Privileges.PrivilegeCount = 1;
        Privileges.Control = PRIVILEGE_SET_ALL_NECESSARY;
        Privileges.Privilege[0].Luid = SeTcbPrivilege;
        Privileges.Privilege[0].Attributes = 0;
        if (SePrivilegeCheck(&Privileges, SubjectSecurityContext, UserMode))
            return;
    }
    if (CurrentDescriptor == NULL ||
        !NT_SUCCESS(RtlGetDaclSecurityDescriptor(CurrentDescriptor, &Present, &Current, &Defaulted)) ||
        !Present || Current == NULL)
        return;
    if (NewDescriptor != NULL &&
        (!NT_SUCCESS(RtlGetDaclSecurityDescriptor(NewDescriptor, &Present, &New, &Defaulted)) || !Present))
        New = NULL;

    for (Index = 0; Index < Current->AceCount; Index++)
    {
        if (!NT_SUCCESS(RtlGetAce(Current, Index, (PVOID *)&Ace)) || !(Ace->AceFlags & CRITICAL_ACE_FLAG))
            continue;
        if (!SepDaclHasCriticalAce(New, Ace))
        {
            *AceRemoved = TRUE;
            return;
        }
    }
}

ULONG
NTAPI
SeComputeAutoInheritByObjectType(
    _In_ PVOID ObjectType,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_opt_ PSECURITY_DESCRIPTOR ParentSecurityDescriptor)
{
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    ULONG Revision;
    ULONG Flags = 0;

    PAGED_CODE();

    if (ObjectType == NULL)
        return 0;
    if (ParentSecurityDescriptor != NULL &&
        NT_SUCCESS(RtlGetControlSecurityDescriptor(ParentSecurityDescriptor, &Control, &Revision)))
    {
        if (Control & SE_DACL_AUTO_INHERITED)
            Flags |= SEF_DACL_AUTO_INHERIT;
        if (Control & SE_SACL_AUTO_INHERITED)
            Flags |= SEF_SACL_AUTO_INHERIT;
    }
    else if (SecurityDescriptor != NULL &&
             NT_SUCCESS(RtlGetControlSecurityDescriptor(SecurityDescriptor, &Control, &Revision)))
    {
        if (Control & (SE_DACL_AUTO_INHERITED | SE_DACL_AUTO_INHERIT_REQ))
            Flags |= SEF_DACL_AUTO_INHERIT;
        if (Control & (SE_SACL_AUTO_INHERITED | SE_SACL_AUTO_INHERIT_REQ))
            Flags |= SEF_SACL_AUTO_INHERIT;
    }
    return Flags;
}

NTSTATUS
NTAPI
SeQuerySessionIdTokenEx(
    _In_ PACCESS_TOKEN Token,
    _Out_ PULONG SessionId,
    _Out_ PBOOLEAN IsServiceSession)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (Token == NULL || SessionId == NULL || IsServiceSession == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = SeQuerySessionIdToken(Token, SessionId);
    if (NT_SUCCESS(Status))
        *IsServiceSession = (BOOLEAN)(*SessionId == 0);
    return Status;
}

NTSTATUS
NTAPI
SeEtwWriteKMCveEvent(
    _In_ PCUNICODE_STRING CveId,
    _In_opt_ PCUNICODE_STRING AdditionalDetails)
{
    UNREFERENCED_PARAMETER(AdditionalDetails);

    if (CveId == NULL || CveId->Buffer == NULL || CveId->Length == 0)
        return STATUS_INVALID_PARAMETER;
    /* TODO: the event is not written to the audit trace provider */
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
SeRegisterImageVerificationCallback(
    _In_ SE_IMAGE_TYPE ImageType,
    _In_ SE_IMAGE_VERIFICATION_CALLBACK_TYPE CallbackType,
    _In_ PSE_IMAGE_VERIFICATION_CALLBACK_FUNCTION CallbackFunction,
    _In_opt_ PVOID CallbackContext,
    _Reserved_ SE_IMAGE_VERIFICATION_CALLBACK_TOKEN Token,
    _Out_ PVOID *CallbackHandle)
{
    PSEP_IMAGE_CALLBACK Callback;
    KIRQL OldIrql;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Token);

    if (CallbackHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    *CallbackHandle = NULL;
    if (CallbackFunction == NULL || ImageType >= SeImageTypeMax)
        return STATUS_INVALID_PARAMETER;

    Callback = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Callback), SEP_IMAGE_CALLBACK_TAG);
    if (Callback == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Callback->ImageType = ImageType;
    Callback->CallbackType = CallbackType;
    Callback->Function = CallbackFunction;
    Callback->Context = CallbackContext;

    KeAcquireSpinLock(&SepImageCallbackLock, &OldIrql);
    InsertTailList(&SepImageCallbacks, &Callback->Links);
    KeReleaseSpinLock(&SepImageCallbackLock, OldIrql);

    /* TODO: the loader does not report boot driver verification results to the registered routines */
    *CallbackHandle = Callback;
    return STATUS_SUCCESS;
}

VOID
NTAPI
SeUnregisterImageVerificationCallback(
    _In_ PVOID CallbackHandle)
{
    PLIST_ENTRY Link;
    KIRQL OldIrql;
    BOOLEAN Found = FALSE;

    PAGED_CODE();

    if (CallbackHandle == NULL)
        return;
    KeAcquireSpinLock(&SepImageCallbackLock, &OldIrql);
    for (Link = SepImageCallbacks.Flink; Link != &SepImageCallbacks; Link = Link->Flink)
    {
        if (Link == &((PSEP_IMAGE_CALLBACK)CallbackHandle)->Links)
        {
            RemoveEntryList(Link);
            Found = TRUE;
            break;
        }
    }
    KeReleaseSpinLock(&SepImageCallbackLock, OldIrql);
    ASSERT(Found);
    if (Found)
        ExFreePoolWithTag(CallbackHandle, SEP_IMAGE_CALLBACK_TAG);
}
