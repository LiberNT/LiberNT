/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An alarm names a client that may at least be identified
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/seaudit.c"
#include <hostrt.h>

#define CLIENT ((HANDLE)(ULONG_PTR)0x44)

POBJECT_TYPE SeTokenObjectType;
const LUID SeAuditPrivilege = {SE_AUDIT_PRIVILEGE, 0};
static TOKEN Process, Client;
static BOOLEAN MayAudit;
static LONG References;

KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return UserMode; }
VOID NTAPI SeCaptureSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { RtlZeroMemory(Subject, sizeof(*Subject)); Subject->PrimaryToken = &Process; References++; }
VOID NTAPI SeReleaseSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { References--; }
VOID NTAPI SeLockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { }
VOID NTAPI SeUnlockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { }

BOOLEAN NTAPI SepPrivilegeCheck(PTOKEN Token, PLUID_AND_ATTRIBUTES Privileges, ULONG Count, ULONG Control, KPROCESSOR_MODE Mode)
{
    HOST_CHECK(Token == &Process && Count == 1 && Privileges->Luid.LowPart == SE_AUDIT_PRIVILEGE);
    return MayAudit;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    HOST_CHECK(DesiredAccess == TOKEN_QUERY && AccessMode == UserMode);
    if (Handle != CLIENT) return STATUS_INVALID_HANDLE;
    References++;
    *Object = &Client;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &Client);
    References--;
    return 1;
}

static VOID Check(HANDLE Handle, NTSTATUS Expected, const char *What, LONG Level)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"test");
    PRIVILEGE_SET Privileges = {1, 0, {{{SE_TCB_PRIVILEGE, 0}, 0}}};
    BOOLEAN Generate = TRUE;
    NTSTATUS Status[3];
    ULONG i;

    Status[0] = NtOpenObjectAuditAlarm(&Name, NULL, &Name, &Name, NULL, Handle, 0, 0, NULL, FALSE, TRUE, &Generate);
    Status[1] = NtPrivilegeObjectAuditAlarm(&Name, NULL, Handle, 0, &Privileges, TRUE);
    Status[2] = NtPrivilegedServiceAuditAlarm(&Name, &Name, Handle, &Privileges, TRUE);
    for (i = 0; i < RTL_NUMBER_OF(Status); i++)
        HOST_CHECK_MSG(Status[i] == Expected, "%s, level %d, call %u: %#x and not %#x", What, (int)Level, (unsigned)i,
                       (unsigned)Status[i], (unsigned)Expected);
    HOST_CHECK(References == 0);
}

int main(void)
{
    LONG Level;

    for (Level = SecurityAnonymous; Level <= SecurityDelegation; Level++)
    {
        Client.ImpersonationLevel = Level;
        MayAudit = TRUE;
        Client.TokenType = TokenImpersonation;
        Check(CLIENT, Level < SecurityIdentification ? STATUS_BAD_IMPERSONATION_LEVEL : STATUS_SUCCESS, "client", Level);
        Client.TokenType = TokenPrimary;
        Check(CLIENT, STATUS_SUCCESS, "primary token", Level);
        Check(NULL, STATUS_INVALID_HANDLE, "no token", Level);
        MayAudit = FALSE;
        Check(CLIENT, STATUS_PRIVILEGE_NOT_HELD, "no privilege", Level);
    }
    return HOST_CHECK_DONE();
}
