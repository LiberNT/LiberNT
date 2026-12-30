/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     EtwWrite from raised IRQL reaches a real-time session, user-mode part
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <wmistr.h>
#include <evntrace.h>
#include <evntcons.h>

#include "EtwWriteIrql.h"

#define KMT_ETW_IRQL_SESSION L"KmtEtwWriteIrql"
#define KMT_ETW_IRQL_MARKER_TRIES 50

static const GUID KmtEtwIrqlMarkerGuid = { 0x5e0d7c42, 0x91a3, 0x4b6f, { 0xb2, 0x18, 0x3d, 0x64, 0xa9, 0x0e, 0x57, 0xc1 } };

typedef struct _KMT_ETW_IRQL_PROPERTIES
{
    EVENT_TRACE_PROPERTIES Properties;
    WCHAR Name[64];
} KMT_ETW_IRQL_PROPERTIES, *PKMT_ETW_IRQL_PROPERTIES;

static volatile LONG DispatchEvents;
static volatile LONG HighEvents;
static volatile LONG BadPayloads;
static HANDLE MarkerSeen;

static
VOID
WINAPI
KmtEtwIrqlOnEvent(
    _In_ PEVENT_RECORD Record)
{
    const ULONG *Payload = Record->UserData;

    if (IsEqualGUID(&Record->EventHeader.ProviderId, &KmtEtwIrqlMarkerGuid))
    {
        SetEvent(MarkerSeen);
        return;
    }
    if (!IsEqualGUID(&Record->EventHeader.ProviderId, &KmtEtwIrqlProviderGuid))
        return;
    if (Record->UserDataLength != 2 * sizeof(ULONG) ||
        Payload[0] != KMT_ETW_IRQL_PAYLOAD0 ||
        Payload[1] != KMT_ETW_IRQL_PAYLOAD1)
    {
        InterlockedIncrement(&BadPayloads);
    }
    if (Record->EventHeader.EventDescriptor.Id == KMT_ETW_IRQL_DISPATCH_EVENT)
        InterlockedIncrement(&DispatchEvents);
    else if (Record->EventHeader.EventDescriptor.Id == KMT_ETW_IRQL_HIGH_EVENT)
        InterlockedIncrement(&HighEvents);
}

static
DWORD
WINAPI
KmtEtwIrqlConsume(
    _In_ PVOID Parameter)
{
    return ProcessTrace((PTRACEHANDLE)Parameter, 1, NULL, NULL);
}

static
VOID
KmtEtwIrqlInitProperties(
    _Out_ PKMT_ETW_IRQL_PROPERTIES Buffer)
{
    ZeroMemory(Buffer, sizeof(*Buffer));
    Buffer->Properties.Wnode.BufferSize = sizeof(*Buffer);
    Buffer->Properties.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    Buffer->Properties.Wnode.ClientContext = 1;
    Buffer->Properties.LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
    Buffer->Properties.LoggerNameOffset = FIELD_OFFSET(KMT_ETW_IRQL_PROPERTIES, Name);
}

/* A real-time consumer only receives what is logged once ProcessTrace has attached it to the session */
static
BOOL
KmtEtwIrqlWaitForConsumer(
    _In_ TRACEHANDLE Session)
{
    KMT_ETW_IRQL_PROPERTIES Buffer;
    EVENT_DESCRIPTOR Descriptor;
    REGHANDLE Marker = 0;
    ULONG Try;
    BOOL Seen = FALSE;

    if (EventRegister(&KmtEtwIrqlMarkerGuid, NULL, NULL, &Marker) != ERROR_SUCCESS)
        return FALSE;
    if (EnableTraceEx2(Session, &KmtEtwIrqlMarkerGuid, EVENT_CONTROL_CODE_ENABLE_PROVIDER,
                       TRACE_LEVEL_VERBOSE, 0, 0, 0, NULL) == ERROR_SUCCESS)
    {
        ZeroMemory(&Descriptor, sizeof(Descriptor));
        Descriptor.Level = TRACE_LEVEL_INFORMATION;
        for (Try = 0; !Seen && Try < KMT_ETW_IRQL_MARKER_TRIES; Try++)
        {
            EventWrite(Marker, &Descriptor, 0, NULL);
            KmtEtwIrqlInitProperties(&Buffer);
            ControlTraceW(Session, NULL, &Buffer.Properties, EVENT_TRACE_CONTROL_FLUSH);
            Seen = WaitForSingleObject(MarkerSeen, 100) == WAIT_OBJECT_0;
        }
        EnableTraceEx2(Session, &KmtEtwIrqlMarkerGuid, EVENT_CONTROL_CODE_DISABLE_PROVIDER, 0, 0, 0, 0, NULL);
    }
    EventUnregister(Marker);
    return Seen;
}

START_TEST(EtwWriteIrql)
{
    KMT_ETW_IRQL_PROPERTIES Buffer;
    EVENT_TRACE_LOGFILEW LogFile;
    TRACEHANDLE Session = 0, Consumer;
    HANDLE Thread;
    ULONG Error;

    KmtEtwIrqlInitProperties(&Buffer);
    ControlTraceW(0, KMT_ETW_IRQL_SESSION, &Buffer.Properties, EVENT_TRACE_CONTROL_STOP);

    KmtEtwIrqlInitProperties(&Buffer);
    Error = StartTraceW(&Session, KMT_ETW_IRQL_SESSION, &Buffer.Properties);
    ok_eq_ulong(Error, (ULONG)ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
        return;

    Error = EnableTraceEx2(Session, &KmtEtwIrqlProviderGuid, EVENT_CONTROL_CODE_ENABLE_PROVIDER,
                           TRACE_LEVEL_VERBOSE, 0, 0, 0, NULL);
    ok_eq_ulong(Error, (ULONG)ERROR_SUCCESS);

    ZeroMemory(&LogFile, sizeof(LogFile));
    LogFile.LoggerName = KMT_ETW_IRQL_SESSION;
    LogFile.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    LogFile.EventRecordCallback = KmtEtwIrqlOnEvent;
    Consumer = OpenTraceW(&LogFile);
    ok(Consumer != INVALID_PROCESSTRACE_HANDLE, "OpenTraceW failed: %lu\n", GetLastError());
    MarkerSeen = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(MarkerSeen != NULL, "CreateEventW failed: %lu\n", GetLastError());
    Thread = (Consumer != INVALID_PROCESSTRACE_HANDLE && MarkerSeen != NULL) ?
             CreateThread(NULL, 0, KmtEtwIrqlConsume, &Consumer, 0, NULL) : NULL;
    ok(Thread != NULL && KmtEtwIrqlWaitForConsumer(Session), "the consumer did not attach to the session\n");

    KmtRunKernelTest("EtwWriteIrqlKM");

    KmtEtwIrqlInitProperties(&Buffer);
    Error = ControlTraceW(Session, NULL, &Buffer.Properties, EVENT_TRACE_CONTROL_STOP);
    ok_eq_ulong(Error, (ULONG)ERROR_SUCCESS);
    ok_eq_ulong(Buffer.Properties.EventsLost, 0UL);

    if (Thread != NULL)
    {
        ok_eq_ulong(WaitForSingleObject(Thread, 5000), (ULONG)WAIT_OBJECT_0);
        CloseHandle(Thread);
    }
    if (Consumer != INVALID_PROCESSTRACE_HANDLE)
        CloseTrace(Consumer);
    if (MarkerSeen != NULL)
        CloseHandle(MarkerSeen);

    /* Both events arrive whole, the one written at HIGH_LEVEL included */
    ok_eq_long(DispatchEvents, 1L);
    ok_eq_long(HighEvents, 1L);
    ok_eq_long(BadPayloads, 0L);
}
