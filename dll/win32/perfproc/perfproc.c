/*
 * PROJECT:     LiberNT Process Performance Counters
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Process and Thread performance objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <winperf.h>
#define NTOS_MODE_USER
#include <ndk/exfuncs.h>
#include <ndk/kefuncs.h>
#include <ndk/rtlfuncs.h>

#include <perfprov.h>

#define OBJECT_PROCESS 230
#define OBJECT_THREAD 232
#define TIME_FREQUENCY 10000000
#define FIRST_SNAPSHOT_SIZE (256 * 1024)
#define SNAPSHOT_RESERVE (64 * 1024)

#define PROCESS_ID_IDLE 0
#define PROCESS_ID_SYSTEM 4

static const PERF_COUNTER_LAYOUT ProcessCounters[] =
{
    { 6, 189, 0, PERF_DETAIL_NOVICE, PERF_100NSEC_TIMER, 8, 8 },
    { 142, 157, 0, PERF_DETAIL_ADVANCED, PERF_100NSEC_TIMER, 8, 16 },
    { 144, 159, 0, PERF_DETAIL_ADVANCED, PERF_100NSEC_TIMER, 8, 24 },
    { 172, 173, -6, PERF_DETAIL_EXPERT, PERF_COUNTER_LARGE_RAWCOUNT, 8, 32 },
    { 174, 175, -6, PERF_DETAIL_EXPERT, PERF_COUNTER_LARGE_RAWCOUNT, 8, 40 },
    { 28, 177, -1, PERF_DETAIL_NOVICE, PERF_COUNTER_COUNTER, 4, 4 },
    { 178, 179, -5, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 48 },
    { 180, 181, -5, PERF_DETAIL_NOVICE, PERF_COUNTER_LARGE_RAWCOUNT, 8, 56 },
    { 182, 183, -6, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 64 },
    { 184, 185, -6, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 72 },
    { 186, 187, -5, PERF_DETAIL_ADVANCED, PERF_COUNTER_LARGE_RAWCOUNT, 8, 80 },
    { 680, 681, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_RAWCOUNT, 4, 88 },
    { 682, 683, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_RAWCOUNT, 4, 92 },
    { 684, 685, -4, PERF_DETAIL_ADVANCED, PERF_ELAPSED_TIME, 8, 96 },
    { 784, 785, -1, PERF_DETAIL_NOVICE, PERF_COUNTER_RAWCOUNT, 4, 104 },
    { 1410, 1411, -1, PERF_DETAIL_NOVICE, PERF_COUNTER_RAWCOUNT, 4, 108 },
    { 56, 57, -5, PERF_DETAIL_ADVANCED, PERF_COUNTER_RAWCOUNT, 4, 112 },
    { 58, 59, -5, PERF_DETAIL_ADVANCED, PERF_COUNTER_RAWCOUNT, 4, 116 },
    { 952, 953, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_RAWCOUNT, 4, 120 },
    { 1412, 1413, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 128 },
    { 1414, 1415, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 136 },
    { 1416, 1417, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 144 },
    { 1418, 1419, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 152 },
    { 1420, 1421, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 160 },
    { 1422, 1423, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 168 },
    { 1424, 1425, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 176 },
    { 1426, 1427, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_BULK_COUNT, 8, 184 },
    { 1478, 1479, -5, PERF_DETAIL_NOVICE, PERF_COUNTER_LARGE_RAWCOUNT, 8, 192 },
};

static const PERF_COUNTER_LAYOUT ThreadCounters[] =
{
    { 146, 197, -2, PERF_DETAIL_ADVANCED, PERF_COUNTER_COUNTER, 4, 4 },
    { 6, 191, 0, PERF_DETAIL_NOVICE, PERF_100NSEC_TIMER, 8, 8 },
    { 142, 193, 0, PERF_DETAIL_ADVANCED, PERF_100NSEC_TIMER, 8, 16 },
    { 144, 195, 0, PERF_DETAIL_ADVANCED, PERF_100NSEC_TIMER, 8, 24 },
    { 684, 699, -4, PERF_DETAIL_ADVANCED, PERF_ELAPSED_TIME, 8, 32 },
    { 694, 695, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_RAWCOUNT, 4, 40 },
    { 682, 697, 0, PERF_DETAIL_ADVANCED, PERF_COUNTER_RAWCOUNT, 4, 44 },
    { 706, 707, 0, PERF_DETAIL_WIZARD, PERF_COUNTER_RAWCOUNT_HEX, 8, 48 },
    { 46, 47, 0, PERF_DETAIL_WIZARD, PERF_COUNTER_RAWCOUNT, 4, 56 },
    { 336, 337, 0, PERF_DETAIL_WIZARD, PERF_COUNTER_RAWCOUNT, 4, 60 },
    { 784, 785, 0, PERF_DETAIL_WIZARD, PERF_COUNTER_RAWCOUNT, 4, 64 },
    { 804, 805, 0, PERF_DETAIL_WIZARD, PERF_COUNTER_RAWCOUNT, 4, 68 },
};

typedef enum _PROCESS_VALUE
{
    ProcessTime,
    ProcessUserTime,
    ProcessPrivilegedTime,
    ProcessVirtualBytesPeak,
    ProcessVirtualBytes,
    ProcessPageFaults,
    ProcessWorkingSetPeak,
    ProcessWorkingSet,
    ProcessPageFileBytesPeak,
    ProcessPageFileBytes,
    ProcessPrivateBytes,
    ProcessThreadCount,
    ProcessPriorityBase,
    ProcessStartTime,
    ProcessId,
    ProcessCreatorId,
    ProcessPagedPool,
    ProcessNonPagedPool,
    ProcessHandleCountValue,
    ProcessReadOperations,
    ProcessWriteOperations,
    ProcessDataOperations,
    ProcessOtherOperations,
    ProcessReadBytes,
    ProcessWriteBytes,
    ProcessDataBytes,
    ProcessOtherBytes,
    ProcessWorkingSetPrivate,
    ProcessValueCount
} PROCESS_VALUE;

typedef enum _THREAD_VALUE
{
    ThreadContextSwitches,
    ThreadTime,
    ThreadUserTime,
    ThreadPrivilegedTime,
    ThreadStartTime,
    ThreadPriorityCurrent,
    ThreadPriorityBase,
    ThreadStartAddress,
    ThreadStateValue,
    ThreadWaitReasonValue,
    ThreadProcessId,
    ThreadId,
    ThreadValueCount
} THREAD_VALUE;

C_ASSERT(ARRAYSIZE(ProcessCounters) == ProcessValueCount);
C_ASSERT(ARRAYSIZE(ThreadCounters) == ThreadValueCount);

static const PERF_OBJECT_LAYOUT ProcessLayout =
{
    OBJECT_PROCESS, OBJECT_PROCESS + 1, PERF_DETAIL_NOVICE, 0, 200, ARRAYSIZE(ProcessCounters), ProcessCounters
};

static const PERF_OBJECT_LAYOUT ThreadLayout =
{
    OBJECT_THREAD, OBJECT_THREAD + 1, PERF_DETAIL_NOVICE, 0, 72, ARRAYSIZE(ThreadCounters), ThreadCounters
};

static const WCHAR TotalName[] = L"_Total";

static PSYSTEM_PROCESS_INFORMATION
TakeSnapshot(VOID)
{
    ULONG Size = FIRST_SNAPSHOT_SIZE, Needed;
    PSYSTEM_PROCESS_INFORMATION Snapshot;
    NTSTATUS Status;

    for (;;)
    {
        Snapshot = malloc(Size);
        if (Snapshot == NULL)
            return NULL;
        Needed = 0;
        Status = NtQuerySystemInformation(SystemProcessInformation, Snapshot, Size, &Needed);
        if (NT_SUCCESS(Status))
            return Snapshot;
        free(Snapshot);
        if (Status != STATUS_INFO_LENGTH_MISMATCH || Size > MAXLONG / 2)
            return NULL;
        Size = max(Size * 2, Needed + SNAPSHOT_RESERVE);
    }
}

static const SYSTEM_PROCESS_INFORMATION *
NextProcess(
    _In_ const SYSTEM_PROCESS_INFORMATION *Process)
{
    if (Process->NextEntryOffset == 0)
        return NULL;
    assert(Process->NextEntryOffset >= sizeof(*Process) + Process->NumberOfThreads * sizeof(SYSTEM_THREAD_INFORMATION));
    return (const SYSTEM_PROCESS_INFORMATION *)((const BYTE *)Process + Process->NextEntryOffset);
}

static VOID
GetProcessName(
    _In_ const SYSTEM_PROCESS_INFORMATION *Process,
    _Out_ PCWSTR *Name,
    _Out_ PSIZE_T Length)
{
    static const WCHAR Extension[] = L".exe";
    const SIZE_T ExtensionLength = ARRAYSIZE(Extension) - 1;

    assert(Process->ImageName.Length % sizeof(WCHAR) == 0);
    *Name = Process->ImageName.Buffer;
    *Length = Process->ImageName.Length / sizeof(WCHAR);
    if (HandleToUlong(Process->UniqueProcessId) == PROCESS_ID_IDLE)
    {
        *Name = L"Idle";
        *Length = 4;
    }
    else if (*Length == 0)
    {
        *Name = L"System";
        *Length = 6;
    }
    else if (*Length > ExtensionLength &&
             _wcsnicmp(*Name + *Length - ExtensionLength, Extension, ExtensionLength) == 0)
    {
        *Length -= ExtensionLength;
    }
}

static VOID
GetProcessValues(
    _In_ const SYSTEM_PROCESS_INFORMATION *Process,
    _In_ LONGLONG BootTime,
    _Out_writes_(ProcessValueCount) PULONGLONG Values)
{
    const DWORD Id = HandleToUlong(Process->UniqueProcessId);

    Values[ProcessTime] = Process->KernelTime.QuadPart + Process->UserTime.QuadPart;
    Values[ProcessUserTime] = Process->UserTime.QuadPart;
    Values[ProcessPrivilegedTime] = Process->KernelTime.QuadPart;
    Values[ProcessVirtualBytesPeak] = Process->PeakVirtualSize;
    Values[ProcessVirtualBytes] = Process->VirtualSize;
    Values[ProcessPageFaults] = Process->PageFaultCount;
    Values[ProcessWorkingSetPeak] = Process->PeakWorkingSetSize;
    Values[ProcessWorkingSet] = Process->WorkingSetSize;
    Values[ProcessPageFileBytesPeak] = Process->PeakPagefileUsage;
    Values[ProcessPageFileBytes] = Process->PagefileUsage;
    Values[ProcessPrivateBytes] = Process->PrivatePageCount;
    Values[ProcessThreadCount] = Process->NumberOfThreads;
    Values[ProcessPriorityBase] = Process->BasePriority;
    Values[ProcessStartTime] = Process->CreateTime.QuadPart;
    if (Id == PROCESS_ID_IDLE || Id == PROCESS_ID_SYSTEM)
        Values[ProcessStartTime] = BootTime;
    Values[ProcessId] = Id;
    Values[ProcessCreatorId] = HandleToUlong(Process->InheritedFromUniqueProcessId);
    Values[ProcessPagedPool] = Process->QuotaPagedPoolUsage;
    Values[ProcessNonPagedPool] = Process->QuotaNonPagedPoolUsage;
    Values[ProcessHandleCountValue] = Process->HandleCount;
    Values[ProcessReadOperations] = Process->ReadOperationCount.QuadPart;
    Values[ProcessWriteOperations] = Process->WriteOperationCount.QuadPart;
    Values[ProcessDataOperations] = Process->ReadOperationCount.QuadPart + Process->WriteOperationCount.QuadPart;
    Values[ProcessOtherOperations] = Process->OtherOperationCount.QuadPart;
    Values[ProcessReadBytes] = Process->ReadTransferCount.QuadPart;
    Values[ProcessWriteBytes] = Process->WriteTransferCount.QuadPart;
    Values[ProcessDataBytes] = Process->ReadTransferCount.QuadPart + Process->WriteTransferCount.QuadPart;
    Values[ProcessOtherBytes] = Process->OtherTransferCount.QuadPart;
    Values[ProcessWorkingSetPrivate] = Process->WorkingSetPrivateSize.QuadPart;
}

static DWORD
WriteProcesses(
    _Inout_ PPERF_WRITER Writer,
    _In_ const SYSTEM_PROCESS_INFORMATION *Snapshot,
    _In_ LONGLONG Now,
    _In_ LONGLONG BootTime)
{
    ULONGLONG Values[ProcessValueCount], Total[ProcessValueCount] = { 0 };
    const SYSTEM_PROCESS_INFORMATION *Process;
    DWORD Count = 0, i;
    SIZE_T Length;
    PCWSTR Name;

    PerfBeginObject(Writer, &ProcessLayout, Now, TIME_FREQUENCY);
    for (Process = Snapshot; Process != NULL; Process = NextProcess(Process))
    {
        GetProcessName(Process, &Name, &Length);
        GetProcessValues(Process, BootTime, Values);
        PerfWriteInstance(Writer, Name, Length, 0, 0, Values);
        for (i = 0; i < ProcessValueCount; i++)
            Total[i] += Values[i];
        Count++;
    }
    Total[ProcessPriorityBase] = 0;
    Total[ProcessStartTime] = Now;
    Total[ProcessId] = 0;
    Total[ProcessCreatorId] = 0;
    PerfWriteInstance(Writer, TotalName, ARRAYSIZE(TotalName) - 1, 0, 0, Total);
    PerfEndObject(Writer);
    return Count;
}

static VOID
GetThreadValues(
    _In_ const SYSTEM_THREAD_INFORMATION *Thread,
    _In_ DWORD Process,
    _Out_writes_(ThreadValueCount) PULONGLONG Values)
{
    Values[ThreadContextSwitches] = Thread->ContextSwitches;
    Values[ThreadTime] = Thread->KernelTime.QuadPart + Thread->UserTime.QuadPart;
    Values[ThreadUserTime] = Thread->UserTime.QuadPart;
    Values[ThreadPrivilegedTime] = Thread->KernelTime.QuadPart;
    Values[ThreadStartTime] = Process == PROCESS_ID_IDLE ? 0 : Thread->CreateTime.QuadPart;
    Values[ThreadPriorityCurrent] = Thread->Priority;
    Values[ThreadPriorityBase] = Thread->BasePriority;
    Values[ThreadStartAddress] = 0;
    Values[ThreadStateValue] = Thread->ThreadState;
    Values[ThreadWaitReasonValue] = Thread->WaitReason;
    Values[ThreadProcessId] = Process;
    Values[ThreadId] = HandleToUlong(Thread->ClientId.UniqueThread);
}

static VOID
WriteThreads(
    _Inout_ PPERF_WRITER Writer,
    _In_ const SYSTEM_PROCESS_INFORMATION *Snapshot,
    _In_ LONGLONG Now)
{
    ULONGLONG Values[ThreadValueCount], Total[ThreadValueCount] = { 0 };
    const SYSTEM_PROCESS_INFORMATION *Process;
    const SYSTEM_THREAD_INFORMATION *Threads;
    DWORD Position = 0, i;
    WCHAR Name[16];
    INT Length;

    PerfBeginObject(Writer, &ThreadLayout, Now, TIME_FREQUENCY);
    for (Process = Snapshot; Process != NULL; Process = NextProcess(Process))
    {
        Threads = (const SYSTEM_THREAD_INFORMATION *)(Process + 1);
        for (i = 0; i < Process->NumberOfThreads; i++)
        {
            GetThreadValues(&Threads[i], HandleToUlong(Process->UniqueProcessId), Values);
            Length = _snwprintf(Name, ARRAYSIZE(Name), L"%lu", i);
            assert(Length > 0);
            assert(Length < (INT)ARRAYSIZE(Name));
            PerfWriteInstance(Writer, Name, Length, OBJECT_PROCESS, Position, Values);
            Total[ThreadContextSwitches] += Values[ThreadContextSwitches];
            Total[ThreadTime] += Values[ThreadTime];
            Total[ThreadUserTime] += Values[ThreadUserTime];
            Total[ThreadPrivilegedTime] += Values[ThreadPrivilegedTime];
        }
        Position++;
    }
    Total[ThreadStartTime] = Now;
    PerfWriteInstance(Writer, TotalName, ARRAYSIZE(TotalName) - 1, OBJECT_PROCESS, Position, Total);
    PerfEndObject(Writer);
}

DWORD
WINAPI
OpenSysProcessObject(
    _In_opt_ LPWSTR DeviceNames)
{
    return ERROR_SUCCESS;
}

DWORD
WINAPI
CloseSysProcessObject(VOID)
{
    return ERROR_SUCCESS;
}

DWORD
WINAPI
CollectSysProcessObjectData(
    _In_opt_ LPWSTR Query,
    _Inout_ LPVOID *Data,
    _Inout_ LPDWORD TotalBytes,
    _Out_ LPDWORD ObjectCount)
{
    SYSTEM_TIMEOFDAY_INFORMATION TimeOfDay = { 0 };
    PSYSTEM_PROCESS_INFORMATION Snapshot;
    BOOL Processes, Threads;
    PERF_WRITER Writer;
    LARGE_INTEGER Now;

    if (Data == NULL || *Data == NULL || TotalBytes == NULL || ObjectCount == NULL)
        return ERROR_INVALID_PARAMETER;
    PerfInitializeWriter(&Writer, *Data, *TotalBytes);
    Threads = PerfIsObjectWanted(Query, OBJECT_THREAD);
    Processes = Threads || PerfIsObjectWanted(Query, OBJECT_PROCESS);
    if (Processes)
    {
        Snapshot = TakeSnapshot();
        if (Snapshot == NULL)
        {
            *TotalBytes = 0;
            *ObjectCount = 0;
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        NtQuerySystemInformation(SystemTimeOfDayInformation, &TimeOfDay, sizeof(TimeOfDay), NULL);
        NtQuerySystemTime(&Now);
        WriteProcesses(&Writer, Snapshot, Now.QuadPart, TimeOfDay.BootTime.QuadPart);
        if (Threads)
            WriteThreads(&Writer, Snapshot, Now.QuadPart);
        free(Snapshot);
    }
    return PerfFinishWriter(&Writer, Data, TotalBytes, ObjectCount);
}
