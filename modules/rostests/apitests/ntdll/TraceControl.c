/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test who controls a trace session, and that it has to be there before that matters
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

static void Control(PCWSTR Name, TRACEHANDLE Session, ULONG Code, HANDLE Client, ULONG Expected)
{
    ULONG Error;

    Wear(Client);
    Error = ControlTraceW(Session, Name, Prepare(), Code);
    Wear(NULL);
    ok(Error == Expected, "%ls 0x%I64x: control %lu gave %lu, not %lu\n", Name ? Name : L"number", Session, Code, Error, Expected);
}

/* Whoever may control nothing is told so for a session that is there, and that there is none otherwise */
static void TestUnknown(HANDLE ProcessToken)
{
    static const ULONG Codes[] = { EVENT_TRACE_CONTROL_QUERY, EVENT_TRACE_CONTROL_UPDATE, EVENT_TRACE_CONTROL_FLUSH, EVENT_TRACE_CONTROL_STOP };
    static const struct { TRACEHANDLE Handle; ULONG Error; } Unknown[] =
    {
        { 79, ERROR_WMI_INSTANCE_NOT_FOUND }, { 0x1004F, ERROR_WMI_INSTANCE_NOT_FOUND }, { 80, ERROR_INVALID_HANDLE }, { 0x7000, ERROR_INVALID_HANDLE },
    };
    static const GUID Provider = { 0x6d1c3f0a, 0x51c2, 0x4b7e, { 0x9a, 0x10, 0x3c, 0x55, 0x0e, 0x77, 0x21, 0xd4 } };
    static SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_NT_AUTHORITY };
    SECURITY_QUALITY_OF_SERVICE Qos = { sizeof(Qos), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE };
    struct { TOKEN_GROUPS Groups; SID_AND_ATTRIBUTES More; } Off;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Filtered, Clients[3];
    TRACEHANDLE Own = 0, Other;
    ULONG Error, i, j;
    NTSTATUS Status;

    /* Nobody, whoever may only be identified, and whoever may control sessions */
    Off.Groups.GroupCount = 2;
    AllocateAndInitializeSid(&Authority, 1, SECURITY_LOCAL_SYSTEM_RID, 0, 0, 0, 0, 0, 0, 0, &Off.Groups.Groups[0].Sid);
    AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &Off.More.Sid);
    Off.Groups.Groups[0].Attributes = Off.More.Attributes = 0;
    Status = NtFilterToken(ProcessToken, 0, &Off.Groups, NULL, NULL, &Filtered);
    ok_hex(Status, STATUS_SUCCESS);
    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Attributes.SecurityQualityOfService = &Qos;
    for (i = 0; i < RTL_NUMBER_OF(Clients); i++)
    {
        Qos.ImpersonationLevel = (i == 1) ? SecurityIdentification : SecurityImpersonation;
        Status = NtDuplicateToken(i ? ProcessToken : Filtered, TOKEN_ALL_ACCESS, &Attributes, FALSE, TokenImpersonation, &Clients[i]);
        ok_hex(Status, STATUS_SUCCESS);
    }

    Error = StartTraceW(&Own, L"TraceControlTest", Prepare());
    ok_int(Error, ERROR_SUCCESS);
    for (i = 0; i < RTL_NUMBER_OF(Clients); i++)
    {
        const ULONG Refusal = i ? (i == 1) ? ERROR_BAD_IMPERSONATION_LEVEL : ERROR_SUCCESS : ERROR_ACCESS_DENIED;

        for (j = 0; j < RTL_NUMBER_OF(Unknown) * RTL_NUMBER_OF(Codes); j++)
            Control(NULL, Unknown[j / 4].Handle, Codes[j % 4], Clients[i], Unknown[j / 4].Error);
        for (j = 0; j < RTL_NUMBER_OF(Codes); j++)
        {
            Control(L"TraceControlNone", 0, Codes[j], Clients[i], ERROR_WMI_INSTANCE_NOT_FOUND);
            if (Refusal || Codes[j] != EVENT_TRACE_CONTROL_STOP) Control(L"TraceControlTest", 0, Codes[j], Clients[i], Refusal);
        }

        Other = 0;
        Wear(Clients[i]);
        Error = StartTraceW(&Other, L"TraceControlTest", Prepare());
        Wear(NULL);
        ok(Error == ERROR_ALREADY_EXISTS, "client %lu: a second start gave %lu\n", i, Error);
        Prepare()->LogFileMode |= EVENT_TRACE_FILE_MODE_SEQUENTIAL | EVENT_TRACE_FILE_MODE_CIRCULAR;
        Wear(Clients[i]);
        Error = StartTraceW(&Other, L"TraceControlOther", &Session.Properties);
        Wear(NULL);
        ok(Error == ERROR_INVALID_PARAMETER, "client %lu: a start of two kinds gave %lu\n", i, Error);
        Wear(Clients[i]);
        Error = EnableTraceEx2(79, &Provider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION, 0, 0, 0, NULL);
        Wear(NULL);
        ok(Error == ERROR_WMI_INSTANCE_NOT_FOUND, "client %lu: enabling for no session gave %lu\n", i, Error);
        Wear(Clients[i]);
        Error = EnableTraceEx2(Own, &Provider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION, 0, 0, 0, NULL);
        Wear(NULL);
        ok(Error == Refusal, "client %lu: enabling gave %lu\n", i, Error);
        NtClose(Clients[i]);
    }
    Control(L"TraceControlTest", 0, EVENT_TRACE_CONTROL_STOP, NULL, ERROR_SUCCESS);
    NtClose(Filtered);
    FreeSid(Off.Groups.Groups[0].Sid);
    FreeSid(Off.More.Sid);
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
    TestUnknown(ProcessToken);
    NtClose(ProcessToken);
}
