/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the functions that query and change a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <stdio.h>
#include <ndk/psfuncs.h>

#define UNTOUCHED 0xdeadbeef
#define PATTERN 0x55555555

#define HARD_MINIMUM_ON 1
#define HARD_MINIMUM_OFF 2
#define HARD_MAXIMUM_ON 4
#define HARD_MAXIMUM_OFF 8

typedef HRESULT (WINAPI *PGET_MACHINE_ATTRIBUTES)(USHORT, MACHINE_ATTRIBUTES *);
typedef BOOL (WINAPI *PIS_WOW64_PROCESS2)(HANDLE, USHORT *, USHORT *);

typedef enum
{
    QueryTimes,
    QueryAffinity,
    QueryBoost,
    QueryHandles,
    QueryWorkingSet,
    QueryWorkingSetEx,
    QueryId,
    QueryIo,
    QueryExitCode,
    QueryClass,
    QueryCritical,
    QueryUpdateMode,
    QueryWow64,
    QueryMemory,
    FlushCode,
    WriteMemory,
    QueryLast
} QUERY;

static const char *const QueryNames[] =
{
    "times", "affinity", "boost", "handles", "working set", "working set ex", "id", "io", "exit code", "class",
    "critical", "update mode", "wow64", "read", "flush", "write"
};

static DWORD RunQuery(QUERY Query, HANDLE Process, DWORD *Error)
{
    static ULONG64 Source, Target;
    ULONG64 Out[16];
    PVOID Data = Out;
    DWORD Result = 0;

    memset(Out, 0x55, sizeof(Out));
    SetLastError(UNTOUCHED);
    switch (Query)
    {
        case QueryTimes:
            Result = GetProcessTimes(Process, Data, (PVOID)(Out + 1), (PVOID)(Out + 2), (PVOID)(Out + 3));
            break;
        case QueryAffinity:
            Result = GetProcessAffinityMask(Process, Data, (PVOID)(Out + 1));
            break;
        case QueryBoost:
            Result = GetProcessPriorityBoost(Process, Data);
            break;
        case QueryHandles:
            Result = GetProcessHandleCount(Process, Data);
            break;
        case QueryWorkingSet:
            Result = GetProcessWorkingSetSize(Process, Data, (PVOID)(Out + 1));
            break;
        case QueryWorkingSetEx:
            Result = GetProcessWorkingSetSizeEx(Process, Data, (PVOID)(Out + 1), (PVOID)(Out + 2));
            break;
        case QueryId:
            Result = GetProcessId(Process);
            break;
        case QueryIo:
            Result = GetProcessIoCounters(Process, Data);
            break;
        case QueryExitCode:
            Result = GetExitCodeProcess(Process, Data);
            break;
        case QueryClass:
            Result = GetPriorityClass(Process);
            break;
        case QueryCritical:
            Result = IsProcessCritical(Process, Data);
            break;
        case QueryUpdateMode:
            Result = QueryProcessAffinityUpdateMode(Process, Data);
            break;
        case QueryWow64:
            Result = IsWow64Process(Process, Data);
            break;
        case QueryMemory:
            Result = ReadProcessMemory(Process, &Source, Data, sizeof(Source), NULL);
            break;
        case FlushCode:
            Result = FlushInstructionCache(Process, &Source, sizeof(Source));
            break;
        case WriteMemory:
            Result = WriteProcessMemory(Process, &Target, "abcdefg", sizeof(Target), NULL);
            break;
        default:
            break;
    }
    *Error = GetLastError();
    return Result;
}

static void CheckQueries(const char *Name, HANDLE Process, DWORD InfoError, DWORD ReadError, DWORD FlushError, DWORD WriteError)
{
    QUERY Query;

    for (Query = QueryTimes; Query < QueryLast; Query++)
    {
        DWORD Error, Expected = InfoError, Result = RunQuery(Query, Process, &Error);

        if (Query == QueryMemory)
            Expected = ReadError;
        else if (Query == FlushCode)
            Expected = FlushError;
        else if (Query == WriteMemory)
            Expected = WriteError;
        else if (Query == QueryWow64 && !Process)
            Expected = UNTOUCHED;
        ok(!!Result == (Expected == UNTOUCHED), "%s, %s: got %lu, error %lu\n", Name, QueryNames[Query], Result, Error);
        ok(Error == Expected, "%s, %s: got error %lu, expected %lu\n", Name, QueryNames[Query], Error, Expected);
    }
}

static HANDLE StartChild(const char *Argument, DWORD Flags, PROCESS_INFORMATION *Info)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    char Image[MAX_PATH], Command[MAX_PATH + 64];
    BOOL Result;

    GetModuleFileNameA(NULL, Image, RTL_NUMBER_OF(Image));
    sprintf(Command, "\"%s\" ProcessFunctions %s", Image, Argument);
    Result = CreateProcessA(NULL, Command, NULL, NULL, FALSE, Flags, NULL, NULL, &Startup, Info);
    ok(Result, "CreateProcess failed with %lu\n", GetLastError());
    return Result ? Info->hProcess : NULL;
}

static void TestHandles(void)
{
    DWORD Id = GetCurrentProcessId(), Code = 0;
    PROCESS_INFORMATION Info;
    HANDLE Process;

    CheckQueries("self", GetCurrentProcess(), UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED);
    CheckQueries("no handle", NULL, ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    CheckQueries("bad handle", (HANDLE)0x44444, ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    CheckQueries("thread", GetCurrentThread(), ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE, ERROR_INVALID_HANDLE);

    Process = OpenProcess(PROCESS_ALL_ACCESS, FALSE, Id);
    CheckQueries("all access", Process, UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED);
    CloseHandle(Process);
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Id);
    CheckQueries("limited", Process, UNTOUCHED, ERROR_ACCESS_DENIED, ERROR_ACCESS_DENIED, ERROR_ACCESS_DENIED);
    CloseHandle(Process);
    Process = OpenProcess(SYNCHRONIZE, FALSE, Id);
    CheckQueries("synchronize", Process, ERROR_ACCESS_DENIED, ERROR_ACCESS_DENIED, ERROR_ACCESS_DENIED, ERROR_ACCESS_DENIED);
    CloseHandle(Process);

    if (!StartChild("exit", 0, &Info))
        return;
    WaitForSingleObject(Info.hProcess, INFINITE);
    CheckQueries("ended", Info.hProcess, UNTOUCHED, ERROR_PARTIAL_COPY, UNTOUCHED, ERROR_ACCESS_DENIED);
    SetLastError(UNTOUCHED);
    ok(!TerminateProcess(Info.hProcess, 5), "An ended process was ended again\n");
    ok_err(ERROR_ACCESS_DENIED);
    ok(GetExitCodeProcess(Info.hProcess, &Code) && Code == 77, "Got exit code %lu\n", Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

static void TestOpen(void)
{
    static const struct
    {
        const char *Name;
        DWORD Access, Id, Error;
    } Tests[] =
    {
        { "idle process", PROCESS_QUERY_LIMITED_INFORMATION, 0, ERROR_INVALID_PARAMETER },
        { "missing process", PROCESS_QUERY_LIMITED_INFORMATION, 0xfffffff0, ERROR_INVALID_PARAMETER },
    };
    HANDLE Process;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        SetLastError(UNTOUCHED);
        Process = OpenProcess(Tests[i].Access, FALSE, Tests[i].Id);
        ok(!Process && GetLastError() == Tests[i].Error, "%s: got %p, error %lu\n", Tests[i].Name, Process, GetLastError());
    }

    SetLastError(UNTOUCHED);
    ok(!OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentThreadId()), "A thread id opened a process\n");
    ok_err(ERROR_INVALID_PARAMETER);
    SetLastError(UNTOUCHED);
    ok(!OpenProcess(0, FALSE, GetCurrentProcessId()), "No access gave a handle\n");
    ok_err(ERROR_ACCESS_DENIED);
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentProcessId() + 1);
    ok(Process && GetProcessId(Process) == GetCurrentProcessId(), "The low bits of a process id counted\n");
    CloseHandle(Process);

    SetLastError(UNTOUCHED);
    ok(!TerminateProcess(NULL, 5), "Ending no process succeeded\n");
    ok_err(ERROR_INVALID_HANDLE);
}

static void TestAffinity(void)
{
    HANDLE Process = GetCurrentProcess(), Real = OpenProcess(PROCESS_ALL_ACCESS, FALSE, GetCurrentProcessId());
    DWORD_PTR Mask, System, New;
    DWORD Flags, Mode;

    ok(GetProcessAffinityMask(Process, &Mask, &System), "Got error %lu\n", GetLastError());
    ok(Mask && !(Mask & ~System), "Got masks %Ix and %Ix\n", (size_t)Mask, (size_t)System);
    SetLastError(UNTOUCHED);
    ok(!SetProcessAffinityMask(Process, 0), "No processor was accepted\n");
    ok_err(ERROR_INVALID_PARAMETER);
    if (!(System & ((DWORD_PTR)1 << (sizeof(DWORD_PTR) * 8 - 1))))
    {
        SetLastError(UNTOUCHED);
        ok(!SetProcessAffinityMask(Process, (DWORD_PTR)1 << (sizeof(DWORD_PTR) * 8 - 1)), "A missing processor was accepted\n");
        ok_err(ERROR_INVALID_PARAMETER);
    }
    ok(SetProcessAffinityMask(Process, 1), "Got error %lu\n", GetLastError());
    ok(GetProcessAffinityMask(Process, &New, &System) && New == 1, "Got mask %Ix\n", (size_t)New);
    ok(SetProcessAffinityMask(Process, Mask), "Got error %lu\n", GetLastError());

    New = 0;
    ok(GetProcessAffinityMask(Process, &New, &New) && New == System,
       "Got mask %Ix, expected %Ix\n", (size_t)New, (size_t)System);

    for (Mode = 2; Mode < 4; Mode++)
    {
        SetLastError(UNTOUCHED);
        ok(!SetProcessAffinityUpdateMode(Process, Mode), "Mode %lu was accepted\n", Mode);
        ok_err(ERROR_INVALID_PARAMETER);
    }
    SetLastError(UNTOUCHED);
    ok(!SetProcessAffinityUpdateMode(Real, 0), "A real handle was accepted\n");
    ok_err(ERROR_INVALID_PARAMETER);
    ok(SetProcessAffinityUpdateMode(Process, 0), "Got error %lu\n", GetLastError());
    ok(QueryProcessAffinityUpdateMode(Process, &Flags) && !Flags, "Got mode %lx\n", Flags);
    ok(QueryProcessAffinityUpdateMode(Process, NULL), "Got error %lu\n", GetLastError());
    CloseHandle(Real);
}

static void TestBoost(void)
{
    static const BOOL Values[] = { 0, 0x100, 1, 0 };
    BOOL Disabled;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Values); i++)
    {
        ok(SetProcessPriorityBoost(GetCurrentProcess(), Values[i]), "Got error %lu\n", GetLastError());
        ok(GetProcessPriorityBoost(GetCurrentProcess(), &Disabled) && Disabled == !!Values[i], "%d: got %d\n", Values[i], Disabled);
    }
}

static void TestWorkingSet(void)
{
    static const struct
    {
        SIZE_T Minimum, Maximum;
        DWORD Flags, Error;
        SIZE_T NewMinimum, NewMaximum;
        DWORD NewFlags;
    } Tests[] =
    {
        { 0x50000, 0x159000, 0, 0, 0x50000, 0x159000, 10 },
        { 0, 0, 0, ERROR_INVALID_PARAMETER, 0x50000, 0x159000, 10 },
        { 0x50000, 0, 0, ERROR_INVALID_PARAMETER, 0x50000, 0x159000, 10 },
        { 0x159000, 0x50000, 0, ERROR_INVALID_PARAMETER, 0x50000, 0x159000, 10 },
        { ~(SIZE_T)0, 0, 0, ERROR_INVALID_PARAMETER, 0x50000, 0x159000, 10 },
        { ~(SIZE_T)0, ~(SIZE_T)0, 0, 0, 0x50000, 0x159000, 10 },
        { 0x1000, 0x2000, 0, 0, 0x15000, 0x15000, 10 },
        { 0x50000, 0x50000, 0, 0, 0x50000, 0x50000, 10 },
        { 0x50001, 0x159001, 0, 0, 0x50000, 0x159000, 10 },
        { 0x50000, 0x159000, HARD_MINIMUM_ON, 0, 0x50000, 0x159000, 9 },
        { 0x50000, 0x159000, 0, 0, 0x50000, 0x159000, 9 },
        { 0x50000, 0x159000, HARD_MINIMUM_OFF, 0, 0x50000, 0x159000, 10 },
        { 0x50000, 0x159000, HARD_MAXIMUM_ON, 0, 0x50000, 0x159000, 6 },
        { 0x50000, 0x159000, HARD_MAXIMUM_OFF, 0, 0x50000, 0x159000, 10 },
        { 0x50000, 0x159000, 3, ERROR_INVALID_PARAMETER, 0x50000, 0x159000, 10 },
        { 0x50000, 0x159000, 12, ERROR_INVALID_PARAMETER, 0x50000, 0x159000, 10 },
        { 0x50000, 0x159000, 5, 0, 0x50000, 0x159000, 5 },
        { 0x50000, 0x159000, 10, 0, 0x50000, 0x159000, 10 },
        { 0x50000, 0x159000, 0x10, 0, 0x50000, 0x159000, 10 },
    };
    SIZE_T Minimum, Maximum;
    DWORD Flags, Error;
    BOOL Result;
    ULONG i;

    ok(GetProcessWorkingSetSizeEx(GetCurrentProcess(), &Minimum, &Maximum, &Flags) && Flags == 10, "Got flags %lx\n", Flags);
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        SetLastError(UNTOUCHED);
        Result = SetProcessWorkingSetSizeEx(GetCurrentProcess(), Tests[i].Minimum, Tests[i].Maximum, Tests[i].Flags);
        Error = GetLastError();
        ok(Result == !Tests[i].Error && Error == (Tests[i].Error ? Tests[i].Error : UNTOUCHED), "%lu: got %d, error %lu\n", i, Result, Error);
        ok(GetProcessWorkingSetSizeEx(GetCurrentProcess(), &Minimum, &Maximum, &Flags), "%lu: got error %lu\n", i, GetLastError());
        ok(Minimum == Tests[i].NewMinimum && Maximum == Tests[i].NewMaximum, "%lu: got %Ix to %Ix\n",
           i, (size_t)Minimum, (size_t)Maximum);
        ok(Flags == Tests[i].NewFlags, "%lu: got flags %lx\n", i, Flags);
    }
}

static void CheckClass(DWORD Class, DWORD Error, DWORD Now)
{
    BOOL Result;

    SetLastError(UNTOUCHED);
    Result = SetPriorityClass(GetCurrentProcess(), Class);
    ok(Result == (Error == UNTOUCHED) && GetLastError() == Error, "Class %lx: got %d, error %lu\n", Class, Result, GetLastError());
    ok(GetPriorityClass(GetCurrentProcess()) == Now, "Class %lx: now %lx\n", Class, GetPriorityClass(GetCurrentProcess()));
}

static ULONG QueryProcessValue(PROCESSINFOCLASS Class)
{
    ULONG Value = PATTERN;
    NTSTATUS Status = NtQueryInformationProcess(NtCurrentProcess(), Class, &Value, sizeof(Value), NULL);

    ok(Status == STATUS_SUCCESS, "Class %u: got status %lx\n", Class, Status);
    return Value;
}

static void CheckBackground(int Line, ULONG Io, ULONG Page, UCHAR Class)
{
    PROCESS_PRIORITY_CLASS Priority = { 0 };

    ok_(__FILE__, Line)(QueryProcessValue(ProcessIoPriority) == Io, "Got I/O priority %lu\n", QueryProcessValue(ProcessIoPriority));
    ok_(__FILE__, Line)(QueryProcessValue(ProcessPagePriority) == Page, "Got page priority %lu\n", QueryProcessValue(ProcessPagePriority));
    NtQueryInformationProcess(NtCurrentProcess(), ProcessPriorityClass, &Priority, sizeof(Priority), NULL);
    ok_(__FILE__, Line)(Priority.PriorityClass == Class, "Got class %u\n", Priority.PriorityClass);
}

static void TestPriorityClass(void)
{
    ULONG Low = 0, Normal = 2;
    PROCESS_INFORMATION Info;
    HANDLE Real;

    CheckClass(IDLE_PRIORITY_CLASS, UNTOUCHED, IDLE_PRIORITY_CLASS);
    CheckClass(BELOW_NORMAL_PRIORITY_CLASS, UNTOUCHED, BELOW_NORMAL_PRIORITY_CLASS);
    CheckClass(NORMAL_PRIORITY_CLASS, UNTOUCHED, NORMAL_PRIORITY_CLASS);
    CheckClass(ABOVE_NORMAL_PRIORITY_CLASS, UNTOUCHED, ABOVE_NORMAL_PRIORITY_CLASS);
    CheckClass(HIGH_PRIORITY_CLASS, UNTOUCHED, HIGH_PRIORITY_CLASS);
    CheckClass(0, ERROR_INVALID_PARAMETER, HIGH_PRIORITY_CLASS);
    CheckClass(1, ERROR_INVALID_PARAMETER, HIGH_PRIORITY_CLASS);
    CheckClass(IDLE_PRIORITY_CLASS | NORMAL_PRIORITY_CLASS, UNTOUCHED, IDLE_PRIORITY_CLASS);
    CheckClass(PROCESS_MODE_BACKGROUND_BEGIN | NORMAL_PRIORITY_CLASS, UNTOUCHED, NORMAL_PRIORITY_CLASS);
    CheckClass(PROCESS_MODE_BACKGROUND_END, ERROR_PROCESS_MODE_NOT_BACKGROUND, NORMAL_PRIORITY_CLASS);
    CheckBackground(__LINE__, 2, 5, PROCESS_PRIORITY_CLASS_NORMAL);
    CheckClass(PROCESS_MODE_BACKGROUND_BEGIN, UNTOUCHED, NORMAL_PRIORITY_CLASS);
    CheckBackground(__LINE__, 0, 1, PROCESS_PRIORITY_CLASS_INVALID);
    CheckClass(PROCESS_MODE_BACKGROUND_BEGIN, ERROR_PROCESS_MODE_ALREADY_BACKGROUND, NORMAL_PRIORITY_CLASS);
    CheckClass(HIGH_PRIORITY_CLASS, UNTOUCHED, HIGH_PRIORITY_CLASS);
    CheckBackground(__LINE__, 0, 1, PROCESS_PRIORITY_CLASS_HIGH);
    CheckClass(PROCESS_MODE_BACKGROUND_END, UNTOUCHED, NORMAL_PRIORITY_CLASS);
    CheckBackground(__LINE__, 2, 5, PROCESS_PRIORITY_CLASS_INVALID);
    CheckClass(PROCESS_MODE_BACKGROUND_END, ERROR_PROCESS_MODE_NOT_BACKGROUND, NORMAL_PRIORITY_CLASS);

    /* What the process had before comes back */
    ok_ntstatus(NtSetInformationProcess(NtCurrentProcess(), ProcessIoPriority, &Low, sizeof(Low)), STATUS_SUCCESS);
    CheckClass(PROCESS_MODE_BACKGROUND_BEGIN, UNTOUCHED, NORMAL_PRIORITY_CLASS);
    CheckClass(PROCESS_MODE_BACKGROUND_END, UNTOUCHED, NORMAL_PRIORITY_CLASS);
    CheckBackground(__LINE__, 0, 5, PROCESS_PRIORITY_CLASS_INVALID);
    ok_ntstatus(NtSetInformationProcess(NtCurrentProcess(), ProcessIoPriority, &Normal, sizeof(Normal)), STATUS_SUCCESS);

    Real = OpenProcess(PROCESS_ALL_ACCESS, FALSE, GetCurrentProcessId());
    ok(SetPriorityClass(Real, PROCESS_MODE_BACKGROUND_BEGIN), "Got error %lu\n", GetLastError());
    ok(SetPriorityClass(Real, PROCESS_MODE_BACKGROUND_END), "Got error %lu\n", GetLastError());
    CloseHandle(Real);
    CheckClass(NORMAL_PRIORITY_CLASS, UNTOUCHED, NORMAL_PRIORITY_CLASS);

    SetLastError(UNTOUCHED);
    ok(!SetPriorityClass(NULL, NORMAL_PRIORITY_CLASS), "No process was accepted\n");
    ok_err(ERROR_INVALID_HANDLE);
    SetLastError(UNTOUCHED);
    ok(!SetPriorityClass(NULL, PROCESS_MODE_BACKGROUND_BEGIN), "No process was accepted\n");
    ok_err(ERROR_INVALID_PARAMETER);
    Real = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentProcessId());
    SetLastError(UNTOUCHED);
    ok(!SetPriorityClass(Real, NORMAL_PRIORITY_CLASS), "A handle that can only query was accepted\n");
    ok_err(ERROR_ACCESS_DENIED);
    CloseHandle(Real);

    if (!StartChild("exit", CREATE_SUSPENDED, &Info))
        return;
    SetLastError(UNTOUCHED);
    ok(!SetPriorityClass(Info.hProcess, PROCESS_MODE_BACKGROUND_BEGIN), "Another process went to the background\n");
    ok_err(ERROR_INVALID_PARAMETER);
    ok(SetPriorityClass(Info.hProcess, IDLE_PRIORITY_CLASS), "Got error %lu\n", GetLastError());
    ok(GetPriorityClass(Info.hProcess) == IDLE_PRIORITY_CLASS, "Got class %lx\n", GetPriorityClass(Info.hProcess));
    TerminateProcess(Info.hProcess, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

static void TestShutdown(void)
{
    static const DWORD Levels[] = { 0, 0x100, 0x4ff, 0x500, 0xffffffff, 0x280 };
    DWORD Level, Flags;
    ULONG i;

    ok(GetProcessShutdownParameters(&Level, &Flags) && Level == 0x280 && !Flags, "Got level %lx, flags %lx\n", Level, Flags);
    for (i = 0; i < RTL_NUMBER_OF(Levels); i++)
    {
        ok(SetProcessShutdownParameters(Levels[i], 0), "%lx: got error %lu\n", Levels[i], GetLastError());
        ok(GetProcessShutdownParameters(&Level, &Flags) && Level == Levels[i] && !Flags, "%lx: got level %lx, flags %lx\n", Levels[i], Level, Flags);
    }
    ok(SetProcessShutdownParameters(0x280, SHUTDOWN_NORETRY), "Got error %lu\n", GetLastError());
    for (i = 2; i < 5; i++)
    {
        SetLastError(UNTOUCHED);
        ok(!SetProcessShutdownParameters(0x290, i), "Flags %lu were accepted\n", i);
        ok_err(ERROR_SYSTEM_SHUTDOWN);
        ok(GetProcessShutdownParameters(&Level, &Flags) && Level == 0x280 && Flags == SHUTDOWN_NORETRY, "Got level %lx, flags %lx\n", Level, Flags);
    }
    SetProcessShutdownParameters(0x280, 0);
}

static void TestIds(void)
{
    static const DWORD Missing[] = { 0, 0xffffff0 };
    DWORD Session, Version;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Missing); i++)
    {
        Session = PATTERN;
        SetLastError(UNTOUCHED);
        ok(!ProcessIdToSessionId(Missing[i], &Session) && Session == PATTERN, "%lx: got session %lx\n", Missing[i], Session);
        ok_err(ERROR_INVALID_PARAMETER);
    }
    SetLastError(UNTOUCHED);
    ok(!ProcessIdToSessionId(GetCurrentProcessId(), NULL), "No room for the session was accepted\n");
    ok_err(ERROR_INVALID_PARAMETER);

    SetLastError(UNTOUCHED);
    Version = GetProcessVersion(0);
    ok(Version && Version == GetProcessVersion(GetCurrentProcessId()), "Got version %lx\n", Version);
    ok_err(UNTOUCHED);
    ok(!GetProcessVersion(0xffffff0), "A missing process has a version\n");
    ok_err(ERROR_INVALID_PARAMETER);
}

static void TestMachines(void)
{
    static const USHORT Unknown[] = { 0, 0x1c2, 0x1234 };
    HMODULE Module = GetModuleHandleW(L"kernel32");
    PGET_MACHINE_ATTRIBUTES Attributes = (PVOID)GetProcAddress(Module, "GetMachineTypeAttributes");
    PIS_WOW64_PROCESS2 IsWow64Process2 = (PVOID)GetProcAddress(Module, "IsWow64Process2");
    MACHINE_ATTRIBUTES Found;
    USHORT Process, Native;
    BOOL Supported;
    ULONG i;

    if (!Attributes || !IsWow64Process2)
    {
        skip("The machine functions are missing\n");
        return;
    }
    ok(IsWow64Process2(GetCurrentProcess(), &Process, &Native), "Got error %lu\n", GetLastError());
    Found = 0;
    ok_hr(Attributes(Native, &Found), S_OK);
    ok(Found == (UserEnabled | KernelEnabled), "The native machine has attributes %x\n", Found);
    for (i = 0; i < RTL_NUMBER_OF(Unknown); i++)
    {
        Found = (MACHINE_ATTRIBUTES)7;
        ok_hr(Attributes(Unknown[i], &Found), S_OK);
        ok(!Found, "Machine %x has attributes %x\n", Unknown[i], Found);
        Supported = 7;
        ok_hr(IsWow64GuestMachineSupported(Unknown[i], &Supported), S_OK);
        ok(!Supported, "Machine %x is supported\n", Unknown[i]);
    }
    Supported = 7;
    ok_hr(IsWow64GuestMachineSupported(Native, &Supported), S_OK);
    ok(!Supported, "The native machine is a guest\n");
    Process = Native = 0x5555;
    ok(IsWow64Process2(NULL, &Process, &Native) && !Process, "Got machine %x, error %lu\n", Process, GetLastError());
}

static void TestMemory(void)
{
    static const struct
    {
        DWORD Protection, WriteError;
        SIZE_T Written;
        DWORD CrossError, ReadError, After;
    } Tests[] =
    {
        { PAGE_NOACCESS, ERROR_NOACCESS, 0x77, ERROR_PARTIAL_COPY, ERROR_PARTIAL_COPY, PAGE_NOACCESS },
        { PAGE_READONLY, ERROR_NOACCESS, 0x77, ERROR_PARTIAL_COPY, UNTOUCHED, PAGE_READONLY },
        { PAGE_READWRITE, UNTOUCHED, 4, UNTOUCHED, UNTOUCHED, PAGE_READWRITE },
        { PAGE_EXECUTE, UNTOUCHED, 4, ERROR_PARTIAL_COPY, UNTOUCHED, PAGE_EXECUTE },
        { PAGE_EXECUTE_READ, UNTOUCHED, 4, ERROR_PARTIAL_COPY, UNTOUCHED, PAGE_EXECUTE_READ },
        { PAGE_EXECUTE_READWRITE, UNTOUCHED, 4, UNTOUCHED, UNTOUCHED, PAGE_EXECUTE_READWRITE },
        { PAGE_READWRITE | PAGE_GUARD, ERROR_PARTIAL_COPY, 0, ERROR_PARTIAL_COPY, ERROR_PARTIAL_COPY, PAGE_READWRITE },
    };
    PBYTE Base = VirtualAlloc(NULL, 0x3000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    HANDLE Process = GetCurrentProcess();
    MEMORY_BASIC_INFORMATION Memory;
    BYTE Buffer[0x200] = { 0 };
    DWORD Old, Error;
    SIZE_T Count;
    BOOL Result;
    ULONG i;

    ok(Base != NULL, "VirtualAlloc failed with %lu\n", GetLastError());
    if (!Base)
        return;
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        VirtualProtect(Base + 0x1000, 0x1000, Tests[i].Protection, &Old);
        Count = 0x77;
        SetLastError(UNTOUCHED);
        Result = WriteProcessMemory(Process, Base + 0x1010, "abc", 4, &Count);
        Error = GetLastError();
        ok(Result == (Tests[i].WriteError == UNTOUCHED) && Error == Tests[i].WriteError, "%lx: write gave %d, error %lu\n", Tests[i].Protection, Result, Error);
        ok(Count == Tests[i].Written, "%lx: wrote %Ix\n", Tests[i].Protection, (size_t)Count);
        VirtualQuery(Base + 0x1000, &Memory, sizeof(Memory));
        ok(Memory.Protect == Tests[i].After, "%lx: protection is now %lx\n", Tests[i].Protection, Memory.Protect);

        VirtualProtect(Base + 0x1000, 0x1000, Tests[i].Protection, &Old);
        Count = 0x77;
        SetLastError(UNTOUCHED);
        Result = WriteProcessMemory(Process, Base + 0xf00, Buffer, sizeof(Buffer), &Count);
        Error = GetLastError();
        ok(Result == (Tests[i].CrossError == UNTOUCHED) && Error == Tests[i].CrossError, "%lx: write into two pages gave %d, error %lu\n", Tests[i].Protection, Result, Error);
        ok(Count == (Result ? 0x200 : 0x100), "%lx: wrote %Ix into two pages\n", Tests[i].Protection, (size_t)Count);

        VirtualProtect(Base + 0x1000, 0x1000, Tests[i].Protection, &Old);
        Count = 0x77;
        SetLastError(UNTOUCHED);
        Result = ReadProcessMemory(Process, Base + 0x1010, Buffer, 4, &Count);
        Error = GetLastError();
        ok(Result == (Tests[i].ReadError == UNTOUCHED) && Error == Tests[i].ReadError, "%lx: read gave %d, error %lu\n", Tests[i].Protection, Result, Error);
        ok(Count == (Result ? 4 : 0), "%lx: read %Ix\n", Tests[i].Protection, (size_t)Count);
    }
    VirtualProtect(Base, 0x3000, PAGE_READWRITE, &Old);

    VirtualProtect(Base + 0x1000, 0x1000, PAGE_NOACCESS, &Old);
    SetLastError(UNTOUCHED);
    ok(FlushInstructionCache(Process, Base + 0x1000, 0x1000), "no access: error %lu\n", GetLastError());
    ok(FlushInstructionCache(Process, Base, 0x3000), "around no access: error %lu\n", GetLastError());
    VirtualFree(Base + 0x1000, 0x1000, MEM_DECOMMIT);
    ok(FlushInstructionCache(Process, Base + 0x1000, 0x1000), "reserved: error %lu\n", GetLastError());
    ok(FlushInstructionCache(Process, Base, 0x3000), "around reserved: error %lu\n", GetLastError());
    ok_err(UNTOUCHED);
    ok(VirtualAlloc(Base + 0x1000, 0x1000, MEM_COMMIT, PAGE_READWRITE) == Base + 0x1000, "error %lu\n", GetLastError());

    Count = 0x77;
    SetLastError(UNTOUCHED);
    ok(WriteProcessMemory(Process, Base, "abc", 0, &Count) && !Count, "Got count %Ix, error %lu\n",
       (size_t)Count, GetLastError());
    Count = 0x77;
    SetLastError(UNTOUCHED);
    ok(!WriteProcessMemory(Process, (PVOID)0x10, "abc", 0, &Count) && Count == 0x77, "Got count %Ix\n", (size_t)Count);
    ok_err(ERROR_NOACCESS);
    SetLastError(UNTOUCHED);
    ok(!WriteProcessMemory(Process, (PVOID)0x10, "abc", 4, &Count) && Count == 0x77, "Got count %Ix\n", (size_t)Count);
    ok_err(ERROR_NOACCESS);
    SetLastError(UNTOUCHED);
    ok(!WriteProcessMemory(Process, Base, (PVOID)0x10, 4, &Count) && !Count, "Got count %Ix\n", (size_t)Count);
    ok_err(ERROR_PARTIAL_COPY);
    SetLastError(UNTOUCHED);
    ok(!ReadProcessMemory(Process, (PVOID)0x10, Buffer, 4, &Count) && !Count, "Got count %Ix\n", (size_t)Count);
    ok_err(ERROR_PARTIAL_COPY);

    VirtualFree(Base + 0x2000, 0x1000, MEM_DECOMMIT);
    Count = 0x77;
    SetLastError(UNTOUCHED);
    ok(!WriteProcessMemory(Process, Base + 0x1ff0, Buffer, 0x20, &Count) && Count == 0x10, "Got count %Ix\n",
       (size_t)Count);
    ok_err(ERROR_PARTIAL_COPY);
    VirtualFree(Base, 0, MEM_RELEASE);
}

START_TEST(ProcessFunctions)
{
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);

    if (Count >= 3)
        ExitProcess(77);

    TestHandles();
    TestOpen();
    TestAffinity();
    TestBoost();
    TestWorkingSet();
    TestPriorityClass();
    TestShutdown();
    TestIds();
    TestMachines();
    TestMemory();
}
