/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A client that may only be identified controls no trace session, whatever groups it is in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/wmi/etwlog.c"
#include <hostrt.h>

PSID SeLocalSystemSid = (PSID)1, SeAliasAdminsSid = (PSID)2, SeLocalServiceSid = (PSID)3, SeNetworkServiceSid = (PSID)4;

static TOKEN Process, Client;
static LONG Worn, Captured;
static ULONG Reached;
static BOOLEAN IsMember[2];
static KPROCESSOR_MODE Mode;

VOID NTAPI CHECK_PAGED_CODE_RTL(char *File, int Line) { }
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return Mode; }
VOID NTAPI SeLockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { }
VOID NTAPI SeUnlockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { }
VOID NTAPI SeReleaseSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { Captured--; }

VOID NTAPI SeCaptureSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject)
{
    RtlZeroMemory(Subject, sizeof(*Subject));
    Subject->PrimaryToken = &Process;
    if (Worn >= 0)
    {
        Subject->ClientToken = &Client;
        Subject->ImpersonationLevel = Worn;
    }
    Captured++;
}

BOOLEAN NTAPI SepSidInToken(PACCESS_TOKEN Token, PSID Sid)
{
    HOST_CHECK(Captured == 1);
    return Sid == SeAliasAdminsSid && IsMember[Token == &Client];
}

/* Where a caller that was let in arrives */
NTSTATUS NTAPI EtwpEnableGuid(PVOID In, ULONG Length, KPROCESSOR_MODE PreviousMode)
{
    Reached++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI EtwpSetPeriodicCapture(PVOID In, ULONG Length, KPROCESSOR_MODE PreviousMode)
{
    return EtwpEnableGuid(In, Length, PreviousMode);
}

int main(void)
{
    static const ULONG Codes[] = {EtwStartLoggerCode, EtwStopLoggerCode, EtwQueryLoggerCode, EtwUpdateLoggerCode,
                                  EtwFlushLoggerCode, EtwEnableGuidCode, EtwSetPeriodicCaptureCode, EtwRealtimeConnectCode};
    WMI_LOGGER_INFORMATION Info = {0};
    ULONG i, Members, Size;

    for (Worn = -1; Worn <= SecurityDelegation; Worn++)
    {
        for (Members = 0; Members < 4; Members++)
        {
            const NTSTATUS Refusal = (Worn >= 0 && Worn < SecurityImpersonation) ? STATUS_BAD_IMPERSONATION_LEVEL :
                                     (Members & (Worn >= 0 ? 2 : 1)) ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;

            IsMember[0] = Members & 1;
            IsMember[1] = Members >> 1;
            for (i = 0; i < RTL_NUMBER_OF(Codes); i++)
            {
                const BOOLEAN IsProvider = Codes[i] == EtwEnableGuidCode || Codes[i] == EtwSetPeriodicCaptureCode;
                NTSTATUS Status;

                /* No name, no session and no room for an answer: whoever is let in fails for one of these */
                Mode = UserMode;
                Reached = Size = 0;
                Status = NtTraceControl(Codes[i], &Info, sizeof(Info), &Info,
                                        (Codes[i] == EtwRealtimeConnectCode) ? 0 : sizeof(Info), &Size);
                if (NT_SUCCESS(Refusal))
                    HOST_CHECK_MSG(Status != STATUS_BAD_IMPERSONATION_LEVEL && Status != STATUS_ACCESS_DENIED,
                                   "level %d, members %u, code %u: 0x%x", (int)Worn, (unsigned)Members, (unsigned)Codes[i],
                                   (unsigned)Status);
                else
                    HOST_CHECK_MSG(Status == Refusal, "level %d, members %u, code %u: 0x%x, not 0x%x", (int)Worn,
                                   (unsigned)Members, (unsigned)Codes[i], (unsigned)Status, (unsigned)Refusal);
                HOST_CHECK(Reached == (IsProvider && NT_SUCCESS(Refusal)) && !Captured);
            }

            HOST_CHECK(EtwpCheckControlAccess(UserMode, TRUE) == Refusal && !Captured);
            HOST_CHECK(EtwpCheckControlAccess(KernelMode, TRUE) == STATUS_SUCCESS && !Captured);
        }
    }
    return HOST_CHECK_DONE();
}
