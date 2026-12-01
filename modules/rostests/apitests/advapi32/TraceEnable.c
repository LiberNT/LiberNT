/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test enabling event providers from a trace session
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <wmistr.h>
#include <evntrace.h>
#include <evntprov.h>
#include <evntcons.h>

#ifndef PROCESS_TRACE_MODE_EVENT_RECORD
#define PROCESS_TRACE_MODE_EVENT_RECORD 0x10000000
#endif

#define TEST_SESSION L"LiberNTTraceEnableTest"

static const GUID Provider1 = { 0x1d6e3a4b, 0x9b2c, 0x4f11, { 0x8a, 0x77, 0x41, 0x62, 0x65, 0x72, 0x4e, 0x10 } };

typedef struct _CALLBACK_RECORD
{
    HANDLE Event;
    volatile LONG Count;
    ULONG LastCode;
    UCHAR LastLevel;
    ULONGLONG LastAny;
    ULONGLONG LastAll;
    BOOL SourceIdPresent;
} CALLBACK_RECORD, *PCALLBACK_RECORD;

typedef struct _SESSION_PROPERTIES
{
    EVENT_TRACE_PROPERTIES Properties;
    WCHAR Names[1024];
} SESSION_PROPERTIES;

static LONG EventsSeen;

static void NTAPI
EnableCallback(LPCGUID SourceId, ULONG IsEnabled, UCHAR Level, ULONGLONG MatchAny, ULONGLONG MatchAll,
               PEVENT_FILTER_DESCRIPTOR Filter, PVOID Context)
{
    PCALLBACK_RECORD Record = Context;

    UNREFERENCED_PARAMETER(Filter);
    Record->LastCode = IsEnabled;
    Record->LastLevel = Level;
    Record->LastAny = MatchAny;
    Record->LastAll = MatchAll;
    Record->SourceIdPresent = SourceId != NULL;
    InterlockedIncrement(&Record->Count);
    SetEvent(Record->Event);
}

static BOOL
WaitCallback(PCALLBACK_RECORD Record, ULONG Code)
{
    while (WaitForSingleObject(Record->Event, 5000) == WAIT_OBJECT_0)
    {
        if (Record->LastCode == Code)
            return TRUE;
    }
    return FALSE;
}

static void
InitProperties(SESSION_PROPERTIES *Props, PCWSTR LogFile)
{
    ZeroMemory(Props, sizeof(*Props));
    Props->Properties.Wnode.BufferSize = sizeof(*Props);
    Props->Properties.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    Props->Properties.Wnode.ClientContext = 1;
    Props->Properties.LogFileMode = EVENT_TRACE_FILE_MODE_SEQUENTIAL;
    Props->Properties.LoggerNameOffset = sizeof(Props->Properties);
    Props->Properties.LogFileNameOffset = sizeof(Props->Properties) + 256 * sizeof(WCHAR);
    if (LogFile)
        lstrcpyW((PWSTR)((PUCHAR)Props + Props->Properties.LogFileNameOffset), LogFile);
}

static void WINAPI
RecordCallback(PEVENT_RECORD Record)
{
    if (IsEqualGUID(&Record->EventHeader.ProviderId, &Provider1))
        InterlockedIncrement(&EventsSeen);
}

static void
TestEnabled(REGHANDLE Handle)
{
    EVENT_DESCRIPTOR Wanted = { 1, 0, 0, 4, 0, 0, 0x10 };
    EVENT_DESCRIPTOR TooVerbose = { 2, 0, 0, 5, 0, 0, 0x10 };
    EVENT_DESCRIPTOR OtherKeyword = { 3, 0, 0, 4, 0, 0, 0x20 };
    EVENT_DESCRIPTOR NoKeyword = { 4, 0, 0, 4, 0, 0, 0 };

    ok(EventEnabled(Handle, &Wanted), "a matching event is not enabled\n");
    ok(!EventEnabled(Handle, &TooVerbose), "a more verbose event is enabled\n");
    ok(!EventEnabled(Handle, &OtherKeyword), "an event with another keyword is enabled\n");
    ok(EventEnabled(Handle, &NoKeyword), "an event without keywords is not enabled\n");
    ok(EventProviderEnabled(Handle, 4, 0x10), "the provider is not enabled for level 4\n");
    ok(!EventProviderEnabled(Handle, 5, 0x10), "the provider is enabled for level 5\n");
    ok(EventWrite(Handle, &Wanted, 0, NULL) == ERROR_SUCCESS, "EventWrite failed\n");
    ok(EventWrite(Handle, &TooVerbose, 0, NULL) == ERROR_SUCCESS, "EventWrite of a filtered event failed\n");
}

START_TEST(TraceEnable)
{
    CALLBACK_RECORD Record1, Record2;
    SESSION_PROPERTIES Props;
    EVENT_TRACE_LOGFILEW Log;
    TRACEHANDLE Session = 0, Processing;
    REGHANDLE Handle1 = 0, Handle2 = 0;
    EVENT_DESCRIPTOR Descriptor = { 1, 0, 0, 4, 0, 0, 0x10 };
    WCHAR LogFile[MAX_PATH];
    ULONG Status;

    ZeroMemory(&Record1, sizeof(Record1));
    ZeroMemory(&Record2, sizeof(Record2));
    Record1.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Record2.Event = CreateEventW(NULL, FALSE, FALSE, NULL);

    ok(EventRegister(&Provider1, EnableCallback, &Record1, &Handle1) == ERROR_SUCCESS, "EventRegister failed\n");
    ok(!EventProviderEnabled(Handle1, 0, 0), "a provider no session enabled is enabled\n");
    ok(EventWrite(Handle1, &Descriptor, 0, NULL) == ERROR_SUCCESS, "EventWrite while disabled failed\n");

    GetTempPathW(ARRAYSIZE(LogFile), LogFile);
    lstrcatW(LogFile, L"LiberNTTraceEnable.etl");
    DeleteFileW(LogFile);
    InitProperties(&Props, NULL);
    ControlTraceW(0, TEST_SESSION, &Props.Properties, EVENT_TRACE_CONTROL_STOP);
    InitProperties(&Props, LogFile);
    Status = StartTraceW(&Session, TEST_SESSION, &Props.Properties);
    if (Status != ERROR_SUCCESS)
    {
        skip("StartTraceW failed: %lu\n", Status);
        EventUnregister(Handle1);
        return;
    }

    Status = EnableTraceEx2(Session, &Provider1, 3, 4, 0x10, 0, 0, NULL);
    ok(Status == ERROR_INVALID_PARAMETER, "an unknown control code: %lu\n", Status);
    Status = EnableTraceEx2((TRACEHANDLE)0x7777, &Provider1, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 4, 0x10, 0, 0, NULL);
    ok(Status == ERROR_INVALID_PARAMETER, "enabling through a bogus session: %lu\n", Status);

    Status = EnableTraceEx2(Session, &Provider1, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 4, 0x10, 0, 0, NULL);
    ok(Status == ERROR_SUCCESS, "EnableTraceEx2 failed: %lu\n", Status);
    ok(WaitCallback(&Record1, EVENT_CONTROL_CODE_ENABLE_PROVIDER), "no enable callback\n");
    ok(Record1.LastLevel == 4 && Record1.LastAny == 0x10 && Record1.LastAll == 0, "enable callback level %u any %I64x all %I64x\n",
       Record1.LastLevel, Record1.LastAny, Record1.LastAll);
    TestEnabled(Handle1);

    ok(EventRegister(&Provider1, EnableCallback, &Record2, &Handle2) == ERROR_SUCCESS, "a second EventRegister failed\n");
    ok(WaitCallback(&Record2, EVENT_CONTROL_CODE_ENABLE_PROVIDER), "a provider registered after enabling was not enabled\n");
    ok(EventProviderEnabled(Handle2, 4, 0x10), "the second registration is not enabled\n");

    Status = EnableTraceEx2(Session, &Provider1, EVENT_CONTROL_CODE_CAPTURE_STATE, 0, 0, 0, 0, NULL);
    ok(Status == ERROR_SUCCESS, "capture state: %lu\n", Status);
    ok(WaitCallback(&Record1, EVENT_CONTROL_CODE_CAPTURE_STATE), "no capture state callback\n");
    ok(EventProviderEnabled(Handle1, 4, 0x10), "capture state disabled the provider\n");

    Status = EnableTraceEx2(Session, &Provider1, EVENT_CONTROL_CODE_DISABLE_PROVIDER, 0, 0, 0, 0, NULL);
    ok(Status == ERROR_SUCCESS, "disabling: %lu\n", Status);
    ok(WaitCallback(&Record1, EVENT_CONTROL_CODE_DISABLE_PROVIDER), "no disable callback\n");
    ok(!EventProviderEnabled(Handle1, 4, 0x10), "the provider is still enabled\n");

    Status = EnableTraceEx2(Session, &Provider1, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 4, 0x10, 0, 0, NULL);
    ok(Status == ERROR_SUCCESS && WaitCallback(&Record1, EVENT_CONTROL_CODE_ENABLE_PROVIDER), "enabling again: %lu\n", Status);
    ok(EventWrite(Handle1, &Descriptor, 0, NULL) == ERROR_SUCCESS, "EventWrite failed\n");

    ok(ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_STOP) == ERROR_SUCCESS, "stopping the session failed\n");
    ok(WaitCallback(&Record1, EVENT_CONTROL_CODE_DISABLE_PROVIDER), "stopping the session did not disable the provider\n");
    ok(!EventProviderEnabled(Handle1, 4, 0x10), "the provider is enabled after the session stopped\n");
    EventUnregister(Handle2);
    EventUnregister(Handle1);

    ZeroMemory(&Log, sizeof(Log));
    Log.LogFileName = LogFile;
    Log.ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD;
    Log.EventRecordCallback = RecordCallback;
    Processing = OpenTraceW(&Log);
    ok(Processing != INVALID_PROCESSTRACE_HANDLE, "OpenTraceW failed: %lu\n", GetLastError());
    if (Processing != INVALID_PROCESSTRACE_HANDLE)
    {
        ok(ProcessTrace(&Processing, 1, NULL, NULL) == ERROR_SUCCESS, "ProcessTrace failed\n");
        CloseTrace(Processing);
        ok(EventsSeen == 2, "%ld events of the provider in the log, expected 2\n", EventsSeen);
    }
    DeleteFileW(LogFile);
    CloseHandle(Record1.Event);
    CloseHandle(Record2.Event);
}
