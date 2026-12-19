/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The explicit device access check unlocks the subject context when the restricted token cannot be made
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/fastfat/acchksup.c"
#include <hostrt.h>

static SE_EXPORTS Exports;
PSE_EXPORTS SeExports = &Exports;
static int Locks, Releases, Dereferences;
static NTSTATUS RestrictStatus;
static int RestrictedToken;
static GENERIC_MAPPING Mapping;

BOOLEAN NTAPI SePrivilegeCheck(PPRIVILEGE_SET RequiredPrivileges, PSECURITY_SUBJECT_CONTEXT SubjectSecurityContext,
                               KPROCESSOR_MODE AccessMode)
{
    return FALSE;
}

VOID NTAPI SeLockSubjectContext(PSECURITY_SUBJECT_CONTEXT SubjectContext)
{
    Locks++;
}

VOID NTAPI SeUnlockSubjectContext(PSECURITY_SUBJECT_CONTEXT SubjectContext)
{
    Locks--;
}

VOID NTAPI SeReleaseSubjectContext(PSECURITY_SUBJECT_CONTEXT SubjectContext)
{
    Releases++;
}

NTSTATUS NTAPI SeFilterToken(PACCESS_TOKEN ExistingToken, ULONG Flags, PTOKEN_GROUPS SidsToDisable,
                             PTOKEN_PRIVILEGES PrivilegesToDelete, PTOKEN_GROUPS RestrictedSids,
                             PACCESS_TOKEN *FilteredToken)
{
    if (!NT_SUCCESS(RestrictStatus))
        return RestrictStatus;
    *FilteredToken = &RestrictedToken;
    return STATUS_SUCCESS;
}

PGENERIC_MAPPING NTAPI IoGetFileObjectGenericMapping(VOID)
{
    return &Mapping;
}

BOOLEAN NTAPI SeAccessCheck(PSECURITY_DESCRIPTOR SecurityDescriptor, PSECURITY_SUBJECT_CONTEXT SubjectSecurityContext,
                            BOOLEAN SubjectContextLocked, ACCESS_MASK DesiredAccess, ACCESS_MASK PreviouslyGrantedAccess,
                            PPRIVILEGE_SET *Privileges, PGENERIC_MAPPING GenericMapping, KPROCESSOR_MODE AccessMode,
                            PACCESS_MASK GrantedAccess, PNTSTATUS AccessStatus)
{
    *GrantedAccess = 0;
    *AccessStatus = STATUS_ACCESS_DENIED;
    return FALSE;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    Dereferences++;
    return 0;
}

int main(void)
{
    static IRP_CONTEXT IrpContext;
    static DEVICE_OBJECT Device;
    static int Primary;
    static ACCESS_STATE State;

    State.OriginalDesiredAccess = 1;
    State.SubjectSecurityContext.PrimaryToken = &Primary;
    RestrictStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(FatExplicitDeviceAccessGranted(&IrpContext, &Device, &State, UserMode) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(Locks == 0, "a restricted token that could not be made left the subject context locked");
    HOST_CHECK_MSG(Releases == 0, "a restricted token that could not be made released a subject context it does not own");
    RestrictStatus = STATUS_SUCCESS;
    HOST_CHECK(FatExplicitDeviceAccessGranted(&IrpContext, &Device, &State, UserMode) == STATUS_ACCESS_DENIED);
    HOST_CHECK_MSG(Dereferences == 1 && State.SubjectSecurityContext.PrimaryToken == &Primary,
                   "the access check with the restricted token did not give the original token back");
    return HOST_CHECK_DONE();
}
