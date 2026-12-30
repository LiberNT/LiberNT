/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test token-state access checks, critical ACE removal, auto-inherit flags, logon session and image callbacks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static
NTSTATUS
NTAPI
TestLogonTerminated(
    _In_ PLUID LogonId,
    _In_ PESILO Silo,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(LogonId);
    UNREFERENCED_PARAMETER(Silo);
    UNREFERENCED_PARAMETER(Context);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
TestImageCallback(
    _In_opt_ PVOID CallbackContext,
    _In_ SE_IMAGE_TYPE ImageType,
    _Inout_ PBDCB_IMAGE_INFORMATION ImageInformation)
{
    UNREFERENCED_PARAMETER(CallbackContext);
    UNREFERENCED_PARAMETER(ImageType);
    UNREFERENCED_PARAMETER(ImageInformation);
}

static
PSECURITY_DESCRIPTOR
BuildDescriptor(
    _In_ PSID Sid,
    _In_ BOOLEAN Critical,
    _In_ SECURITY_DESCRIPTOR_CONTROL Control)
{
    ULONG AclSize = sizeof(ACL) + FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + RtlLengthSid(Sid);
    PSECURITY_DESCRIPTOR Sd;
    PACL Acl;
    PACE_HEADER Ace;

    Sd = ExAllocatePoolZero(PagedPool, sizeof(SECURITY_DESCRIPTOR) + AclSize, 'dsTK');
    if (Sd == NULL) return NULL;
    Acl = (PACL)((PUCHAR)Sd + sizeof(SECURITY_DESCRIPTOR));
    RtlCreateSecurityDescriptor(Sd, SECURITY_DESCRIPTOR_REVISION);
    RtlCreateAcl(Acl, AclSize, ACL_REVISION);
    RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_ALL, Sid);
    if (Critical && NT_SUCCESS(RtlGetAce(Acl, 0, (PVOID *)&Ace)))
        Ace->AceFlags |= CRITICAL_ACE_FLAG;
    RtlSetDaclSecurityDescriptor(Sd, TRUE, Acl, FALSE);
    ((PISECURITY_DESCRIPTOR)Sd)->Control |= Control;
    return Sd;
}

static const UCHAR MissingAttributeExists[] =
{
    'a', 'r', 't', 'x', 0xF8, 8, 0, 0, 0, 'N', 0, 'o', 0, 'p', 0, 'e', 0, 0x87, 0, 0
};

static
PSECURITY_DESCRIPTOR
BuildSaclDescriptor(
    _In_ UCHAR AceType,
    _In_ UCHAR AceFlags,
    _In_ ACCESS_MASK Mask,
    _In_ PSID Sid,
    _In_reads_bytes_opt_(ConditionLength) const UCHAR *Condition,
    _In_ ULONG ConditionLength)
{
    USHORT AceSize = (USHORT)(FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + RtlLengthSid(Sid) + ConditionLength);
    ULONG AclSize = sizeof(ACL) + AceSize;
    PSECURITY_DESCRIPTOR Sd;
    PACCESS_ALLOWED_ACE Ace;
    PACL Acl;

    Sd = ExAllocatePoolZero(PagedPool, sizeof(SECURITY_DESCRIPTOR) + AclSize, 'dsTK');
    if (Sd == NULL) return NULL;
    Acl = (PACL)((PUCHAR)Sd + sizeof(SECURITY_DESCRIPTOR));
    RtlCreateSecurityDescriptor(Sd, SECURITY_DESCRIPTOR_REVISION);
    RtlCreateAcl(Acl, AclSize, ACL_REVISION);
    Ace = (PACCESS_ALLOWED_ACE)(Acl + 1);
    Ace->Header.AceType = AceType;
    Ace->Header.AceFlags = AceFlags;
    Ace->Header.AceSize = AceSize;
    Ace->Mask = Mask;
    RtlCopySid(RtlLengthSid(Sid), &Ace->SidStart, Sid);
    if (Condition != NULL)
        RtlCopyMemory((PUCHAR)&Ace->SidStart + RtlLengthSid(Sid), Condition, ConditionLength);
    Acl->AceCount = 1;
    RtlSetSaclSecurityDescriptor(Sd, TRUE, Acl, FALSE);
    return Sd;
}

static
ACCESS_MASK
AdjustedAccess(
    _In_ PVOID AuxData,
    _In_ POBJECT_TYPE ObjectType,
    _In_opt_ PSECURITY_DESCRIPTOR Sd,
    _In_ ULONG PrivilegeFlags,
    _In_ BOOLEAN Constraints)
{
    GENERIC_MAPPING Mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
    ACCESS_STATE AccessState;
    ACCESS_MASK Granted;
    NTSTATUS Status;

    if (Sd == NULL) return 0xDEADBEEF;
    RtlZeroMemory(&AccessState, sizeof(AccessState));
    Status = SeCreateAccessState(&AccessState, AuxData, READ_CONTROL, &Mapping);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return 0xDEADBEEF;
    AccessState.Flags = (AccessState.Flags & ~(TOKEN_HAS_BACKUP_PRIVILEGE | TOKEN_HAS_RESTORE_PRIVILEGE)) | PrivilegeFlags;
    AccessState.PreviouslyGrantedAccess = 0x11F01FF;
    if (Constraints)
        SeAdjustAccessStateForAccessConstraints(ObjectType, Sd, &AccessState);
    else
        SeAdjustAccessStateForTrustLabel(ObjectType, Sd, &AccessState);
    Granted = AccessState.PreviouslyGrantedAccess;
    SeDeleteAccessState(&AccessState);
    return Granted;
}

static
BOOLEAN
ShouldCheckParent(
    _In_ PVOID AuxData,
    _In_opt_ PSECURITY_DESCRIPTOR Sd,
    _In_ ACCESS_MASK Remaining)
{
    GENERIC_MAPPING Mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
    ACCESS_STATE AccessState;
    BOOLEAN Result;
    NTSTATUS Status;

    if (Sd == NULL) return 2;
    RtlZeroMemory(&AccessState, sizeof(AccessState));
    Status = SeCreateAccessState(&AccessState, AuxData, READ_CONTROL, &Mapping);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return 2;
    AccessState.RemainingDesiredAccess = Remaining;
    Result = SeShouldCheckForAccessRightsFromParent(*IoFileObjectType, Sd, &AccessState);
    SeDeleteAccessState(&AccessState);
    return Result;
}

static
VOID
TestTrustAndFilter(VOID)
{
    static SID_IDENTIFIER_AUTHORITY TrustAuthority = {SECURITY_PROCESS_TRUST_AUTHORITY};
    UCHAR ProtectedBuffer[SECURITY_MAX_SID_SIZE], NoneBuffer[SECURITY_MAX_SID_SIZE];
    PSID ProtectedSid = (PSID)ProtectedBuffer, NoneSid = (PSID)NoneBuffer;
    PSECURITY_DESCRIPTOR Trust, TrustNone, Filter, FilterProtected, Empty;
    const ULONG Both = TOKEN_HAS_BACKUP_PRIVILEGE | TOKEN_HAS_RESTORE_PRIVILEGE;
    PVOID AuxData;

    AuxData = ExAllocatePoolZero(PagedPool, 0xE0, 'SAmK');
    if (!AuxData)
    {
        skip(0, "no memory\n");
        return;
    }
    RtlInitializeSid(ProtectedSid, &TrustAuthority, 2);
    *RtlSubAuthoritySid(ProtectedSid, 0) = 1024;
    *RtlSubAuthoritySid(ProtectedSid, 1) = 8192;
    RtlInitializeSid(NoneSid, &TrustAuthority, 2);
    *RtlSubAuthoritySid(NoneSid, 0) = 0;
    *RtlSubAuthoritySid(NoneSid, 1) = 0;

    Trust = BuildSaclDescriptor(SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE, 0, READ_CONTROL, ProtectedSid, NULL, 0);
    TrustNone = BuildSaclDescriptor(SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE, 0, READ_CONTROL, NoneSid, NULL, 0);
    Filter = BuildSaclDescriptor(SYSTEM_ACCESS_FILTER_ACE_TYPE, 0, READ_CONTROL, SeExports->SeWorldSid,
                                 MissingAttributeExists, sizeof(MissingAttributeExists));
    FilterProtected = BuildSaclDescriptor(SYSTEM_ACCESS_FILTER_ACE_TYPE, TRUST_PROTECTED_FILTER_ACE_FLAG, READ_CONTROL,
                                          SeExports->SeWorldSid, MissingAttributeExists, sizeof(MissingAttributeExists));
    Empty = BuildSaclDescriptor(SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE, INHERIT_ONLY_ACE | OBJECT_INHERIT_ACE,
                                READ_CONTROL, ProtectedSid, NULL, 0);

    ok_eq_hex(AdjustedAccess(AuxData, *IoFileObjectType, Trust, Both, FALSE), 0x20060UL);
    ok_eq_hex(AdjustedAccess(AuxData, *IoFileObjectType, Trust, TOKEN_HAS_BACKUP_PRIVILEGE, FALSE), 0xF0176UL);
    ok_eq_hex(AdjustedAccess(AuxData, *IoFileObjectType, Trust, 0, FALSE), 0x11F01FFUL);
    ok_eq_hex(AdjustedAccess(AuxData, *PsProcessType, Trust, Both, FALSE), 0x11F01FFUL);
    ok_eq_hex(AdjustedAccess(AuxData, *IoFileObjectType, TrustNone, Both, FALSE), 0x11F01FFUL);
    ok_eq_hex(AdjustedAccess(AuxData, *IoFileObjectType, Empty, Both, FALSE), 0x11F01FFUL);
    ok_eq_hex(AdjustedAccess(AuxData, *IoFileObjectType, Trust, Both, TRUE), 0x20060UL);
    ok_eq_hex(AdjustedAccess(AuxData, *IoFileObjectType, FilterProtected, Both, FALSE), 0x11F01FFUL);
    ok_eq_hex(AdjustedAccess(AuxData, *IoFileObjectType, FilterProtected, Both, TRUE), 0x1020060UL);
    ok_eq_hex(AdjustedAccess(AuxData, *IoFileObjectType, Filter, Both, TRUE), 0x11F01FFUL);

    ok_eq_bool(ShouldCheckParent(AuxData, Empty, FILE_READ_DATA), TRUE);
    ok_eq_bool(ShouldCheckParent(AuxData, TrustNone, FILE_READ_DATA), TRUE);
    ok_eq_bool(ShouldCheckParent(AuxData, Trust, READ_CONTROL), FALSE);
    ok_eq_bool(ShouldCheckParent(AuxData, Filter, READ_CONTROL), TRUE);
    ok_eq_bool(ShouldCheckParent(AuxData, Filter, READ_CONTROL | ACCESS_SYSTEM_SECURITY), TRUE);
    ok_eq_bool(ShouldCheckParent(AuxData, Filter, FILE_READ_DATA), FALSE);
    ok_eq_bool(ShouldCheckParent(AuxData, FilterProtected, FILE_READ_DATA), FALSE);

    if (Trust) ExFreePoolWithTag(Trust, 'dsTK');
    if (TrustNone) ExFreePoolWithTag(TrustNone, 'dsTK');
    if (Filter) ExFreePoolWithTag(Filter, 'dsTK');
    if (FilterProtected) ExFreePoolWithTag(FilterProtected, 'dsTK');
    if (Empty) ExFreePoolWithTag(Empty, 'dsTK');
    ExFreePoolWithTag(AuxData, 'SAmK');
}

START_TEST(SeExtras)
{
    SECURITY_SUBJECT_CONTEXT Subject;
    PSECURITY_DESCRIPTOR Critical = NULL, Plain = NULL, Adjusted = (PSECURITY_DESCRIPTOR)1;
    GENERIC_MAPPING Mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
    ACCESS_MASK Granted = 0;
    NTSTATUS AccessStatus = STATUS_PENDING, Status;
    BOOLEAN Removed = TRUE, Apply = TRUE, Staging = TRUE, Ok;
    ULONG SessionId = MAXULONG, Flags;
    BOOLEAN Service = 2;
    PVOID Handle = NULL;

    Status = SeRegisterLogonSessionTerminatedRoutineEx(TestLogonTerminated, (PVOID)1);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_hex(SeUnregisterLogonSessionTerminatedRoutineEx(TestLogonTerminated, (PVOID)2), STATUS_NOT_FOUND);
        ok_eq_hex(SeUnregisterLogonSessionTerminatedRoutineEx(TestLogonTerminated, (PVOID)1), STATUS_SUCCESS);
    }

    SeCaptureSubjectContext(&Subject);
    Status = SeQuerySessionIdTokenEx(SeQuerySubjectContextToken(&Subject), &SessionId, &Service);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Service == TRUE || Service == FALSE, "IsServiceSession %u\n", Service);
    trace("session %lu, service session %u\n", SessionId, Service);

    Critical = BuildDescriptor(SeExports->SeWorldSid, TRUE, SE_DACL_AUTO_INHERITED);
    Plain = BuildDescriptor(SeExports->SeLocalSystemSid, FALSE, 0);
    if (Critical && Plain)
    {
        Ok = SeAccessCheckFromStateEx(Critical, Subject.PrimaryToken, NULL, FILE_READ_DATA, 0, NULL, &Mapping,
                                      KernelMode, &Granted, &AccessStatus);
        ok(Ok && AccessStatus == STATUS_SUCCESS && (Granted & FILE_READ_DATA), "access check: %d %lx %lx\n", Ok, AccessStatus, Granted);

        SeCheckForCriticalAceRemoval(Critical, Plain, &Subject, &Removed);
        ok(Removed == FALSE, "removing a critical ACE: reported %u\n", Removed);
        Removed = TRUE;
        SeCheckForCriticalAceRemoval(Critical, Critical, &Subject, &Removed);
        ok(Removed == FALSE, "keeping the critical ACE was reported as removal\n");
        Removed = TRUE;
        SeCheckForCriticalAceRemoval(Plain, Critical, &Subject, &Removed);
        ok(Removed == FALSE, "a descriptor without critical ACEs reported a removal\n");

        Flags = SeComputeAutoInheritByObjectType(*IoFileObjectType, NULL, Critical);
        ok(Flags & SEF_DACL_AUTO_INHERIT, "auto-inherit flags %lx from an auto-inherited parent\n", Flags);
        Flags = SeComputeAutoInheritByObjectType(*IoFileObjectType, NULL, Plain);
        ok(!(Flags & SEF_DACL_AUTO_INHERIT), "auto-inherit flags %lx from a plain parent\n", Flags);

        Status = SeAdjustObjectSecurity(NULL, Plain, Critical, &Subject, &Adjusted, &Apply);
        ok_eq_hex(Status, STATUS_NOT_IMPLEMENTED);
        trace("SeAdjustObjectSecurity: apply %u, adjusted %p\n", Apply, Adjusted);
        if (NT_SUCCESS(Status) && Apply && Adjusted) ExFreePool(Adjusted);
    }
    if (Critical) ExFreePoolWithTag(Critical, 'dsTK');
    if (Plain) ExFreePoolWithTag(Plain, 'dsTK');

    SeAuditingAnyFileEventsWithContextEx(NULL, &Subject, &Staging);
    trace("audit staging %u\n", Staging);
    SeReleaseSubjectContext(&Subject);

    Status = SeRegisterImageVerificationCallback(SeImageTypeDriver, SeImageVerificationCallbackInformational,
                                                 TestImageCallback, NULL, NULL, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) SeUnregisterImageVerificationCallback(Handle);

    TestTrustAndFilter();
}
