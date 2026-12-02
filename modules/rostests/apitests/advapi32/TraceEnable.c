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
    ok(EnableTraceEx2(Session, &StreamProvider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 5, 0, 0, 10000, NULL) == ERROR_SUCCESS,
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

static const GUID RealTimeProvider = { 0x1d6e3a4b, 0x9b2c, 0x4f11, { 0x8a, 0x77, 0x41, 0x62, 0x65, 0x72, 0x4e, 0x12 } };

typedef struct _RT_CONSUMER
{
    EVENT_TRACE_LOGFILEW Log;
    TRACEHANDLE Handle;
    HANDLE Seen;
    HANDLE Thread;
    ULONG Result;
    LONG Count;
    LONG Ids[8];
    LONG Buffers;
    LONG BadRecords;
    USHORT LoggerId;
    LONGLONG Earliest;
    LONGLONG Latest;
} RT_CONSUMER, *PRT_CONSUMER;

static REGHANDLE RealTimeHandle;

static void WINAPI
RealTimeCallback(PEVENT_RECORD Record)
{
    PRT_CONSUMER Consumer = Record->UserContext;
    FILETIME Now;
    LONGLONG Time = Record->EventHeader.TimeStamp.QuadPart;

    if (!IsEqualGUID(&Record->EventHeader.ProviderId, &RealTimeProvider))
        return;
    GetSystemTimeAsFileTime(&Now);
    Consumer->Count++;
    if (Record->EventHeader.EventDescriptor.Id < ARRAYSIZE(Consumer->Ids))
        Consumer->Ids[Record->EventHeader.EventDescriptor.Id]++;
    if (Record->EventHeader.Size != sizeof(EVENT_HEADER) + 16 ||
        Record->UserDataLength != 16 || Record->BufferContext.LoggerId != Consumer->LoggerId ||
        (Record->EventHeader.Flags & EVENT_HEADER_FLAG_PROCESSOR_INDEX) == 0 ||
        (Record->EventHeader.Flags & (sizeof(PVOID) == 8 ? EVENT_HEADER_FLAG_64_BIT_HEADER : EVENT_HEADER_FLAG_32_BIT_HEADER)) == 0 ||
        Time < Consumer->Earliest - 10000000 || Time > (((LONGLONG)Now.dwHighDateTime << 32) | Now.dwLowDateTime) + 10000000)
    {
        Consumer->BadRecords++;
    }
    if (Record->EventHeader.EventDescriptor.Id == 7)
        SetEvent(Consumer->Seen);
}

static ULONG WINAPI
RealTimeBufferCallback(PEVENT_TRACE_LOGFILEW Log)
{
    PRT_CONSUMER Consumer = Log->Context;

    Consumer->Buffers++;
    return TRUE;
}

static DWORD WINAPI
RealTimeProcess(PVOID Parameter)
{
    PRT_CONSUMER Consumer = Parameter;

    Consumer->Result = ProcessTrace(&Consumer->Handle, 1, NULL, NULL);
    return 0;
}

static void
RealTimeWrite(USHORT Id, ULONG Count)
{
    EVENT_DESCRIPTOR Descriptor = { 0, 0, 0, 4, 0, 0, 0 };
    EVENT_DATA_DESCRIPTOR Data;
    BYTE Payload[16] = { 1, 2, 3 };
    ULONG Index;

    Descriptor.Id = Id;
    EventDataDescCreate(&Data, Payload, sizeof(Payload));
    for (Index = 0; Index < Count; Index++)
        ok(EventWrite(RealTimeHandle, &Descriptor, 1, &Data) == ERROR_SUCCESS, "EventWrite %u failed\n", Id);
}

static void
RealTimeOpen(PRT_CONSUMER Consumer, PCWSTR Name, USHORT LoggerId)
{
    FILETIME Now;

    ZeroMemory(Consumer, sizeof(*Consumer));
    Consumer->Seen = CreateEventW(NULL, TRUE, FALSE, NULL);
    Consumer->LoggerId = LoggerId;
    GetSystemTimeAsFileTime(&Now);
    Consumer->Earliest = ((LONGLONG)Now.dwHighDateTime << 32) | Now.dwLowDateTime;
    Consumer->Log.LoggerName = (PWSTR)Name;
    Consumer->Log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    Consumer->Log.EventRecordCallback = RealTimeCallback;
    Consumer->Log.BufferCallback = RealTimeBufferCallback;
    Consumer->Log.Context = Consumer;
    Consumer->Handle = OpenTraceW(&Consumer->Log);
    ok(Consumer->Handle != INVALID_PROCESSTRACE_HANDLE, "OpenTraceW(%ls) failed: %lu\n", Name, GetLastError());
}

static ULONG
RealTimeStart(PCWSTR Name, ULONG Mode, PCWSTR LogFile, SESSION_PROPERTIES *Props, TRACEHANDLE *Session)
{
    ULONG Status;

    InitProperties(Props, NULL);
    ControlTraceW(0, Name, &Props->Properties, EVENT_TRACE_CONTROL_STOP);
    InitProperties(Props, LogFile);
    Props->Properties.LogFileMode = Mode;
    Props->Properties.BufferSize = 4;
    Status = StartTraceW(Session, Name, &Props->Properties);
    ok(Status == ERROR_SUCCESS, "StartTraceW(%ls) failed: %lu\n", Name, Status);
    if (Status == ERROR_SUCCESS)
        ok(EnableTraceEx2(*Session, &RealTimeProvider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 5, 0, 0, 10000, NULL) == ERROR_SUCCESS,
           "enabling the real-time provider failed\n");
    return Status;
}

static void
TestRealTime(void)
{
    static SESSION_PROPERTIES Props, Props2;
    RT_CONSUMER First, Second, Missing;
    TRACEHANDLE Session = 0, Session2 = 0;
    WCHAR LogFile[MAX_PATH];
    SYSTEM_INFO Info;
    USHORT LoggerId;
    ULONG Status;

    GetSystemInfo(&Info);
    ok(EventRegister(&RealTimeProvider, NULL, NULL, &RealTimeHandle) == ERROR_SUCCESS, "EventRegister failed\n");

    RealTimeOpen(&Missing, L"LiberNTTraceRtMissing", 0);
    ok(Missing.Log.LogfileHeader.BufferSize == 0 && Missing.Log.LogfileHeader.LogFileMode == 0 &&
       Missing.Log.LogfileHeader.NumberOfProcessors == 0, "a missing session filled the header\n");
    if (Missing.Handle != INVALID_PROCESSTRACE_HANDLE)
    {
        Status = ProcessTrace(&Missing.Handle, 1, NULL, NULL);
        ok(Status == ERROR_WMI_INSTANCE_NOT_FOUND, "ProcessTrace on a missing session: %lu\n", Status);
        ok(CloseTrace(Missing.Handle) == ERROR_SUCCESS, "CloseTrace failed\n");
    }
    CloseHandle(Missing.Seen);

    GetTempPathW(MAX_PATH, LogFile);
    lstrcatW(LogFile, L"LiberNTTraceRtFile.etl");
    DeleteFileW(LogFile);
    if (RealTimeStart(L"LiberNTTraceRtFile", EVENT_TRACE_FILE_MODE_SEQUENTIAL, LogFile, &Props2, &Session2) == ERROR_SUCCESS)
    {
        RealTimeOpen(&Missing, L"LiberNTTraceRtFile", 0);
        ok(Missing.Log.LogfileHeader.BufferSize == 4096, "file session buffer size %lu\n", Missing.Log.LogfileHeader.BufferSize);
        ok((Missing.Log.LogfileHeader.LogFileMode & (EVENT_TRACE_FILE_MODE_SEQUENTIAL | EVENT_TRACE_REAL_TIME_MODE)) ==
           EVENT_TRACE_FILE_MODE_SEQUENTIAL, "file session mode 0x%lx\n", Missing.Log.LogfileHeader.LogFileMode);
        ok(Missing.Log.LogfileHeader.NumberOfProcessors == 0, "file session names %lu processors\n",
           Missing.Log.LogfileHeader.NumberOfProcessors);
        if (Missing.Handle != INVALID_PROCESSTRACE_HANDLE)
        {
            Status = ProcessTrace(&Missing.Handle, 1, NULL, NULL);
            ok(Status == ERROR_WMI_INSTANCE_NOT_FOUND, "ProcessTrace on a file session: %lu\n", Status);
            CloseTrace(Missing.Handle);
        }
        CloseHandle(Missing.Seen);
        ControlTraceW(Session2, NULL, &Props2.Properties, EVENT_TRACE_CONTROL_STOP);
    }
    DeleteFileW(LogFile);

    if (RealTimeStart(L"LiberNTTraceRt", EVENT_TRACE_REAL_TIME_MODE, NULL, &Props, &Session) != ERROR_SUCCESS)
        goto done;
    LoggerId = (USHORT)Session;
    ok(Props.Properties.FlushTimer == 1, "real-time flush timer %lu\n", Props.Properties.FlushTimer);

    RealTimeWrite(0, 5);
    ok(ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_FLUSH) == ERROR_SUCCESS, "flush failed\n");
    ok(ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_QUERY) == ERROR_SUCCESS, "query failed\n");
    ok(Props.Properties.RealTimeBuffersLost == 0 && Props.Properties.BuffersWritten == 0,
       "without a consumer: %lu written, %lu lost\n", Props.Properties.BuffersWritten, Props.Properties.RealTimeBuffersLost);

    RealTimeOpen(&First, L"LiberNTTraceRt", LoggerId);
    ok(First.Log.LogfileHeader.BufferSize == 4096, "buffer size %lu\n", First.Log.LogfileHeader.BufferSize);
    ok((First.Log.LogfileHeader.LogFileMode & (EVENT_TRACE_FILE_MODE_SEQUENTIAL | EVENT_TRACE_REAL_TIME_MODE)) ==
       EVENT_TRACE_REAL_TIME_MODE, "mode 0x%lx\n", First.Log.LogfileHeader.LogFileMode);
    ok(First.Log.LogfileHeader.NumberOfProcessors == Info.dwNumberOfProcessors, "%lu processors\n",
       First.Log.LogfileHeader.NumberOfProcessors);
    ZeroMemory(&Second, sizeof(Second));
    Second.Handle = INVALID_PROCESSTRACE_HANDLE;
    if (First.Handle == INVALID_PROCESSTRACE_HANDLE)
        goto stop;

    RealTimeWrite(1, 7);
    ok(ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_FLUSH) == ERROR_SUCCESS, "flush failed\n");
    First.Thread = CreateThread(NULL, 0, RealTimeProcess, &First, 0, NULL);
    RealTimeWrite(2, 11);
    RealTimeWrite(7, 1);
    ok(ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_FLUSH) == ERROR_SUCCESS, "flush failed\n");
    ok(WaitForSingleObject(First.Seen, 10000) == WAIT_OBJECT_0, "the first consumer saw no events\n");
    RealTimeOpen(&Second, L"LiberNTTraceRt", LoggerId);
    if (Second.Handle != INVALID_PROCESSTRACE_HANDLE)
        Second.Thread = CreateThread(NULL, 0, RealTimeProcess, &Second, 0, NULL);
    RealTimeWrite(3, 13);

stop:
    Status = ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_STOP);
    ok(Status == ERROR_SUCCESS, "stopping the real-time session: %lu\n", Status);
    ok(Props.Properties.BuffersWritten != 0 && Props.Properties.RealTimeBuffersLost == 0 && Props.Properties.EventsLost == 0,
       "after the stop: %lu written, %lu buffers lost, %lu events lost\n", Props.Properties.BuffersWritten,
       Props.Properties.RealTimeBuffersLost, Props.Properties.EventsLost);
    if (First.Thread)
    {
        WaitForSingleObject(First.Thread, INFINITE);
        CloseHandle(First.Thread);
        ok(First.Result == ERROR_SUCCESS, "ProcessTrace returned %lu after the stop\n", First.Result);
        ok(First.Ids[0] == 5 && First.Ids[1] == 7 && First.Ids[2] == 11 && First.Ids[3] == 13 && First.Ids[7] == 1 &&
           First.Count == 37, "first consumer: %ld events, %ld/%ld/%ld/%ld/%ld\n", First.Count, First.Ids[0], First.Ids[1],
           First.Ids[2], First.Ids[3], First.Ids[7]);
        ok(First.BadRecords == 0, "%ld records with wrong fields\n", First.BadRecords);
        ok(First.Buffers != 0 && First.Log.BuffersRead == 0, "%ld buffer callbacks, %lu buffers read\n", First.Buffers,
           First.Log.BuffersRead);
    }
    if (Second.Thread)
    {
        WaitForSingleObject(Second.Thread, INFINITE);
        CloseHandle(Second.Thread);
        ok(Second.Ids[0] == 0 && Second.Ids[1] == 0 && Second.Ids[2] == 0 && Second.Ids[7] == 0,
           "the second consumer got events from before it opened: %ld/%ld/%ld/%ld\n", Second.Ids[0], Second.Ids[1],
           Second.Ids[2], Second.Ids[7]);
        ok(Second.BadRecords == 0, "%ld records with wrong fields\n", Second.BadRecords);
    }
    if (First.Handle != INVALID_PROCESSTRACE_HANDLE)
    {
        ok(CloseTrace(First.Handle) == ERROR_SUCCESS, "CloseTrace failed\n");
        ok(CloseTrace(First.Handle) == ERROR_INVALID_HANDLE, "a second CloseTrace succeeded\n");
    }
    if (Second.Handle != INVALID_PROCESSTRACE_HANDLE)
        CloseTrace(Second.Handle);
    CloseHandle(First.Seen);
    if (Second.Seen)
        CloseHandle(Second.Seen);

    if (RealTimeStart(L"LiberNTTraceRt2", EVENT_TRACE_REAL_TIME_MODE, NULL, &Props2, &Session2) == ERROR_SUCCESS)
    {
        RealTimeOpen(&First, L"LiberNTTraceRt2", (USHORT)Session2);
        if (First.Handle != INVALID_PROCESSTRACE_HANDLE)
        {
            First.Thread = CreateThread(NULL, 0, RealTimeProcess, &First, 0, NULL);
            RealTimeWrite(7, 1);
            ControlTraceW(Session2, NULL, &Props2.Properties, EVENT_TRACE_CONTROL_FLUSH);
            ok(WaitForSingleObject(First.Seen, 10000) == WAIT_OBJECT_0, "the consumer saw no events\n");
            Status = CloseTrace(First.Handle);
            ok(Status == ERROR_CTX_CLOSE_PENDING, "CloseTrace while processing: %lu\n", Status);
            WaitForSingleObject(First.Thread, INFINITE);
            CloseHandle(First.Thread);
            ok(First.Result == ERROR_SUCCESS && First.Count == 1, "ProcessTrace after a close: %lu, %ld events\n",
               First.Result, First.Count);
            RealTimeWrite(4, 3);
            ControlTraceW(Session2, NULL, &Props2.Properties, EVENT_TRACE_CONTROL_FLUSH);
            ok(ControlTraceW(Session2, NULL, &Props2.Properties, EVENT_TRACE_CONTROL_QUERY) == ERROR_SUCCESS, "query failed\n");
            ok(Props2.Properties.BuffersWritten == 1, "%lu buffers written after the consumer left\n",
               Props2.Properties.BuffersWritten);
            ok(CloseTrace(First.Handle) == ERROR_INVALID_HANDLE, "CloseTrace after the close succeeded\n");
        }
        CloseHandle(First.Seen);
        ControlTraceW(Session2, NULL, &Props2.Properties, EVENT_TRACE_CONTROL_STOP);
    }

done:
    EventUnregister(RealTimeHandle);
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

static const GUID CaptureListed = { 0x1d6e3a4b, 0x9b2c, 0x4f11, { 0x8a, 0x77, 0x41, 0x62, 0x65, 0x72, 0x4e, 0x13 } };
static const GUID CaptureIdle = { 0x1d6e3a4b, 0x9b2c, 0x4f11, { 0x8a, 0x77, 0x41, 0x62, 0x65, 0x72, 0x4e, 0x14 } };
static const GUID CaptureUnlisted = { 0x1d6e3a4b, 0x9b2c, 0x4f11, { 0x8a, 0x77, 0x41, 0x62, 0x65, 0x72, 0x4e, 0x15 } };

static LONG
CountCodes(PCALLBACK_RECORD Record, ULONG Code)
{
    LONG Index, Count = 0;

    for (Index = 0; Index < Record->CodeCount; Index++)
    {
        if (Record->Codes[Index] == Code)
            Count++;
    }
    return Count;
}

static void
TestPeriodicCapture(void)
{
    struct
    {
        TRACE_PERIODIC_CAPTURE_STATE_INFO Info;
        GUID Providers[2];
    } List;
    CALLBACK_RECORD Listed, Idle, Unlisted;
    SESSION_PROPERTIES Props;
    TRACEHANDLE Session = 0;
    REGHANDLE ListedHandle = 0, IdleHandle = 0, UnlistedHandle = 0;
    WCHAR LogFile[MAX_PATH];
    DWORD Start, Elapsed;
    ULONG Status;

    ZeroMemory(&Listed, sizeof(Listed));
    ZeroMemory(&Idle, sizeof(Idle));
    ZeroMemory(&Unlisted, sizeof(Unlisted));
    Listed.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Idle.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    Unlisted.Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    GetTempPathW(ARRAYSIZE(LogFile), LogFile);
    lstrcatW(LogFile, L"LiberNTTraceCapture.etl");

    Status = StartSession(L"LiberNTTraceCapture", LogFile, &Props, &Session);
    if (Status != ERROR_SUCCESS)
    {
        skip("StartTraceW failed: %lu\n", Status);
        goto done;
    }
    ok(EventRegister(&CaptureListed, EnableCallback, &Listed, &ListedHandle) == ERROR_SUCCESS, "EventRegister failed\n");
    ok(EventRegister(&CaptureIdle, EnableCallback, &Idle, &IdleHandle) == ERROR_SUCCESS, "EventRegister failed\n");
    ok(EventRegister(&CaptureUnlisted, EnableCallback, &Unlisted, &UnlistedHandle) == ERROR_SUCCESS, "EventRegister failed\n");

    Status = EnableTraceEx2(Session, &CaptureListed, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 4, 0x10, 0x10, 0, NULL);
    ok(Status == ERROR_SUCCESS && WaitCallback(&Listed, EVENT_CONTROL_CODE_ENABLE_PROVIDER), "enabling the listed provider: %lu\n", Status);
    Status = EnableTraceEx2(Session, &CaptureUnlisted, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 5, 0x20, 0, 0, NULL);
    ok(Status == ERROR_SUCCESS && WaitCallback(&Unlisted, EVENT_CONTROL_CODE_ENABLE_PROVIDER), "enabling the unlisted provider: %lu\n", Status);

    ZeroMemory(&List, sizeof(List));
    List.Info.CaptureStateFrequencyInSeconds = 5;
    List.Info.ProviderCount = 2;
    List.Providers[0] = CaptureListed;
    List.Providers[1] = CaptureIdle;
    Start = GetTickCount();
    Status = TraceSetInformation(Session, TracePeriodicCaptureStateListInfo, &List, sizeof(List));
    ok(Status == ERROR_SUCCESS, "setting the capture list: %lu\n", Status);

    ok(WaitForSingleObject(Listed.Event, 10000) == WAIT_OBJECT_0, "no periodic capture within 10 s\n");
    Elapsed = GetTickCount() - Start;
    ok(Listed.LastCode == EVENT_CONTROL_CODE_CAPTURE_STATE, "the first periodic callback has code %lu\n", Listed.LastCode);
    ok(Elapsed >= 4900, "the first periodic capture came after %lu ms\n", Elapsed);
    ok(Listed.LastLevel == 4 && Listed.LastAny == 0x10 && Listed.LastAll == 0x10 && Listed.SourceIdPresent,
       "periodic capture level %u any %I64x all %I64x source %d\n", Listed.LastLevel, Listed.LastAny, Listed.LastAll,
       Listed.SourceIdPresent);
    ok(EventProviderEnabled(ListedHandle, 4, 0x10), "the periodic capture disabled the provider\n");

    ok(WaitForSingleObject(Listed.Event, 10000) == WAIT_OBJECT_0, "no second periodic capture within 10 s\n");
    Elapsed = GetTickCount() - Start;
    ok(Listed.LastCode == EVENT_CONTROL_CODE_CAPTURE_STATE, "the second periodic callback has code %lu\n", Listed.LastCode);
    ok(Elapsed >= 9900, "the second periodic capture came after %lu ms\n", Elapsed);
    ok(CountCodes(&Listed, EVENT_CONTROL_CODE_CAPTURE_STATE) == 2, "%ld periodic captures, expected 2\n",
       CountCodes(&Listed, EVENT_CONTROL_CODE_CAPTURE_STATE));
    ok(Idle.CodeCount == 0, "a listed provider the session does not enable got %ld callbacks\n", Idle.CodeCount);
    ok(CountCodes(&Unlisted, EVENT_CONTROL_CODE_CAPTURE_STATE) == 0, "an unlisted provider got a periodic capture\n");
    ok(Unlisted.CodeCount == 1, "the unlisted provider got %ld callbacks\n", Unlisted.CodeCount);

    ok(ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_STOP) == ERROR_SUCCESS, "stopping the session failed\n");
    ok(WaitCallback(&Listed, EVENT_CONTROL_CODE_DISABLE_PROVIDER), "stopping the session did not disable the provider\n");
    ok(!EventProviderEnabled(ListedHandle, 0, 0), "the provider is enabled after the session stopped\n");
    Session = 0;

done:
    if (Session)
        ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_STOP);
    EventUnregister(UnlistedHandle);
    EventUnregister(IdleHandle);
    EventUnregister(ListedHandle);
    DeleteFileW(LogFile);
    CloseHandle(Listed.Event);
    CloseHandle(Idle.Event);
    CloseHandle(Unlisted.Event);
}

static const GUID SlowProvider = { 0x1d6e3a4b, 0x9b2c, 0x4f11, { 0x8a, 0x77, 0x41, 0x62, 0x65, 0x72, 0x4e, 0x16 } };
static HANDLE SlowRelease;
static volatile LONG SlowCallbacks;

static void NTAPI
SlowEnableCallback(LPCGUID SourceId, ULONG IsEnabled, UCHAR Level, ULONGLONG MatchAny, ULONGLONG MatchAll,
                   PEVENT_FILTER_DESCRIPTOR Filter, PVOID Context)
{
    WaitForSingleObject(SlowRelease, 10000);
    InterlockedIncrement(&SlowCallbacks);
}

static void
TestEnableTimeout(void)
{
    static SESSION_PROPERTIES Props;
    TRACEHANDLE Session = 0;
    REGHANDLE Handle = 0;
    ULONG Status;

    SlowRelease = CreateEventW(NULL, TRUE, FALSE, NULL);
    InitProperties(&Props, NULL);
    ControlTraceW(0, L"LiberNTTraceTimeout", &Props.Properties, EVENT_TRACE_CONTROL_STOP);
    InitProperties(&Props, NULL);
    Props.Properties.LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
    Status = StartTraceW(&Session, L"LiberNTTraceTimeout", &Props.Properties);
    ok(Status == ERROR_SUCCESS, "StartTraceW failed: %lu\n", Status);
    if (Status != ERROR_SUCCESS)
    {
        CloseHandle(SlowRelease);
        return;
    }
    ok(EventRegister(&SlowProvider, SlowEnableCallback, NULL, &Handle) == ERROR_SUCCESS, "EventRegister failed\n");

    Status = EnableTraceEx2(Session, &SlowProvider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 4, 0, 0, 200, NULL);
    ok(Status == ERROR_TIMEOUT, "enabling with a blocked callback: %lu\n", Status);
    ok(SlowCallbacks == 0, "%ld callbacks returned while blocked\n", SlowCallbacks);

    SetEvent(SlowRelease);
    Status = EnableTraceEx2(Session, &SlowProvider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 5, 0, 0, 10000, NULL);
    ok(Status == ERROR_SUCCESS, "enabling with a timeout: %lu\n", Status);
    ok(SlowCallbacks == 2, "%ld callbacks returned before EnableTraceEx2 returned\n", SlowCallbacks);
    ok(EventProviderEnabled(Handle, 5, 0), "the provider is not enabled at level 5\n");

    ok(ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_STOP) == ERROR_SUCCESS, "stopping the session failed\n");
    EventUnregister(Handle);
    CloseHandle(SlowRelease);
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
    TestRealTime();
    TestPeriodicCapture();
    TestEnableTimeout();
}
