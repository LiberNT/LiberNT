/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test TraceQueryInformation and QueryTraceProcessingHandle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <wmistr.h>
#include <evntrace.h>
#include <evntprov.h>

#ifndef PROCESS_TRACE_MODE_EVENT_RECORD
#define PROCESS_TRACE_MODE_EVENT_RECORD 0x10000000
#endif

#define TEST_SESSION L"LiberNTTraceQueryTest"
#define POISON 0xdeadbeef

static const GUID NullGuid;

typedef ULONG (WINAPI *PFN_QUERY)(TRACEHANDLE, TRACE_INFO_CLASS, PVOID, ULONG, PULONG);
typedef ULONG (WINAPI *PFN_PROCESSING)(TRACEHANDLE, ETW_PROCESS_HANDLE_INFO_TYPE, PVOID, ULONG, PVOID, ULONG, PULONG);

static const GUID TestProvider = { 0x1d6e3a4b, 0x9b2c, 0x4f11, { 0x8a, 0x77, 0x41, 0x62, 0x65, 0x72, 0x4e, 0x02 } };

typedef struct _SESSION_PROPERTIES
{
    EVENT_TRACE_PROPERTIES Properties;
    WCHAR Names[1024];
} SESSION_PROPERTIES;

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

static ULONG
Query(PFN_QUERY Function, TRACEHANDLE Id, TRACE_INFO_CLASS Class, PVOID Buffer, ULONG Size, PULONG Length)
{
    *Length = POISON;
    if (Buffer)
        memset(Buffer, 0xcc, Size);
    return Function(Id, Class, Buffer, Size, Length);
}

static void
TestProfileSources(PFN_QUERY Function)
{
    UCHAR Buffer[1024];
    PPROFILE_SOURCE_INFO Source;
    ULONG Length, Status, Total, Offset;
    BOOLEAN Timer = FALSE;

    Status = Query(Function, 0, TraceProfileSourceListInfo, NULL, 0, &Length);
    ok(Status == ERROR_BAD_LENGTH && Length != POISON && Length >= FIELD_OFFSET(PROFILE_SOURCE_INFO, Description),
       "profile sources, no buffer: %lu, length %lu\n", Status, Length);
    Total = Length;
    Status = Query(Function, 0, TraceProfileSourceListInfo, Buffer, 16, &Length);
    ok(Status == ERROR_BAD_LENGTH && Length == 0, "profile sources, 16 bytes: %lu, length %lu\n", Status, Length);
    Status = Query(Function, 0, TraceProfileSourceListInfo, Buffer, FIELD_OFFSET(PROFILE_SOURCE_INFO, Description), &Length);
    ok(Status == ERROR_BAD_LENGTH && Length == 0, "profile sources, a header's room: %lu, length %lu\n", Status, Length);
    Status = Query(Function, 0, TraceProfileSourceListInfo, Buffer, sizeof(PROFILE_SOURCE_INFO), &Length);
    ok(Status == ERROR_BAD_LENGTH && Length == Total, "profile sources, one entry's room: %lu, length %lu\n", Status, Length);
    Status = Query(Function, 0, TraceProfileSourceListInfo, Buffer, sizeof(Buffer), &Length);
    ok(Status == ERROR_SUCCESS && Length == Total, "profile sources: %lu, length %lu\n", Status, Length);
    if (Status != ERROR_SUCCESS || Total > sizeof(Buffer))
        return;

    for (Offset = 0; Offset < Total; Offset += Source->NextEntryOffset)
    {
        Source = (PPROFILE_SOURCE_INFO)(Buffer + Offset);
        ok(Source->Reserved == 0, "source %lu reserved %I64x\n", Source->Source, Source->Reserved);
        ok(Source->MinInterval <= Source->MaxInterval, "source %lu interval %lu..%lu\n", Source->Source,
           Source->MinInterval, Source->MaxInterval);
        ok(Source->NextEntryOffset % 8 == 0, "source %lu next %lu\n", Source->Source, Source->NextEntryOffset);
        if (Source->Source == ProfileTime)
        {
            Timer = TRUE;
            ok(!lstrcmpW(Source->Description, L"Timer"), "timer source named %ls\n", Source->Description);
            ok(Source->MinInterval != 0 && Source->MaxInterval >= 1000000, "timer interval %lu..%lu\n",
               Source->MinInterval, Source->MaxInterval);
        }
        if (Source->NextEntryOffset == 0)
            break;
    }
    ok(Timer, "the timer is not a profile source\n");
}

static void
TestCaptureLimits(PFN_QUERY Function, TRACEHANDLE Session)
{
    TRACE_PERIODIC_CAPTURE_STATE_INFO Limits[2];
    ULONG Length, Status;

    Status = Query(Function, Session, TracePeriodicCaptureStateInfo, NULL, 0, &Length);
    ok(Status == ERROR_INVALID_PARAMETER && Length == POISON, "capture limits, no buffer: %lu, length %lu\n", Status, Length);
    Status = Query(Function, Session, TracePeriodicCaptureStateInfo, Limits, 4, &Length);
    ok(Status == ERROR_INCORRECT_SIZE && Length == POISON, "capture limits, 4 bytes: %lu, length %lu\n", Status, Length);
    Status = Query(Function, Session, TracePeriodicCaptureStateInfo, Limits, sizeof(Limits), &Length);
    ok(Status == ERROR_SUCCESS && Length == sizeof(Limits[0]), "capture limits: %lu, length %lu\n", Status, Length);
    ok(Limits[0].CaptureStateFrequencyInSeconds == 5 && Limits[0].ProviderCount == 16 && Limits[0].Reserved == 0,
       "capture limits %lu s, %u providers, reserved %u\n", Limits[0].CaptureStateFrequencyInSeconds,
       Limits[0].ProviderCount, Limits[0].Reserved);
}

static void
TestCaptureList(TRACEHANDLE Session)
{
    struct
    {
        TRACE_PERIODIC_CAPTURE_STATE_INFO Info;
        GUID Providers[17];
    } List;
    ULONG Status, Index;

    ZeroMemory(&List, sizeof(List));
    for (Index = 0; Index < ARRAYSIZE(List.Providers); Index++)
    {
        List.Providers[Index] = TestProvider;
        List.Providers[Index].Data1 += Index;
    }

    List.Info.CaptureStateFrequencyInSeconds = 5;
    List.Info.ProviderCount = 1;
    Status = TraceSetInformation(Session, TracePeriodicCaptureStateListInfo, &List, sizeof(List.Info) + sizeof(GUID));
    ok(Status == ERROR_SUCCESS, "a capture list: %lu\n", Status);
    List.Info.ProviderCount = 16;
    Status = TraceSetInformation(Session, TracePeriodicCaptureStateListInfo, &List, sizeof(List.Info) + 16 * sizeof(GUID));
    ok(Status == ERROR_SUCCESS, "16 captured providers: %lu\n", Status);
    List.Info.ProviderCount = 17;
    Status = TraceSetInformation(Session, TracePeriodicCaptureStateListInfo, &List, sizeof(List.Info) + 17 * sizeof(GUID));
    ok(Status == ERROR_INVALID_PARAMETER, "17 captured providers: %lu\n", Status);
    List.Info.ProviderCount = 1;
    List.Info.CaptureStateFrequencyInSeconds = 4;
    Status = TraceSetInformation(Session, TracePeriodicCaptureStateListInfo, &List, sizeof(List.Info) + sizeof(GUID));
    ok(Status == ERROR_INVALID_PARAMETER, "a 4 s capture frequency: %lu\n", Status);
    List.Info.CaptureStateFrequencyInSeconds = 5;
    Status = TraceSetInformation(Session, TracePeriodicCaptureStateListInfo, &List, sizeof(List.Info) + 2 * sizeof(GUID));
    ok(Status == ERROR_INCORRECT_SIZE, "a length that disagrees with the count: %lu\n", Status);
    List.Info.ProviderCount = 0;
    Status = TraceSetInformation(Session, TracePeriodicCaptureStateListInfo, &List, sizeof(List.Info));
    ok(Status == ERROR_INVALID_PARAMETER, "an empty capture list: %lu\n", Status);
}

static void
TestWithoutSession(PFN_QUERY Function)
{
    static const TRACE_INFO_CLASS Unsupported[] =
    {
        TraceGuidQueryList, TraceGuidQueryInfo, TraceGuidQueryProcess, TraceStackTracingInfo, TracePmcEventListInfo,
        TracePmcCounterListInfo, TraceSetDisallowList, TraceGroupQueryList, TraceGroupQueryInfo,
        TracePeriodicCaptureStateListInfo, TraceProviderBinaryTracking, TraceMaxLoggersQuery, TraceLbrConfigurationInfo,
        TraceLbrEventListInfo, TraceStackCachingInfo, TraceUnifiedStackCachingInfo, TraceContextRegisterInfo,
    };
    UCHAR Buffer[64];
    TRACE_PROFILE_INTERVAL Interval;
    TRACE_VERSION_INFO Version;
    ULONG Length, Status, Index, Value;

    for (Index = 0; Index < ARRAYSIZE(Unsupported); Index++)
    {
        Status = Query(Function, 0, Unsupported[Index], Buffer, sizeof(Buffer), &Length);
        ok(Status == ERROR_NOT_SUPPORTED && Length == POISON, "class %d: %lu, length %lu\n", Unsupported[Index], Status, Length);
    }

    Status = Query(Function, 0, TraceSystemTraceEnableFlagsInfo, Buffer, 16, &Length);
    ok(Status == ERROR_BAD_LENGTH && Length == 32, "group mask, 16 bytes: %lu, length %lu\n", Status, Length);
    Status = Query(Function, 0, TraceSystemTraceEnableFlagsInfo, Buffer, 32, &Length);
    ok(Status == ERROR_WMI_INSTANCE_NOT_FOUND && Length == 32, "group mask without a session: %lu, length %lu\n", Status, Length);

    Status = Query(Function, 0, TraceSampledProfileIntervalInfo, Buffer, 16, &Length);
    ok(Status == ERROR_BAD_LENGTH && Length == sizeof(Interval), "profile interval, 16 bytes: %lu, length %lu\n", Status, Length);
    Interval.Source = ProfileTime;
    Interval.Interval = POISON;
    Length = POISON;
    Status = Function(0, TraceSampledProfileIntervalInfo, &Interval, sizeof(Interval), &Length);
    ok(Status == ERROR_SUCCESS && Length == sizeof(Interval), "profile interval: %lu, length %lu\n", Status, Length);
    ok(Interval.Source == ProfileTime && Interval.Interval != 0 && Interval.Interval != POISON,
       "timer source interval %lu (source %lu)\n", Interval.Interval, Interval.Source);
    ok(Interval.Interval == 10000, "timer profile interval %lu\n", Interval.Interval);
    Interval.Source = 0xcccccccc;
    Interval.Interval = POISON;
    Status = Function(0, TraceSampledProfileIntervalInfo, &Interval, sizeof(Interval), &Length);
    ok(Status == ERROR_SUCCESS && Interval.Source == 0xcccccccc && Interval.Interval == 0,
       "an unknown profile source: %lu, interval %lu\n", Status, Interval.Interval);

    Status = Query(Function, 0, TraceProfileSourceConfigInfo, Buffer, sizeof(Buffer), &Length);
    ok(Status == ERROR_INSUFFICIENT_BUFFER && Length == 0, "profile source configuration: %lu, length %lu\n", Status, Length);

    Status = Query(Function, 0, TraceVersionInfo, Buffer, 4, &Length);
    ok(Status == ERROR_BAD_LENGTH && Length == sizeof(Version), "version, 4 bytes: %lu, length %lu\n", Status, Length);
    Status = Query(Function, 0, TraceVersionInfo, Buffer, 16, &Length);
    ok(Status == ERROR_BAD_LENGTH && Length == sizeof(Version), "version, 16 bytes: %lu, length %lu\n", Status, Length);
    Version.EtwTraceProcessingVersion = POISON;
    Version.Reserved = POISON;
    Length = POISON;
    Status = Function(0, TraceVersionInfo, &Version, sizeof(Version), &Length);
    ok(Status == ERROR_SUCCESS && Length == sizeof(Version), "version: %lu, length %lu\n", Status, Length);
    ok(Version.EtwTraceProcessingVersion == 1 && Version.Reserved == POISON, "version %u, reserved %x\n",
       Version.EtwTraceProcessingVersion, Version.Reserved);

    Status = Query(Function, 0, TraceDisallowListQuery, Buffer, 16, &Length);
    ok(Status == ERROR_INVALID_PARAMETER && Length == 16, "disallow list without a session: %lu, length %lu\n", Status, Length);

    Status = Query(Function, 0, TraceMaxPmcCounterQuery, Buffer, 8, &Length);
    ok(Status == ERROR_INVALID_PARAMETER && Length == POISON, "PMC counters, 8 bytes: %lu, length %lu\n", Status, Length);
    Value = POISON;
    Length = POISON;
    Status = Function(0, TraceMaxPmcCounterQuery, &Value, sizeof(Value), &Length);
    ok(Status == ERROR_SUCCESS && Length == sizeof(Value) && Value != POISON, "PMC counters: %lu, length %lu\n", Status, Length);
    trace("PMC counters %lu\n", Value);

    Status = Query(Function, 0, TraceStreamCount, Buffer, 4, &Length);
    ok(Status == ERROR_INVALID_PARAMETER && Length == 0, "streams without a session: %lu, length %lu\n", Status, Length);
    Status = Query(Function, 0, TraceStreamCount, Buffer, 8, &Length);
    ok(Status == ERROR_INVALID_PARAMETER && Length == POISON, "streams, 8 bytes: %lu, length %lu\n", Status, Length);

    Status = Query(Function, 0, TracePmcCounterOwners, Buffer, 4, &Length);
    ok(Status == ERROR_INVALID_PARAMETER && Length == POISON, "PMC owners, 4 bytes: %lu, length %lu\n", Status, Length);
    Status = Query(Function, 0, TracePmcCounterOwners, Buffer, 16, &Length);
    ok(Status == ERROR_INVALID_PARAMETER && Length == 0, "PMC owners: %lu, length %lu\n", Status, Length);

    Status = Query(Function, 0, TracePmcSessionInformation, Buffer, sizeof(Buffer), &Length);
    ok(Status == ERROR_SUCCESS && Length == 0, "PMC sessions: %lu, length %lu\n", Status, Length);

    TestProfileSources(Function);
    TestCaptureLimits(Function, 0);
    Status = Function(0, TraceVersionInfo, &Version, sizeof(Version), NULL);
    ok(Status == ERROR_SUCCESS, "version without a length: %lu\n", Status);
}

static void
TestSession(PFN_QUERY Function, TRACEHANDLE Session)
{
    static const TRACE_INFO_CLASS Invalid[] =
    {
        TraceSampledProfileIntervalInfo, TraceProfileSourceConfigInfo, TraceProfileSourceListInfo, TraceVersionInfo,
        TracePmcSessionInformation,
    };
    UCHAR Buffer[64];
    SYSTEM_INFO Info;
    ULONG Length, Status, Index, Value;

    for (Index = 0; Index < ARRAYSIZE(Invalid); Index++)
    {
        Status = Query(Function, Session, Invalid[Index], Buffer, 8, &Length);
        ok(Status == ERROR_INVALID_PARAMETER && Length == POISON, "session, class %d: %lu, length %lu\n", Invalid[Index], Status, Length);
    }

    Status = Query(Function, Session, TraceSystemTraceEnableFlagsInfo, Buffer, 32, &Length);
    ok(Status == ERROR_INVALID_PARAMETER && Length == 32, "group mask of a provider session: %lu, length %lu\n", Status, Length);
    Status = Query(Function, Session, TraceDisallowListQuery, Buffer, sizeof(Buffer), &Length);
    ok(Status == ERROR_SUCCESS && Length == 0, "disallow list: %lu, length %lu\n", Status, Length);

    GetSystemInfo(&Info);
    Value = POISON;
    Length = POISON;
    Status = Function(Session, TraceStreamCount, &Value, sizeof(Value), &Length);
    ok(Status == ERROR_SUCCESS && Length == sizeof(Value), "streams: %lu, length %lu\n", Status, Length);
    ok(Value == Info.dwNumberOfProcessors, "%lu streams for %lu processors\n", Value, Info.dwNumberOfProcessors);
    Status = Query(Function, Session, TraceStreamCount, Buffer, 8, &Length);
    ok(Status == ERROR_INVALID_PARAMETER && Length == POISON, "streams, 8 bytes: %lu, length %lu\n", Status, Length);
}

static void WINAPI
EventCallback(PEVENT_RECORD Record)
{
    UNREFERENCED_PARAMETER(Record);
}

static void
TestProcessingHandle(PFN_PROCESSING Function, PCWSTR LogFile)
{
    static const WCHAR Empty[] = L"00000000-0000-0000-0000-000000000000";
    PETW_TRACE_PARTITION_INFORMATION_V2 V2;
    PETW_TRACE_PARTITION_INFORMATION V1;
    TRACE_LOGFILE_HEADER Header;
    EVENT_TRACE_LOGFILEW Log;
    UCHAR Buffer[512];
    TRACEHANDLE Handle;
    ULONG Length, Status;

    ZeroMemory(&Log, sizeof(Log));
    Log.LogFileName = (PWSTR)LogFile;
    Log.ProcessTraceMode = PROCESS_TRACE_MODE_EVENT_RECORD;
    Log.EventRecordCallback = EventCallback;
    Handle = OpenTraceW(&Log);
    ok(Handle != INVALID_PROCESSTRACE_HANDLE, "OpenTraceW failed: %lu\n", GetLastError());
    if (Handle == INVALID_PROCESSTRACE_HANDLE)
        return;

    Length = POISON;
    Status = Function(Handle, 0, NULL, 0, Buffer, sizeof(Buffer), &Length);
    ok(Status == ERROR_NOT_SUPPORTED && Length == 0, "class 0: %lu, length %lu\n", Status, Length);
    Length = POISON;
    Status = Function(Handle, EtwQueryProcessHandleInfoMax, NULL, 0, Buffer, sizeof(Buffer), &Length);
    ok(Status == ERROR_NOT_SUPPORTED && Length == 0, "class 5: %lu, length %lu\n", Status, Length);

    memset(Buffer, 0xcc, sizeof(Buffer));
    Length = POISON;
    Status = Function(Handle, EtwQueryPartitionInformation, NULL, 0, Buffer, sizeof(Buffer), &Length);
    V1 = (PETW_TRACE_PARTITION_INFORMATION)Buffer;
    ok(Status == ERROR_SUCCESS && Length == sizeof(*V1), "partition: %lu, length %lu\n", Status, Length);
    ok(V1->QpcOffsetFromRoot == 0 && V1->PartitionType == 0 && IsEqualGUID(&V1->PartitionId, &NullGuid) &&
       IsEqualGUID(&V1->ParentId, &NullGuid), "a log file has a partition\n");

    memset(Buffer, 0xcc, sizeof(Buffer));
    Length = POISON;
    Status = Function(Handle, EtwQueryPartitionInformationV2, NULL, 0, Buffer, sizeof(Buffer), &Length);
    V2 = (PETW_TRACE_PARTITION_INFORMATION_V2)Buffer;
    ok(Status == ERROR_SUCCESS && Length == sizeof(*V2) + 2 * sizeof(Empty), "partition V2: %lu, length %lu\n", Status, Length);
    if (Status == ERROR_SUCCESS)
    {
        ok(V2->QpcOffsetFromRoot == 0 && V2->PartitionType == 0, "partition V2 offset %I64d type %lu\n",
           V2->QpcOffsetFromRoot, V2->PartitionType);
        ok((PUCHAR)V2->PartitionId >= Buffer && (PUCHAR)V2->PartitionId < Buffer + Length &&
           !lstrcmpW(V2->PartitionId, Empty), "partition id %p\n", V2->PartitionId);
        ok((PUCHAR)V2->ParentId >= Buffer && (PUCHAR)V2->ParentId < Buffer + Length &&
           !lstrcmpW(V2->ParentId, Empty), "parent id %p\n", V2->ParentId);
    }
    Length = POISON;
    Status = Function(Handle, EtwQueryPartitionInformationV2, NULL, 0, Buffer, sizeof(*V2), &Length);
    ok(Status == ERROR_INSUFFICIENT_BUFFER && Length == sizeof(*V2) + 2 * sizeof(Empty),
       "partition V2 without room for the names: %lu, length %lu\n", Status, Length);
    Length = POISON;
    Status = Function(Handle, EtwQueryPartitionInformation, NULL, 0, Buffer, 8, &Length);
    ok(Status == ERROR_INSUFFICIENT_BUFFER && Length == 0, "partition, 8 bytes: %lu, length %lu\n", Status, Length);

    Length = POISON;
    Status = Function(Handle, EtwQueryLastDroppedTimes, NULL, 0, Buffer, sizeof(Buffer), &Length);
    ok(Status == ERROR_NOT_FOUND && Length == 0, "dropped times of a log file: %lu, length %lu\n", Status, Length);

    memset(&Header, 0xcc, sizeof(Header));
    Length = POISON;
    Status = Function(Handle, EtwQueryLogFileHeader, NULL, 0, &Header, sizeof(Header), &Length);
    ok(Status == ERROR_SUCCESS && Length == sizeof(Header), "log file header: %lu, length %lu\n", Status, Length);
    ok(Header.BufferSize == Log.LogfileHeader.BufferSize && Header.Version == Log.LogfileHeader.Version &&
       Header.NumberOfProcessors == Log.LogfileHeader.NumberOfProcessors && Header.BufferSize != 0,
       "log file header buffer size %lu/%lu version %lx/%lx\n", Header.BufferSize, Log.LogfileHeader.BufferSize,
       Header.Version, Log.LogfileHeader.Version);
    Length = POISON;
    Status = Function(Handle, EtwQueryLogFileHeader, NULL, 0, &Header, 8, &Length);
    ok(Status == ERROR_INSUFFICIENT_BUFFER && Length == 0, "log file header, 8 bytes: %lu, length %lu\n", Status, Length);
    Length = POISON;
    Status = Function(Handle, EtwQueryLogFileHeader, NULL, 0, NULL, 0, &Length);
    ok(Status == ERROR_INSUFFICIENT_BUFFER && Length == 0, "log file header, no buffer: %lu, length %lu\n", Status, Length);

    Length = POISON;
    Status = Function((TRACEHANDLE)0x777777, EtwQueryLogFileHeader, NULL, 0, &Header, sizeof(Header), &Length);
    ok(Status == ERROR_INVALID_HANDLE && Length == 0, "a bogus handle: %lu, length %lu\n", Status, Length);

    ok(ProcessTrace(&Handle, 1, NULL, NULL) == ERROR_SUCCESS, "ProcessTrace failed\n");
    Length = POISON;
    Status = Function(Handle, EtwQueryLogFileHeader, NULL, 0, &Header, sizeof(Header), &Length);
    ok(Status == ERROR_SUCCESS && Length == sizeof(Header), "header after processing: %lu, length %lu\n", Status, Length);
    CloseTrace(Handle);
    Length = POISON;
    Status = Function(Handle, EtwQueryLogFileHeader, NULL, 0, &Header, sizeof(Header), &Length);
    ok(Status == ERROR_INVALID_HANDLE && Length == 0, "a closed handle: %lu, length %lu\n", Status, Length);
}

START_TEST(TraceQueryInformation)
{
    HMODULE Advapi = GetModuleHandleW(L"advapi32.dll");
    HMODULE Sechost = LoadLibraryW(L"sechost.dll");
    PFN_QUERY Function = (PFN_QUERY)GetProcAddress(Advapi, "TraceQueryInformation");
    PFN_PROCESSING Processing = (PFN_PROCESSING)GetProcAddress(Advapi, "QueryTraceProcessingHandle");
    EVENT_DESCRIPTOR Descriptor = { 1, 0, 0, 4, 0, 0, 0 };
    SESSION_PROPERTIES Props;
    TRACEHANDLE Session = 0;
    REGHANDLE Provider = 0;
    WCHAR LogFile[MAX_PATH];
    ULONG Status;

    ok(Function != NULL && Processing != NULL, "advapi32 exports: %p %p\n", Function, Processing);
    ok(GetProcAddress(Sechost, "TraceQueryInformation") != NULL && GetProcAddress(Sechost, "QueryTraceProcessingHandle") != NULL,
       "sechost does not export the trace queries\n");
    if (!Function || !Processing)
        return;

    TestWithoutSession(Function);

    GetTempPathW(ARRAYSIZE(LogFile), LogFile);
    lstrcatW(LogFile, L"LiberNTTraceQuery.etl");
    DeleteFileW(LogFile);
    InitProperties(&Props, NULL);
    ControlTraceW(0, TEST_SESSION, &Props.Properties, EVENT_TRACE_CONTROL_STOP);
    InitProperties(&Props, LogFile);
    Status = StartTraceW(&Session, TEST_SESSION, &Props.Properties);
    if (Status != ERROR_SUCCESS)
    {
        skip("StartTraceW failed: %lu\n", Status);
        return;
    }
    TestSession(Function, Session);
    TestCaptureLimits(Function, Session);
    TestCaptureList(Session);
    ok(EventRegister(&TestProvider, NULL, NULL, &Provider) == ERROR_SUCCESS, "EventRegister failed\n");
    EnableTraceEx2(Session, &TestProvider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_VERBOSE, 0, 0, 0, NULL);
    EventWrite(Provider, &Descriptor, 0, NULL);
    EventUnregister(Provider);
    ok(ControlTraceW(Session, NULL, &Props.Properties, EVENT_TRACE_CONTROL_STOP) == ERROR_SUCCESS, "stopping the session failed\n");

    TestProcessingHandle(Processing, LogFile);
    DeleteFileW(LogFile);
}
