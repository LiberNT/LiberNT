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
        ok(Removed == !SeSinglePrivilegeCheck(RtlConvertLongToLuid(SE_TCB_PRIVILEGE), UserMode),
           "removing a critical ACE: reported %u\n", Removed);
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
}
