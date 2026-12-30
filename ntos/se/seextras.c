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

static
PTOKEN
SepAccessStateToken(
    _In_ PACCESS_STATE AccessState)
{
    PSECURITY_SUBJECT_CONTEXT Subject = &AccessState->SubjectSecurityContext;

    return (PTOKEN)(Subject->ClientToken != NULL ? Subject->ClientToken : Subject->PrimaryToken);
}

static
VOID
SepAccessStateFilter(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ PACCESS_STATE AccessState,
    _Out_ PACCESS_MASK AllowedAccess,
    _Out_ PBOOLEAN TrustProtected)
{
    PTOKEN Token = SepAccessStateToken(AccessState);

    ASSERT(Token != NULL);
    SepCheckAccessFilter(SecurityDescriptor, Token, AllowedAccess, TrustProtected);
}

static
BOOLEAN
SepTrustLabelLimitsAccess(
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Out_ PACCESS_MASK AllowedAccess)
{
    PACE Label = SepGetTrustLabelAce(SecurityDescriptor);

    *AllowedAccess = MAXULONG;
    if (Label == NULL)
        return FALSE;
    /* TODO: tokens carry no process trust level, so every subject is checked as an unprotected one */
    if (SepTrustSidDominates(NULL, SepGetSidFromAce(Label)))
        return FALSE;
    *AllowedAccess = ((PKNOWN_ACE)Label)->Mask;
    return TRUE;
}

static
VOID
SepNarrowPrivilegedAccess(
    _In_ POBJECT_TYPE ObjectType,
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PACCESS_STATE AccessState,
    _In_ BOOLEAN ApplyFilter)
{
    ACCESS_MASK BackupAccess, RestoreAccess, TrustAccess, FilterAccess, Allowed;
    BOOLEAN TrustProtected;

    PAGED_CODE();

    if (!(AccessState->Flags & (TOKEN_HAS_BACKUP_PRIVILEGE | TOKEN_HAS_RESTORE_PRIVILEGE)))
        return;

    switch (ObjectType->TypeInfo.ObjectTypeCode)
    {
        case 0x1:
            BackupAccess = ACCESS_SYSTEM_SECURITY | FILE_GENERIC_READ;
            RestoreAccess = ACCESS_SYSTEM_SECURITY | STANDARD_RIGHTS_ALL | FILE_WRITE_DATA |
                            FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES;
            break;
        case 0x100:
            BackupAccess = ACCESS_SYSTEM_SECURITY | KEY_READ;
            RestoreAccess = ACCESS_SYSTEM_SECURITY | DELETE | READ_CONTROL | WRITE_DAC | WRITE_OWNER |
                            KEY_SET_VALUE | KEY_CREATE_SUB_KEY;
            break;
        default:
            BackupAccess = 0;
            RestoreAccess = 0;
            break;
    }

    SepAccessStateFilter(SecurityDescriptor, AccessState, &FilterAccess, &TrustProtected);
    if (!TrustProtected || !ApplyFilter)
        FilterAccess = MAXULONG;
    SepTrustLabelLimitsAccess(SecurityDescriptor, &TrustAccess);
    if (TrustAccess == MAXULONG && FilterAccess == MAXULONG)
        return;

    Allowed = TrustAccess & FilterAccess;
    if (AccessState->Flags & TOKEN_HAS_BACKUP_PRIVILEGE)
        AccessState->PreviouslyGrantedAccess &= ~(BackupAccess & ~Allowed);
    if (AccessState->Flags & TOKEN_HAS_RESTORE_PRIVILEGE)
        AccessState->PreviouslyGrantedAccess &= ~(RestoreAccess & ~Allowed);
}

VOID
NTAPI
SeAdjustAccessStateForTrustLabel(
    _In_ PVOID ObjectType,
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PACCESS_STATE AccessState)
{
    ASSERT(ObjectType != NULL && SecurityDescriptor != NULL && AccessState != NULL);
    SepNarrowPrivilegedAccess(ObjectType, SecurityDescriptor, AccessState, FALSE);
}

VOID
NTAPI
SeAdjustAccessStateForAccessConstraints(
    _In_ PVOID ObjectType,
    _In_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _Inout_ PACCESS_STATE AccessState)
{
    ASSERT(ObjectType != NULL && SecurityDescriptor != NULL && AccessState != NULL);
    SepNarrowPrivilegedAccess(ObjectType, SecurityDescriptor, AccessState, TRUE);
}

BOOLEAN
NTAPI
SeShouldCheckForAccessRightsFromParent(
    _In_ PVOID ObjectType,
    _In_ PSECURITY_DESCRIPTOR ChildDescriptor,
    _In_ PACCESS_STATE AccessState)
{
    ACCESS_MASK FilterAccess, TrustAccess;
    BOOLEAN TrustProtected;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(ObjectType);
    ASSERT(ChildDescriptor != NULL && AccessState != NULL);

    if (SepTrustLabelLimitsAccess(ChildDescriptor, &TrustAccess))
        return FALSE;
    SepAccessStateFilter(ChildDescriptor, AccessState, &FilterAccess, &TrustProtected);
    return (AccessState->RemainingDesiredAccess & FilterAccess) == AccessState->RemainingDesiredAccess;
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
    UNREFERENCED_PARAMETER(ProposedDescriptor);
    UNREFERENCED_PARAMETER(SubjectSecurityContext);
    UNREFERENCED_PARAMETER(AdjustedDescriptor);
    UNREFERENCED_PARAMETER(ApplyAdjustedDescriptor);
    PAGED_CODE();
    return STATUS_NOT_IMPLEMENTED;
}

VOID
NTAPI
SeCheckForCriticalAceRemoval(
    _In_ PSECURITY_DESCRIPTOR CurrentDescriptor,
    _In_ PSECURITY_DESCRIPTOR NewDescriptor,
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectSecurityContext,
    _Out_ PBOOLEAN AceRemoved)
{
    UNREFERENCED_PARAMETER(CurrentDescriptor);
    UNREFERENCED_PARAMETER(NewDescriptor);
    UNREFERENCED_PARAMETER(SubjectSecurityContext);
    *AceRemoved = FALSE;
}

ULONG
NTAPI
SeComputeAutoInheritByObjectType(
    _In_ PVOID ObjectType,
    _In_opt_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_opt_ PSECURITY_DESCRIPTOR ParentSecurityDescriptor)
{
    POBJECT_TYPE Type = ObjectType;
    SECURITY_DESCRIPTOR_CONTROL Control = 0, ParentControl = 0;
    BOOLEAN SaclPresent = FALSE, SaclDefaulted;
    PACL Sacl = NULL;
    PACE_HEADER Ace;
    ULONG Revision;
    ULONG Flags = 0;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Type != NULL);

    if (Type->SeMandatoryLabelMask & SYSTEM_MANDATORY_LABEL_NO_WRITE_UP)
        Flags |= SEF_MACL_NO_WRITE_UP;
    if (Type->SeMandatoryLabelMask & SYSTEM_MANDATORY_LABEL_NO_READ_UP)
        Flags |= SEF_MACL_NO_READ_UP;
    if (Type->SeMandatoryLabelMask & SYSTEM_MANDATORY_LABEL_NO_EXECUTE_UP)
        Flags |= SEF_MACL_NO_EXECUTE_UP;
    /* FIXME: Windows 11 also applies the type's SeTrustConstraintMask for the types that ask for it */

    if (SecurityDescriptor != NULL)
    {
        if (!NT_SUCCESS(RtlGetControlSecurityDescriptor(SecurityDescriptor, &Control, &Revision)))
            Control = 0;
        if (Flags != 0 && (Control & SE_SACL_PRESENT) &&
            NT_SUCCESS(RtlGetSaclSecurityDescriptor(SecurityDescriptor, &SaclPresent, &Sacl, &SaclDefaulted)) &&
            SaclPresent && Sacl != NULL)
        {
            for (Index = 0; Index < Sacl->AceCount; Index++)
            {
                if (!NT_SUCCESS(RtlGetAce(Sacl, Index, (PVOID *)&Ace)))
                    break;
                if (Ace->AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE)
                {
                    Flags = 0;
                    break;
                }
            }
        }
    }

    if (ParentSecurityDescriptor != NULL &&
        NT_SUCCESS(RtlGetControlSecurityDescriptor(ParentSecurityDescriptor, &ParentControl, &Revision)))
    {
        if (!(Control & SE_DACL_PRESENT) && (ParentControl & SE_DACL_AUTO_INHERITED))
            Flags |= SEF_DACL_AUTO_INHERIT;
        if (!(Control & SE_SACL_PRESENT) && (ParentControl & SE_SACL_AUTO_INHERITED))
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

BOOLEAN
NTAPI
SeCompareSigningLevels(
    _In_ SE_SIGNING_LEVEL First,
    _In_ SE_SIGNING_LEVEL Second)
{
    /* Which levels each level stands for, one bit per level, as Windows 11 answers */
    static const USHORT Dominated[16] =
    {
        0x0001, 0x0003, 0x020F, 0x000B, 0x021F, 0x027B, 0x025B, 0x028F,
        0x037F, 0x0003, 0x0003, 0x0B7F, 0x13FF, 0x0003, 0x53FF, 0x0003,
    };

    /* TODO: levels above 15 are not known */
    if (First >= RTL_NUMBER_OF(Dominated) || Second >= RTL_NUMBER_OF(Dominated))
        return FALSE;

    return (BOOLEAN)((Dominated[First] >> Second) & 1);
}

NTSTATUS
NTAPI
NtGetCachedSigningLevel(
    _In_ HANDLE File,
    _Out_ PULONG Flags,
    _Out_ PSE_SIGNING_LEVEL SigningLevel,
    _Out_writes_bytes_to_opt_(*ThumbprintSize, *ThumbprintSize) PUCHAR Thumbprint,
    _Inout_opt_ PULONG ThumbprintSize,
    _Out_opt_ PULONG ThumbprintAlgorithm)
{
    KPROCESSOR_MODE AccessMode = ExGetPreviousMode();
    PFILE_OBJECT FileObject = NULL;
    ULONG FlagsValue = 0, SizeValue = 0, AlgorithmValue = 0;
    SE_SIGNING_LEVEL LevelValue = SE_SIGNING_LEVEL_UNCHECKED;
    NTSTATUS Status;

    PAGED_CODE();

    if (Flags == NULL || SigningLevel == NULL)
        return STATUS_ACCESS_VIOLATION;
    if (Thumbprint != NULL && ThumbprintSize == NULL)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (AccessMode != KernelMode)
        {
            ProbeForWrite(Flags, sizeof(*Flags), TYPE_ALIGNMENT(ULONG));
            ProbeForWrite(SigningLevel, sizeof(*SigningLevel), TYPE_ALIGNMENT(SE_SIGNING_LEVEL));
            if (ThumbprintSize != NULL)
                ProbeForWrite(ThumbprintSize, sizeof(*ThumbprintSize), TYPE_ALIGNMENT(ULONG));
            if (ThumbprintAlgorithm != NULL)
                ProbeForWrite(ThumbprintAlgorithm, sizeof(*ThumbprintAlgorithm), TYPE_ALIGNMENT(ULONG));
        }

        if (ThumbprintSize != NULL)
            SizeValue = *ThumbprintSize;
        if (AccessMode != KernelMode && Thumbprint != NULL)
            ProbeForWrite(Thumbprint, SizeValue, TYPE_ALIGNMENT(UCHAR));

        Status = ObReferenceObjectByHandle(File, FILE_READ_DATA, IoFileObjectType,
                                           AccessMode, (PVOID *)&FileObject, NULL);
        if (NT_SUCCESS(Status))
        {
            Status = SeGetCachedSigningLevel(FileObject, &FlagsValue, &LevelValue, Thumbprint,
                                              ThumbprintSize != NULL ? &SizeValue : NULL,
                                              ThumbprintAlgorithm != NULL ? &AlgorithmValue : NULL);
            if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL)
            {
                *Flags = FlagsValue;
                *SigningLevel = LevelValue;
                if (ThumbprintSize != NULL)
                    *ThumbprintSize = SizeValue;
                if (NT_SUCCESS(Status) && ThumbprintAlgorithm != NULL)
                    *ThumbprintAlgorithm = AlgorithmValue;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (FileObject != NULL)
        ObDereferenceObject(FileObject);
    return Status;
}

#define SEP_CACHED_LEVEL_REFUSED_FLAG 0x00000002

NTSTATUS
NTAPI
NtSetCachedSigningLevel(
    _In_ ULONG Flags,
    _In_ SE_SIGNING_LEVEL InputSigningLevel,
    _In_reads_(SourceFileCount) PHANDLE SourceFiles,
    _In_ ULONG SourceFileCount,
    _In_opt_ HANDLE TargetFile)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(SourceFiles);
    UNREFERENCED_PARAMETER(TargetFile);

    if (SourceFileCount == 0)
        return STATUS_INVALID_PARAMETER_4;
    if (Flags & SEP_CACHED_LEVEL_REFUSED_FLAG)
        return STATUS_INVALID_PARAMETER_1;
    if (InputSigningLevel == SE_SIGNING_LEVEL_UNCHECKED)
        return STATUS_ACCESS_DENIED;

    /* A process may only vouch for levels its own level stands for */
    if (!SeCompareSigningLevels(PsGetCurrentProcess()->SignatureLevel, InputSigningLevel))
        return STATUS_INVALID_PARAMETER_2;

    return STATUS_NOT_SUPPORTED;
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

    if (ImageType == SeImageTypeDriver)
    {
        if (CallbackType != SeImageVerificationCallbackInformational)
            return STATUS_INVALID_PARAMETER_2;
    }
    else if (ImageType == SeImageTypeAll)
    {
        if (CallbackType != SeImageVerificationCallbackBlock)
            return STATUS_INVALID_PARAMETER_2;
    }
    else
    {
        return STATUS_INVALID_PARAMETER_1;
    }
    if (Token != NULL)
        return STATUS_INVALID_PARAMETER_5;
    ASSERT(CallbackFunction != NULL && CallbackHandle != NULL);

    Callback = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Callback), SEP_IMAGE_CALLBACK_TAG);
    if (Callback == NULL)
        return STATUS_NO_MEMORY;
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
