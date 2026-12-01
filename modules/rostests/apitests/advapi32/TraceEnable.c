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
    ULONG Codes[64];
    volatile LONG CodeCount;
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
    if (Record->CodeCount < (LONG)ARRAYSIZE(Record->Codes))
        Record->Codes[Record->CodeCount++] = IsEnabled;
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

static BOOL
WaitCallbackWith(PCALLBACK_RECORD Record, ULONG Code, UCHAR Level, ULONGLONG Any)
{
    while (WaitForSingleObject(Record->Event, 5000) == WAIT_OBJECT_0)
    {
        if (Record->LastCode == Code && Record->LastLevel == Level && Record->LastAny == Any)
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

typedef struct _LOG_SUMMARY
{
    LONG Total;
    LONG Level4;
    LONG Level5;
    LONG Transfer;
    LONG Strings;
    BOOL TransferOk;
    BOOL StringOk;
} LOG_SUMMARY, *PLOG_SUMMARY;

static const GUID ActivityGuid = { 0xa1a1a1a1, 0, 0, { 1, 2, 3, 4, 5, 6, 7, 8 } };
static const GUID RelatedGuid = { 0xb2b2b2b2, 0, 0, { 8, 7, 6, 5, 4, 3, 2, 1 } };

static void WINAPI
SummaryCallback(PEVENT_RECORD Record)
{
    PLOG_SUMMARY Summary = Record->UserContext;
    const EVENT_DESCRIPTOR *D = &Record->EventHeader.EventDescriptor;

    if (!IsEqualGUID(&Record->EventHeader.ProviderId, &Provider1))
        return;
    Summary->Total++;
    if (D->Id == 0x1234)
    {
        Summary->Transfer++;
        Summary->TransferOk = D->Version == 3 && D->Channel == 0x10 && D->Level == 4 && D->Opcode == 5 && D->Task == 0x77 &&
            D->Keyword == 0x10 && Record->EventHeader.HeaderType == 0 &&
            (Record->EventHeader.Flags & (EVENT_HEADER_FLAG_EXTENDED_INFO | EVENT_HEADER_FLAG_CLASSIC_HEADER)) == EVENT_HEADER_FLAG_EXTENDED_INFO &&
            (Record->EventHeader.Flags & (sizeof(PVOID) == 8 ? EVENT_HEADER_FLAG_64_BIT_HEADER : EVENT_HEADER_FLAG_32_BIT_HEADER)) &&
            IsEqualGUID(&Record->EventHeader.ActivityId, &ActivityGuid) &&
            Record->ExtendedDataCount == 1 && Record->ExtendedData[0].ExtType == EVENT_HEADER_EXT_TYPE_RELATED_ACTIVITYID &&
            Record->ExtendedData[0].DataSize == sizeof(GUID) &&
            IsEqualGUID((const GUID *)(ULONG_PTR)Record->ExtendedData[0].DataPtr, &RelatedGuid) &&
            Record->UserDataLength == 10 && !memcmp(Record->UserData, "helloWorld", 10) &&
            Record->EventHeader.ProcessId == GetCurrentProcessId() && Record->EventHeader.ThreadId == GetCurrentThreadId();
    }
    else if (D->Id == 0 && (Record->EventHeader.Flags & EVENT_HEADER_FLAG_STRING_ONLY))
    {
        Summary->Strings++;
        Summary->StringOk = D->Level == 4 && D->Keyword == 0x10 && Record->UserDataLength == sizeof(L"str") &&
            !memcmp(Record->UserData, L"str", sizeof(L"str")) && Record->ExtendedDataCount == 0;
    }
    else if (D->Level == 4)
    {
        Summary->Level4++;
    }
    else if (D->Level == 5)
    {
        Summary->Level5++;
    }
}

static void
ReadLog(PCWSTR LogFile, PLOG_SUMMARY Summary)
{
    EVENT_TRACE_LOGFILEW Log;
    TRACEHANDLE Processing;

    ZeroMemory(Summary, sizeof(*Summary));
    ZeroMemory(&Log, sizeof(Log));
    Log.LogFileName = (PWSTR)LogFile;
    Log.ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD;
    Log.EventRecordCallback = SummaryCallback;
    Log.Context = Summary;
    Processing = OpenTraceW(&Log);
    ok(Processing != INVALID_PROCESSTRACE_HANDLE, "OpenTraceW(%ls) failed: %lu\n", LogFile, GetLastError());
    if (Processing == INVALID_PROCESSTRACE_HANDLE)
        return;
    ok(ProcessTrace(&Processing, 1, NULL, NULL) == ERROR_SUCCESS, "ProcessTrace failed\n");
    CloseTrace(Processing);
}

static ULONG
StartSession(PCWSTR Name, PCWSTR LogFile, SESSION_PROPERTIES *Props, TRACEHANDLE *Session)
{
    InitProperties(Props, NULL);
    ControlTraceW(0, Name, &Props->Properties, EVENT_TRACE_CONTROL_STOP);
    DeleteFileW(LogFile);
    InitProperties(Props, LogFile);
    return StartTraceW(Session, Name, &Props->Properties);
}

static void
TestSessionsAndRecords(void)
{
    static const WCHAR Names[9][32] =
    {
        L"LiberNTTraceEnable0", L"LiberNTTraceEnable1", L"LiberNTTraceEnable2", L"LiberNTTraceEnable3", L"LiberNTTraceEnable4",
        L"LiberNTTraceEnable5", L"LiberNTTraceEnable6", L"LiberNTTraceEnable7", L"LiberNTTraceEnable8",
    };
    static SESSION_PROPERTIES Props[9];
    WCHAR LogFiles[9][MAX_PATH];
    TRACEHANDLE Sessions[9] = { 0 };
    CALLBACK_RECORD Record;
    REGHANDLE Handle = 0;
    EVENT_DESCRIPTOR Level4 = { 2, 0, 0, 4, 0, 0, 0x10 };
    EVENT_DESCRIPTOR Level5 = { 3, 0, 0, 5, 0, 0, 0x20 };
    EVENT_DESCRIPTOR Transfer = { 0x1234, 3, 0x10, 4, 5, 0x77, 0x10 };
    EVENT_DATA_DESCRIPTOR Data[2];
    LOG_SUMMARY First, Second;
    ULONG Index, Status, Started = 0;

    ZeroMemory(&Record, sizeof(Record));
    Record.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    for (Index = 0; Index < 9; Index++)
    {
        GetTempPathW(MAX_PATH, LogFiles[Index]);
        lstrcatW(LogFiles[Index], Names[Index]);
        lstrcatW(LogFiles[Index], L".etl");
        Status = StartSession(Names[Index], LogFiles[Index], &Props[Index], &Sessions[Index]);
        if (Status != ERROR_SUCCESS)
            break;
        Started++;
    }
    if (Started < 9)
    {
        skip("only %lu sessions started\n", Started);
        goto cleanup;
    }

    ok(EventRegister(&Provider1, EnableCallback, &Record, &Handle) == ERROR_SUCCESS, "EventRegister failed\n");
    ok(EnableTraceEx2(Sessions[0], &Provider1, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 4, 0x10, 0, 0, NULL) == ERROR_SUCCESS,
       "enabling the first session failed\n");
    ok(WaitCallback(&Record, EVENT_CONTROL_CODE_ENABLE_PROVIDER) && Record.LastLevel == 4 && Record.LastAny == 0x10,
       "first session callback: level %u any %I64x\n", Record.LastLevel, Record.LastAny);
    ok(EnableTraceEx2(Sessions[1], &Provider1, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 5, 0x20, 0, 0, NULL) == ERROR_SUCCESS,
       "enabling the second session failed\n");
    ok(WaitCallback(&Record, EVENT_CONTROL_CODE_ENABLE_PROVIDER) && Record.LastLevel == 5 && Record.LastAny == 0x30,
       "second session callback: level %u any %I64x\n", Record.LastLevel, Record.LastAny);
    for (Index = 2; Index < 8; Index++)
        ok(EnableTraceEx2(Sessions[Index], &Provider1, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 1, 0x40, 0, 0, NULL) == ERROR_SUCCESS,
           "enabling session %lu failed\n", Index);
    Status = EnableTraceEx2(Sessions[8], &Provider1, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 1, 0x40, 0, 0, NULL);
    ok(Status == ERROR_NO_SYSTEM_RESOURCES, "a ninth session: %lu\n", Status);
    for (Index = 2; Index < 8; Index++)
        EnableTraceEx2(Sessions[Index], &Provider1, EVENT_CONTROL_CODE_DISABLE_PROVIDER, 0, 0, 0, 0, NULL);

    ok(EventProviderEnabled(Handle, 4, 0x10) && EventProviderEnabled(Handle, 5, 0x20), "both filters are not enabled\n");
    ok(EventProviderEnabled(Handle, 5, 0x10), "the combined filter does not take level 5 with keyword 0x10\n");
    ok(!EventProviderEnabled(Handle, 6, 0x10), "level 6 is enabled\n");
    ok(EventWrite(Handle, &Level4, 0, NULL) == ERROR_SUCCESS, "writing a level 4 event failed\n");
    ok(EventWrite(Handle, &Level5, 0, NULL) == ERROR_SUCCESS, "writing a level 5 event failed\n");
    Data[0].Ptr = (ULONG_PTR)"hello";
    Data[0].Size = 5;
    Data[0].Reserved = 0;
    Data[1].Ptr = (ULONG_PTR)"World";
    Data[1].Size = 5;
    Data[1].Reserved = 0;
    ok(EventWriteTransfer(Handle, &Transfer, &ActivityGuid, &RelatedGuid, 2, Data) == ERROR_SUCCESS, "EventWriteTransfer failed\n");
    ok(EventWriteString(Handle, 4, 0x10, L"str") == ERROR_SUCCESS, "EventWriteString failed\n");
    ok(EnableTraceEx2(Sessions[1], &Provider1, EVENT_CONTROL_CODE_DISABLE_PROVIDER, 0, 0, 0, 0, NULL) == ERROR_SUCCESS,
       "disabling the second session failed\n");
    ok(WaitCallbackWith(&Record, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 4, 0x10),
       "a partial disable did not report the remaining session: level %u any %I64x\n", Record.LastLevel, Record.LastAny);
    ok(EventProviderEnabled(Handle, 4, 0x10) && !EventProviderEnabled(Handle, 5, 0x20),
       "the filter after a partial disable: 4/0x10 %d 5/0x20 %d\n", EventProviderEnabled(Handle, 4, 0x10),
       EventProviderEnabled(Handle, 5, 0x20));
    EventUnregister(Handle);

cleanup:
    for (Index = 0; Index < Started; Index++)
        ControlTraceW(Sessions[Index], NULL, &Props[Index].Properties, EVENT_TRACE_CONTROL_STOP);
    if (Started == 9)
    {
        ReadLog(LogFiles[0], &First);
        ReadLog(LogFiles[1], &Second);
        ok(First.Level4 == 1 && First.Level5 == 0 && First.Transfer == 1 && First.Strings == 1,
           "first session: %ld level 4, %ld level 5, %ld transfer, %ld strings\n", First.Level4, First.Level5, First.Transfer, First.Strings);
        ok(First.TransferOk, "the transferred event did not round-trip\n");
        ok(First.StringOk, "the string event did not round-trip\n");
        ok(Second.Level4 == 0 && Second.Level5 == 1 && Second.Transfer == 0 && Second.Strings == 0,
           "second session: %ld level 4, %ld level 5, %ld transfer, %ld strings\n", Second.Level4, Second.Level5, Second.Transfer, Second.Strings);
    }
    for (Index = 0; Index < 9; Index++)
        DeleteFileW(LogFiles[Index]);
    CloseHandle(Record.Event);
}

static const GUID StreamProvider = { 0x1d6e3a4b, 0x9b2c, 0x4f11, { 0x8a, 0x77, 0x41, 0x62, 0x65, 0x72, 0x4e, 0x11 } };

#define STREAM_EVENTS_PER_PROCESSOR 200
#define STREAM_MAX_PROCESSORS 64

typedef struct _STREAM_SUMMARY
{
    LONG Total;
    LONG OutOfOrder;
    LONG WrongProcessor;
    LONG NoIndexFlag;
    LONG PerProcessor[STREAM_MAX_PROCESSORS];
    LONGLONG LastTime;
    BOOL PerProcessorStreams;
} STREAM_SUMMARY, *PSTREAM_SUMMARY;

static REGHANDLE StreamHandle;

static void WINAPI
StreamCallback(PEVENT_RECORD Record)
{
    PSTREAM_SUMMARY Summary = Record->UserContext;
    USHORT Processor = Record->BufferContext.ProcessorIndex;

    if (!IsEqualGUID(&Record->EventHeader.ProviderId, &StreamProvider))
        return;
    Summary->Total++;
    if (Record->EventHeader.TimeStamp.QuadPart < Summary->LastTime)
        Summary->OutOfOrder++;
    Summary->LastTime = Record->EventHeader.TimeStamp.QuadPart;
    if (!(Record->EventHeader.Flags & EVENT_HEADER_FLAG_PROCESSOR_INDEX))
        Summary->NoIndexFlag++;
    if (Processor < STREAM_MAX_PROCESSORS)
        Summary->PerProcessor[Processor]++;
    if (Summary->PerProcessorStreams ? Processor != Record->EventHeader.EventDescriptor.Id : Processor != 0)
        Summary->WrongProcessor++;
}

static DWORD WINAPI
StreamWriter(PVOID Parameter)
{
    EVENT_DESCRIPTOR Descriptor = { 0, 0, 0, 4, 0, 0, 0 };
    ULONG Processor = (ULONG)(ULONG_PTR)Parameter;
    ULONG Index;

    Descriptor.Id = (USHORT)Processor;
    if (!SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << Processor))
        return 1;
    if (GetCurrentProcessorNumber() != Processor)
        return 2;
    for (Index = 0; Index < STREAM_EVENTS_PER_PROCESSOR; Index++)
    {
        if (EventWrite(StreamHandle, &Descriptor, 0, NULL) != ERROR_SUCCESS)
            return 3;
    }
    return 0;
}

static void
CheckLogBuffers(PCWSTR LogFile, ULONG Processors, BOOL PerProcessorStreams)
{
    HANDLE File;
    PUCHAR Data;
    DWORD Size, Read, BufferSize, Count, Index;
    ULONG HeaderFlag, LastFlag, MiddleFlags = 0, Stamps = 0, BadStamps = 0, Expected;

    File = CreateFileW(LogFile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "opening %ls failed: %lu\n", LogFile, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Size = GetFileSize(File, NULL);
    Data = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(Data && ReadFile(File, Data, Size, &Read, NULL) && Read == Size, "reading %ls failed\n", LogFile);
    CloseHandle(File);
    if (!Data)
        return;

    BufferSize = *(PULONG)Data;
    Count = BufferSize ? Size / BufferSize : 0;
    ok(BufferSize == 4096 && Count >= 3 && Count * BufferSize == Size, "%lu bytes in buffers of %lu\n", Size, BufferSize);
    if (Count >= 3)
    {
        HeaderFlag = *(PUSHORT)(Data + 0x34);
        LastFlag = *(PUSHORT)(Data + (Count - 1) * BufferSize + 0x34);
        for (Index = 1; Index < Count; Index++)
        {
            PUCHAR Buffer = Data + Index * BufferSize;
            USHORT Processor = *(PUSHORT)(Buffer + 0x28);

            if (Index + 1 < Count)
                MiddleFlags |= *(PUSHORT)(Buffer + 0x34);
            if (Processor >= (PerProcessorStreams ? Processors : 1))
                BadStamps++;
            else
                Stamps |= 1UL << Processor;
            ok(*(PUSHORT)(Buffer + 0x36) == 0, "buffer %lu has type %u\n", Index, *(PUSHORT)(Buffer + 0x36));
        }
        ok(*(PUSHORT)(Data + 0x28) == 0 && *(PUSHORT)(Data + 0x36) == 4, "header buffer: processor %u type %u\n",
           *(PUSHORT)(Data + 0x28), *(PUSHORT)(Data + 0x36));
        ok(HeaderFlag == 0x21, "header buffer flags 0x%lx\n", HeaderFlag);
        ok(LastFlag == 0x21, "last buffer flags 0x%lx\n", LastFlag);
        ok(MiddleFlags == 0x20, "full buffer flags 0x%lx\n", MiddleFlags);
        ok(BadStamps == 0, "%lu buffers stamped with a processor out of range\n", BadStamps);
        Expected = PerProcessorStreams && Processors < 32 ? (1UL << Processors) - 1 : 1;
        ok(Stamps == Expected, "buffers carry processors 0x%lx\n", Stamps);
    }
    HeapFree(GetProcessHeap(), 0, Data);
}

static void
TestStreams(ULONG Mode, PCWSTR Name)
{
    typedef ULONG (WINAPI *PTRACE_QUERY_INFORMATION)(TRACEHANDLE, TRACE_QUERY_INFO_CLASS, PVOID, ULONG, PULONG);
    PTRACE_QUERY_INFORMATION Query;
    static SESSION_PROPERTIES Props;
    STREAM_SUMMARY Summary;
    EVENT_TRACE_LOGFILEW Log;
    TRACEHANDLE Session = 0, Processing;
    HANDLE Threads[STREAM_MAX_PROCESSORS];
    WCHAR LogFile[MAX_PATH];
    SYSTEM_INFO Info;
    BOOL PerProcessor = !(Mode & EVENT_TRACE_NO_PER_PROCESSOR_BUFFERING);
    ULONG Processors, Index, Status, Streams = 0, Length = 0, Started = 0;
    DWORD ExitCode;

    Query = (PTRACE_QUERY_INFORMATION)GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "TraceQueryInformation");
    GetSystemInfo(&Info);
    Processors = min(Info.dwNumberOfProcessors, STREAM_MAX_PROCESSORS);
    GetTempPathW(MAX_PATH, LogFile);
    lstrcatW(LogFile, Name);
    lstrcatW(LogFile, L".etl");

    InitProperties(&Props, NULL);
    ControlTraceW(0, Name, &Props.Properties, EVENT_TRACE_CONTROL_STOP);
    DeleteFileW(LogFile);
    InitProperties(&Props, LogFile);
    Props.Properties.LogFileMode |= Mode;
    Props.Properties.BufferSize = 4;
    Status = StartTraceW(&Session, Name, &Props.Properties);
    ok(Status == ERROR_SUCCESS, "StartTraceW(%ls) failed: %lu\n", Name, Status);
    if (Status != ERROR_SUCCESS)
        return;
    ok(Props.Properties.MinimumBuffers == (PerProcessor ? 2 * Info.dwNumberOfProcessors : 2),
       "%lu minimum buffers for %lu processors\n", Props.Properties.MinimumBuffers, Info.dwNumberOfProcessors);
    ok(Props.Properties.MaximumBuffers == Props.Properties.MinimumBuffers + 22,
       "%lu maximum buffers for %lu minimum\n", Props.Properties.MaximumBuffers, Props.Properties.MinimumBuffers);
    ok(Query != NULL, "TraceQueryInformation is missing\n");
    if (Query)
    {
        Status = Query(Session, TraceStreamCount, &Streams, sizeof(Streams), &Length);
        ok(Status == ERROR_SUCCESS && Length == sizeof(Streams), "TraceStreamCount: %lu, length %lu\n", Status, Length);
        ok(Streams == (PerProcessor ? Info.dwNumberOfProcessors : 1), "%lu streams for %lu processors\n", Streams,
           Info.dwNumberOfProcessors);
    }

    ok(EventRegister(&StreamProvider, NULL, NULL, &StreamHandle) == ERROR_SUCCESS, "EventRegister failed\n");
    ok(EnableTraceEx2(Session, &StreamProvider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 5, 0, 0, 0, NULL) == ERROR_SUCCESS,
       "enabling the stream provider failed\n");
    for (Index = 0; Index < Processors; Index++)
    {
        Threads[Index] = CreateThread(NULL, 0, StreamWriter, (PVOID)(ULONG_PTR)Index, 0, NULL);
        if (!Threads[Index])
            break;
        Started++;
    }
    ok(Started == Processors, "%lu of %lu writers started\n", Started, Processors);
    for (Index = 0; Index < Started; Index++)
    {
        WaitForSingleObject(Threads[Index], INFINITE);
        ok(GetExitCodeThread(Threads[Index], &ExitCode) && ExitCode == 0, "writer %lu exited with %lu\n", Index, ExitCode);
        CloseHandle(Threads[Index]);
    }
    EventUnregister(StreamHandle);
    Status = ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_STOP);
    ok(Status == ERROR_SUCCESS && Props.Properties.EventsLost == 0, "stopping: %lu, %lu events lost\n", Status,
       Props.Properties.EventsLost);

    CheckLogBuffers(LogFile, Processors, PerProcessor);

    ZeroMemory(&Summary, sizeof(Summary));
    Summary.PerProcessorStreams = PerProcessor;
    ZeroMemory(&Log, sizeof(Log));
    Log.LogFileName = LogFile;
    Log.ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD;
    Log.EventRecordCallback = StreamCallback;
    Log.Context = &Summary;
    Processing = OpenTraceW(&Log);
    ok(Processing != INVALID_PROCESSTRACE_HANDLE, "OpenTraceW failed: %lu\n", GetLastError());
    if (Processing != INVALID_PROCESSTRACE_HANDLE)
    {
        ok(Log.LogfileHeader.NumberOfProcessors == (PerProcessor ? Info.dwNumberOfProcessors : 1),
           "the log header names %lu processors\n", Log.LogfileHeader.NumberOfProcessors);
        ok(ProcessTrace(&Processing, 1, NULL, NULL) == ERROR_SUCCESS, "ProcessTrace failed\n");
        CloseTrace(Processing);
    }
    ok(Summary.Total == (LONG)(Started * STREAM_EVENTS_PER_PROCESSOR), "%ld events read back\n", Summary.Total);
    ok(Summary.OutOfOrder == 0, "%ld events out of time order\n", Summary.OutOfOrder);
    ok(Summary.NoIndexFlag == 0, "%ld events without the processor index flag\n", Summary.NoIndexFlag);
    ok(Summary.WrongProcessor == 0, "%ld events attributed to the wrong processor\n", Summary.WrongProcessor);
    for (Index = 0; Index < Processors; Index++)
    {
        LONG Expected = PerProcessor ? STREAM_EVENTS_PER_PROCESSOR : (Index == 0 ? (LONG)(Started * STREAM_EVENTS_PER_PROCESSOR) : 0);

        ok(Summary.PerProcessor[Index] == Expected, "processor %lu: %ld events\n", Index, Summary.PerProcessor[Index]);
    }
    DeleteFileW(LogFile);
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

    TestSessionsAndRecords();
    TestStreams(0, L"LiberNTTraceStreams");
    TestStreams(EVENT_TRACE_NO_PER_PROCESSOR_BUFFERING, L"LiberNTTraceOneStream");
}
