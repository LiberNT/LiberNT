/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a client controls trace sessions from the impersonation level on only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <wmistr.h>
#include <evntrace.h>

static struct
{
    EVENT_TRACE_PROPERTIES Properties;
    WCHAR LoggerName[64];
    WCHAR LogFileName[64];
} Session;

static EVENT_TRACE_PROPERTIES *Prepare(void)
{
    RtlZeroMemory(&Session, sizeof(Session));
    Session.Properties.Wnode.BufferSize = sizeof(Session);
    Session.Properties.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    Session.Properties.Wnode.ClientContext = 1;
    Session.Properties.BufferSize = 4;
    Session.Properties.LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
    Session.Properties.LoggerNameOffset = FIELD_OFFSET(__typeof__(Session), LoggerName);
    Session.Properties.LogFileNameOffset = FIELD_OFFSET(__typeof__(Session), LogFileName);
    return &Session.Properties;
}

static void Wear(HANDLE Token)
{
    NTSTATUS Status = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));

    ok_hex(Status, STATUS_SUCCESS);
}

START_TEST(TraceControl)
{
    static const ULONG Codes[] = { EVENT_TRACE_CONTROL_QUERY, EVENT_TRACE_CONTROL_UPDATE, EVENT_TRACE_CONTROL_STOP };
    HANDLE ProcessToken, Client;
    TRACEHANDLE Own, Other;
    ULONG Error, i;
    LONG Level;
    NTSTATUS Status;

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_ALL_ACCESS, &ProcessToken);
    ok_hex(Status, STATUS_SUCCESS);

    for (Level = SecurityAnonymous; Level <= SecurityDelegation; Level++)
    {
        const ULONG Expected = (Level < SecurityImpersonation) ? ERROR_BAD_IMPERSONATION_LEVEL : ERROR_SUCCESS;
        SECURITY_QUALITY_OF_SERVICE Qos = { sizeof(Qos), Level, SECURITY_STATIC_TRACKING, FALSE };
        OBJECT_ATTRIBUTES Attributes;

        InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
        Attributes.SecurityQualityOfService = &Qos;
        Status = NtDuplicateToken(ProcessToken, TOKEN_ALL_ACCESS, &Attributes, FALSE, TokenImpersonation, &Client);
        ok_hex(Status, STATUS_SUCCESS);

        Own = Other = 0;
        Error = StartTraceW(&Own, L"TraceControlTest", Prepare());
        ok(Error == ERROR_SUCCESS, "level %ld: the process started no session, error %lu\n", Level, Error);

        Wear(Client);
        Error = StartTraceW(&Other, L"TraceControlOther", Prepare());
        ok(Error == Expected, "level %ld: start gave %lu\n", Level, Error);
        for (i = 0; i < RTL_NUMBER_OF(Codes); i++)
        {
            Error = ControlTraceW(Own, NULL, Prepare(), Codes[i]);
            ok(Error == Expected, "level %ld: control %lu gave %lu\n", Level, Codes[i], Error);
        }
        Wear(NULL);

        /* A session is still there exactly if the client was refused */
        Error = ControlTraceW(Own, NULL, Prepare(), EVENT_TRACE_CONTROL_STOP);
        ok(Error == (Expected ? ERROR_SUCCESS : ERROR_WMI_INSTANCE_NOT_FOUND), "level %ld: the last stop gave %lu\n", Level, Error);
        if (Other) ControlTraceW(Other, NULL, Prepare(), EVENT_TRACE_CONTROL_STOP);
        NtClose(Client);
    }
    NtClose(ProcessToken);
}
