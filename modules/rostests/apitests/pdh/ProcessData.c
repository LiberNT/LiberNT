/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the Process and Thread performance objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winperf.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>

#define CHILD_COUNT 4

typedef struct _COUNTER_ROW
{
    PCWSTR Name;
    DWORD Type;
    LONG Scale;
} COUNTER_ROW;

static const COUNTER_ROW ProcessRows[] =
{
    { L"% Processor Time", 0x20510500, 0 },
    { L"% User Time", 0x20510500, 0 },
    { L"% Privileged Time", 0x20510500, 0 },
    { L"Virtual Bytes Peak", 0x00010100, -6 },
    { L"Virtual Bytes", 0x00010100, -6 },
    { L"Page Faults/sec", 0x10410400, -1 },
    { L"Working Set Peak", 0x00010100, -5 },
    { L"Working Set", 0x00010100, -5 },
    { L"Page File Bytes Peak", 0x00010100, -6 },
    { L"Page File Bytes", 0x00010100, -6 },
    { L"Private Bytes", 0x00010100, -5 },
    { L"Thread Count", 0x00010000, 0 },
    { L"Priority Base", 0x00010000, 0 },
    { L"Elapsed Time", 0x30240500, -4 },
    { L"ID Process", 0x00010000, -1 },
    { L"Creating Process ID", 0x00010000, -1 },
    { L"Pool Paged Bytes", 0x00010000, -5 },
    { L"Pool Nonpaged Bytes", 0x00010000, -5 },
    { L"Handle Count", 0x00010000, 0 },
    { L"IO Read Operations/sec", 0x10410500, 0 },
    { L"IO Write Operations/sec", 0x10410500, 0 },
    { L"IO Data Operations/sec", 0x10410500, 0 },
    { L"IO Other Operations/sec", 0x10410500, 0 },
    { L"IO Read Bytes/sec", 0x10410500, 0 },
    { L"IO Write Bytes/sec", 0x10410500, 0 },
    { L"IO Data Bytes/sec", 0x10410500, 0 },
    { L"IO Other Bytes/sec", 0x10410500, 0 },
    { L"Working Set - Private", 0x00010100, -5 },
};

static const COUNTER_ROW ThreadRows[] =
{
    { L"Context Switches/sec", 0x10410400, -2 },
    { L"% Processor Time", 0x20510500, 0 },
    { L"% User Time", 0x20510500, 0 },
    { L"% Privileged Time", 0x20510500, 0 },
    { L"Elapsed Time", 0x30240500, -4 },
    { L"Priority Current", 0x00010000, 0 },
    { L"Priority Base", 0x00010000, 0 },
    { L"Start Address", 0x00000000, 0 },
    { L"Thread State", 0x00010000, 0 },
    { L"Thread Wait Reason", 0x00010000, 0 },
    { L"ID Process", 0x00010000, 0 },
    { L"ID Thread", 0x00010000, 0 },
};

typedef struct _SAMPLES
{
    PDH_RAW_COUNTER_ITEM_W *Items;
    DWORD Count;
} SAMPLES;

typedef struct _CHILD
{
    PCWSTR FileName;
    PCWSTR Instance;
    WCHAR Path[MAX_PATH];
    PROCESS_INFORMATION Process;
} CHILD;

static CHILD Children[CHILD_COUNT] =
{
    { L"lnt(1)#2[3].x.exe", L"lnt(1)#2[3].x" },
    { L"lnt no ext", L"lnt no ext" },
    { L"lntup.EXE", L"lntup" },
    { L"lnt.com", L"lnt.com" },
};

static VOID
TestCounters(
    _In_ PCWSTR Object,
    _In_ PCWSTR Instance,
    _In_reads_(Count) const COUNTER_ROW *Rows,
    _In_ DWORD Count)
{
    WCHAR List[1024], Path[256];
    DWORD Size = ARRAYSIZE(List), InstanceSize = 0, i;
    PDH_COUNTER_INFO_W *Info;
    PCWSTR Name = List;
    PDH_HCOUNTER Counter;
    PDH_STATUS Status;
    PDH_HQUERY Query;
    BYTE Buffer[2048];

    List[0] = UNICODE_NULL;
    Status = PdhEnumObjectItemsW(NULL, NULL, Object, List, &Size, NULL, &InstanceSize, PERF_DETAIL_WIZARD, 0);
    ok(Status == PDH_MORE_DATA, "%ls: status 0x%lx\n", Object, Status);
    if (Status != PDH_MORE_DATA)
        return;
    Status = PdhOpenQueryW(NULL, 0, &Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    for (i = 0; i < Count; i++)
    {
        ok(wcscmp(Name, Rows[i].Name) == 0, "%ls: counter %lu is '%ls'\n", Object, i, Name);
        if (*Name != UNICODE_NULL)
            Name += wcslen(Name) + 1;
        swprintf(Path, ARRAYSIZE(Path), L"\\%ls(%ls)\\%ls", Object, Instance, Rows[i].Name);
        Status = PdhAddCounterW(Query, Path, 0, &Counter);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        if (Status != ERROR_SUCCESS)
            continue;
        Info = (PDH_COUNTER_INFO_W *)Buffer;
        Size = sizeof(Buffer);
        Status = PdhGetCounterInfoW(Counter, FALSE, &Size, Info);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        ok(Info->dwType == Rows[i].Type, "%ls: type 0x%lx\n", Path, Info->dwType);
        ok(Info->lDefaultScale == Rows[i].Scale, "%ls: scale %ld\n", Path, Info->lDefaultScale);
        ok(Info->CStatus == ERROR_SUCCESS, "%ls: counter status 0x%lx\n", Path, Info->CStatus);
    }
    ok(*Name == UNICODE_NULL, "%ls: extra counter '%ls'\n", Object, Name);
    PdhCloseQuery(Query);
}

static BOOL
ReadSamples(
    _In_ PCWSTR Object,
    _In_reads_(Count) const COUNTER_ROW *Rows,
    _In_ DWORD Count,
    _Out_writes_(Count) SAMPLES *Samples)
{
    PDH_HCOUNTER Counters[ARRAYSIZE(ProcessRows)];
    PDH_STATUS Status;
    PDH_HQUERY Query;
    WCHAR Path[256];
    BOOL Complete = TRUE;
    DWORD Size, i;

    ZeroMemory(Samples, Count * sizeof(*Samples));
    Status = PdhOpenQueryW(NULL, 0, &Query);
    ok(Status == ERROR_SUCCESS, "status 0x%lx\n", Status);
    for (i = 0; i < Count; i++)
    {
        swprintf(Path, ARRAYSIZE(Path), L"\\%ls(*)\\%ls", Object, Rows[i].Name);
        Status = PdhAddCounterW(Query, Path, 0, &Counters[i]);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Path, Status);
        Complete = Complete && Status == ERROR_SUCCESS;
    }
    Status = PdhCollectQueryData(Query);
    ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Object, Status);
    for (i = 0; Complete && i < Count; i++)
    {
        Size = 0;
        Status = PdhGetRawCounterArrayW(Counters[i], &Size, &Samples[i].Count, NULL);
        ok(Status == PDH_MORE_DATA, "%ls: status 0x%lx\n", Rows[i].Name, Status);
        Samples[i].Items = malloc(Size);
        ok(Samples[i].Items != NULL, "no memory\n");
        if (Samples[i].Items == NULL)
        {
            Complete = FALSE;
            break;
        }
        Status = PdhGetRawCounterArrayW(Counters[i], &Size, &Samples[i].Count, Samples[i].Items);
        ok(Status == ERROR_SUCCESS, "%ls: status 0x%lx\n", Rows[i].Name, Status);
        ok(Samples[i].Count == Samples[0].Count, "%ls: %lu instances, first counter %lu\n", Rows[i].Name,
           Samples[i].Count, Samples[0].Count);
        Complete = Status == ERROR_SUCCESS && Samples[i].Count == Samples[0].Count && Samples[i].Count != 0;
    }
    PdhCloseQuery(Query);
    return Complete;
}

static VOID
FreeSamples(
    _In_ SAMPLES *Samples,
    _In_ DWORD Count)
{
    DWORD i;

    for (i = 0; i < Count; i++)
        free(Samples[i].Items);
}

static LONGLONG
ValueOf(
    _In_ const SAMPLES *Samples,
    _In_reads_(Count) const COUNTER_ROW *Rows,
    _In_ DWORD Count,
    _In_ PCWSTR Name,
    _In_ DWORD Position)
{
    DWORD i;

    for (i = 0; i < Count; i++)
    {
        if (wcscmp(Rows[i].Name, Name) == 0)
            return Samples[i].Items[Position].RawValue.FirstValue;
    }
    ok(FALSE, "no counter %ls\n", Name);
    return -1;
}

#define PROCESS_VALUE(Name, Position) ValueOf(Samples, ProcessRows, ARRAYSIZE(ProcessRows), Name, Position)
#define THREAD_VALUE(Name, Position) ValueOf(Samples, ThreadRows, ARRAYSIZE(ThreadRows), Name, Position)

static VOID
CheckChild(
    _In_ const SAMPLES *Samples,
    _In_ const CHILD *Child)
{
    PROCESS_MEMORY_COUNTERS_EX Memory = { sizeof(Memory) };
    FILETIME Created, Exited, Kernel, User;
    ULARGE_INTEGER Start;
    IO_COUNTERS Io;
    DWORD Handles, i;
    PCWSTR Name;

    for (i = 0; i < Samples[0].Count; i++)
    {
        if (PROCESS_VALUE(L"ID Process", i) == Child->Process.dwProcessId)
            break;
    }
    ok(i < Samples[0].Count, "%ls: process %lu not found\n", Child->FileName, Child->Process.dwProcessId);
    if (i == Samples[0].Count)
        return;
    Name = Samples[0].Items[i].szName;
    ok(wcscmp(Name, Child->Instance) == 0, "%ls: instance '%ls'\n", Child->FileName, Name);
    ok(PROCESS_VALUE(L"Creating Process ID", i) == GetCurrentProcessId(), "%ls: creator %I64d\n", Name,
       PROCESS_VALUE(L"Creating Process ID", i));
    ok(PROCESS_VALUE(L"Thread Count", i) == 1, "%ls: %I64d threads\n", Name, PROCESS_VALUE(L"Thread Count", i));
    ok(PROCESS_VALUE(L"Priority Base", i) == 13, "%ls: priority %I64d\n", Name, PROCESS_VALUE(L"Priority Base", i));

    ok(GetProcessTimes(Child->Process.hProcess, &Created, &Exited, &Kernel, &User), "error %lu\n", GetLastError());
    Start.LowPart = Created.dwLowDateTime;
    Start.HighPart = Created.dwHighDateTime;
    ok(PROCESS_VALUE(L"Elapsed Time", i) == (LONGLONG)Start.QuadPart, "%ls: started %I64d, expected %I64u\n", Name,
       PROCESS_VALUE(L"Elapsed Time", i), Start.QuadPart);
    ok(GetProcessHandleCount(Child->Process.hProcess, &Handles), "error %lu\n", GetLastError());
    ok(PROCESS_VALUE(L"Handle Count", i) == Handles, "%ls: %I64d handles, expected %lu\n", Name,
       PROCESS_VALUE(L"Handle Count", i), Handles);
    ok(GetProcessIoCounters(Child->Process.hProcess, &Io), "error %lu\n", GetLastError());
    ok(PROCESS_VALUE(L"IO Read Operations/sec", i) == (LONGLONG)Io.ReadOperationCount, "%ls: %I64d reads\n", Name,
       PROCESS_VALUE(L"IO Read Operations/sec", i));
    ok(PROCESS_VALUE(L"IO Data Bytes/sec", i) == (LONGLONG)(Io.ReadTransferCount + Io.WriteTransferCount),
       "%ls: %I64d bytes\n", Name, PROCESS_VALUE(L"IO Data Bytes/sec", i));
    ok(K32GetProcessMemoryInfo(Child->Process.hProcess, (PROCESS_MEMORY_COUNTERS *)&Memory, sizeof(Memory)),
       "error %lu\n", GetLastError());
    ok(PROCESS_VALUE(L"Private Bytes", i) == Memory.PrivateUsage, "%ls: private %I64d, expected %lu\n", Name,
       PROCESS_VALUE(L"Private Bytes", i), (ULONG)Memory.PrivateUsage);
    ok(PROCESS_VALUE(L"Page Faults/sec", i) == Memory.PageFaultCount, "%ls: %I64d faults, expected %lu\n", Name,
       PROCESS_VALUE(L"Page Faults/sec", i), Memory.PageFaultCount);
    ok(PROCESS_VALUE(L"Pool Nonpaged Bytes", i) == Memory.QuotaNonPagedPoolUsage, "%ls: pool %I64d, expected %lu\n",
       Name, PROCESS_VALUE(L"Pool Nonpaged Bytes", i), (ULONG)Memory.QuotaNonPagedPoolUsage);
}

static VOID
TestProcesses(VOID)
{
    static const PCWSTR Sums[] =
    {
        L"% Processor Time", L"% User Time", L"% Privileged Time", L"Virtual Bytes", L"Working Set Peak",
        L"Working Set", L"Page File Bytes", L"Private Bytes", L"Thread Count", L"Handle Count",
        L"IO Read Operations/sec", L"IO Data Operations/sec", L"IO Write Bytes/sec", L"Working Set - Private",
    };
    SAMPLES Samples[ARRAYSIZE(ProcessRows)];
    LONGLONG Sum;
    DWORD Last, i, j;

    if (!ReadSamples(L"Process", ProcessRows, ARRAYSIZE(ProcessRows), Samples))
    {
        skip("no process data\n");
        FreeSamples(Samples, ARRAYSIZE(Samples));
        return;
    }
    Last = Samples[0].Count - 1;
    ok(wcscmp(Samples[0].Items[0].szName, L"Idle") == 0, "first process '%ls'\n", Samples[0].Items[0].szName);
    ok(PROCESS_VALUE(L"ID Process", 0) == 0, "Idle is process %I64d\n", PROCESS_VALUE(L"ID Process", 0));
    ok(wcscmp(Samples[0].Items[1].szName, L"System") == 0, "second process '%ls'\n", Samples[0].Items[1].szName);
    ok(PROCESS_VALUE(L"ID Process", 1) == 4, "System is process %I64d\n", PROCESS_VALUE(L"ID Process", 1));
    ok(PROCESS_VALUE(L"Elapsed Time", 0) != 0, "Idle has no start time\n");
    ok(PROCESS_VALUE(L"Elapsed Time", 0) == PROCESS_VALUE(L"Elapsed Time", 1), "Idle started %I64d, System %I64d\n",
       PROCESS_VALUE(L"Elapsed Time", 0), PROCESS_VALUE(L"Elapsed Time", 1));
    ok(wcscmp(Samples[0].Items[Last].szName, L"_Total") == 0, "last process '%ls'\n", Samples[0].Items[Last].szName);
    ok(PROCESS_VALUE(L"ID Process", Last) == 0, "_Total is process %I64d\n", PROCESS_VALUE(L"ID Process", Last));
    ok(PROCESS_VALUE(L"Priority Base", Last) == 0, "_Total priority %I64d\n", PROCESS_VALUE(L"Priority Base", Last));
    ok(PROCESS_VALUE(L"Creating Process ID", Last) == 0, "_Total creator %I64d\n",
       PROCESS_VALUE(L"Creating Process ID", Last));
    ok(PROCESS_VALUE(L"Elapsed Time", Last) == Samples[13].Items[Last].RawValue.SecondValue,
       "_Total started %I64d, now %I64d\n", PROCESS_VALUE(L"Elapsed Time", Last),
       Samples[13].Items[Last].RawValue.SecondValue);
    for (i = 0; i < ARRAYSIZE(Sums); i++)
    {
        Sum = 0;
        for (j = 0; j < Last; j++)
            Sum += PROCESS_VALUE(Sums[i], j);
        ok(PROCESS_VALUE(Sums[i], Last) == Sum, "%ls: _Total %I64d, sum %I64d\n", Sums[i],
           PROCESS_VALUE(Sums[i], Last), Sum);
    }
    for (i = 0; i < ARRAYSIZE(Children); i++)
        CheckChild(Samples, &Children[i]);
    FreeSamples(Samples, ARRAYSIZE(Samples));
}

static VOID
TestThreads(VOID)
{
    SAMPLES Samples[ARRAYSIZE(ThreadRows)];
    LONGLONG Sum = 0;
    WCHAR Name[MAX_PATH];
    DWORD Last, i, j;

    if (!ReadSamples(L"Thread", ThreadRows, ARRAYSIZE(ThreadRows), Samples))
    {
        skip("no thread data\n");
        FreeSamples(Samples, ARRAYSIZE(Samples));
        return;
    }
    Last = Samples[0].Count - 1;
    ok(wcscmp(Samples[0].Items[0].szName, L"Idle/0") == 0, "first thread '%ls'\n", Samples[0].Items[0].szName);
    ok(THREAD_VALUE(L"Elapsed Time", 0) == 0, "Idle/0 started %I64d\n", THREAD_VALUE(L"Elapsed Time", 0));
    ok(wcscmp(Samples[0].Items[Last].szName, L"_Total/_Total") == 0, "last thread '%ls'\n",
       Samples[0].Items[Last].szName);
    for (i = 0; i < Last; i++)
        Sum += THREAD_VALUE(L"% Processor Time", i);
    ok(THREAD_VALUE(L"% Processor Time", Last) == Sum, "_Total %I64d, sum %I64d\n",
       THREAD_VALUE(L"% Processor Time", Last), Sum);
    ok(THREAD_VALUE(L"ID Process", Last) == 0, "_Total is of process %I64d\n", THREAD_VALUE(L"ID Process", Last));
    ok(THREAD_VALUE(L"ID Thread", Last) == 0, "_Total is thread %I64d\n", THREAD_VALUE(L"ID Thread", Last));
    ok(THREAD_VALUE(L"Thread State", Last) == 0, "_Total state %I64d\n", THREAD_VALUE(L"Thread State", Last));
    for (i = 0; i < ARRAYSIZE(Children); i++)
    {
        for (j = 0; j < Last; j++)
        {
            if (THREAD_VALUE(L"ID Thread", j) == Children[i].Process.dwThreadId)
                break;
        }
        ok(j < Last, "%ls: thread %lu not found\n", Children[i].FileName, Children[i].Process.dwThreadId);
        if (j == Last)
            continue;
        swprintf(Name, ARRAYSIZE(Name), L"%ls/0", Children[i].Instance);
        ok(wcscmp(Samples[0].Items[j].szName, Name) == 0, "thread '%ls', expected '%ls'\n",
           Samples[0].Items[j].szName, Name);
        ok(THREAD_VALUE(L"ID Process", j) == Children[i].Process.dwProcessId, "%ls: process %I64d\n", Name,
           THREAD_VALUE(L"ID Process", j));
        ok(THREAD_VALUE(L"Priority Base", j) == 13, "%ls: priority %I64d\n", Name, THREAD_VALUE(L"Priority Base", j));
        ok(THREAD_VALUE(L"Thread State", j) == 5, "%ls: state %I64d\n", Name, THREAD_VALUE(L"Thread State", j));
        ok(THREAD_VALUE(L"Thread Wait Reason", j) == 5, "%ls: wait reason %I64d\n", Name,
           THREAD_VALUE(L"Thread Wait Reason", j));
        ok(THREAD_VALUE(L"Start Address", j) == 0, "%ls: start address %I64d\n", Name,
           THREAD_VALUE(L"Start Address", j));
        ok(THREAD_VALUE(L"Elapsed Time", j) != 0, "%ls: no start time\n", Name);
    }
    FreeSamples(Samples, ARRAYSIZE(Samples));
}

START_TEST(ProcessData)
{
    WCHAR Self[MAX_PATH], Folder[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    BOOL Ready = TRUE;
    DWORD i;

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    GetTempPathW(ARRAYSIZE(Folder), Folder);
    for (i = 0; i < ARRAYSIZE(Children); i++)
    {
        swprintf(Children[i].Path, ARRAYSIZE(Children[i].Path), L"%ls%ls", Folder, Children[i].FileName);
        Ready = Ready && CopyFileW(Self, Children[i].Path, FALSE) &&
                CreateProcessW(Children[i].Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED | HIGH_PRIORITY_CLASS, NULL,
                               NULL, &Startup, &Children[i].Process);
        ok(Ready, "%ls: error %lu\n", Children[i].Path, GetLastError());
    }
    if (Ready)
    {
        TestCounters(L"Process", L"System", ProcessRows, ARRAYSIZE(ProcessRows));
        TestCounters(L"Thread", L"System/0", ThreadRows, ARRAYSIZE(ThreadRows));
        TestProcesses();
        TestThreads();
    }
    for (i = 0; i < ARRAYSIZE(Children); i++)
    {
        if (Children[i].Process.hProcess != NULL)
        {
            TerminateProcess(Children[i].Process.hProcess, 0);
            WaitForSingleObject(Children[i].Process.hProcess, INFINITE);
            CloseHandle(Children[i].Process.hThread);
            CloseHandle(Children[i].Process.hProcess);
        }
        DeleteFileW(Children[i].Path);
    }
}
