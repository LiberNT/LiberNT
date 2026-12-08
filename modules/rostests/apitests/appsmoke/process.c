/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests process start, environment and DLL directory inheritance and termination in an address wait
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "appsmoke.h"

#define PROBE_DLL L"apsmkdir.dll"
#define CHILD_COUNT 16
#define FAIRNESS_WINDOW_MS 500

typedef LONG NTSTATUS;
typedef NTSTATUS (NTAPI *RTL_WAIT_ON_ADDRESS)(const void *, const void *, SIZE_T, const LARGE_INTEGER *);
typedef void (NTAPI *RTL_WAKE_ADDRESS)(const void *);

NTSTATUS NTAPI RtlGetVersion(PRTL_OSVERSIONINFOW);

static RTL_WAIT_ON_ADDRESS pRtlWaitOnAddress;
static RTL_WAKE_ADDRESS pRtlWakeAddressSingle;
static volatile LONG WaitValue;
static volatile LONG WaiterState;
static volatile LONG ApcCount;
static HANDLE WaiterStarted;

typedef BOOL (WINAPI *QUERY_THREAD_CYCLE_TIME)(HANDLE, PULONG64);
typedef BOOL (WINAPI *QUERY_IDLE_PROCESSOR_CYCLE_TIME)(PULONG, PULONG64);

static QUERY_THREAD_CYCLE_TIME pQueryThreadCycleTime;
static QUERY_IDLE_PROCESSOR_CYCLE_TIME pQueryIdleProcessorCycleTime;
static volatile LONG StopSpinning;

static DWORD WINAPI ComputeSpinner(void *Context)
{
    volatile ULONG Value = 0;

    while (!StopSpinning)
        Value++;

    return 0;
}

static DWORD WINAPI YieldSpinner(void *Context)
{
    while (!StopSpinning)
        Sleep(0);

    return 0;
}

static ULONGLONG ThreadCycles(HANDLE Thread)
{
    ULONG64 Cycles = 0;

    if (!pQueryThreadCycleTime(Thread, &Cycles))
        return 0;

    return Cycles;
}

static ULONGLONG IdleCycles(void)
{
    ULONG64 Times[MAXIMUM_WAIT_OBJECTS];
    ULONG Length = sizeof(Times), Index;
    ULONGLONG Total = 0;

    if (!pQueryIdleProcessorCycleTime(&Length, Times))
        return 0;

    for (Index = 0; Index < Length / sizeof(Times[0]); Index++)
        Total += Times[Index];

    return Total;
}

START_TEST(yield_fairness)
{
    HANDLE Threads[MAXIMUM_WAIT_OBJECTS];
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    SYSTEM_INFO Info;
    ULONGLONG BusyCycles = 0, YieldCycles, IdleBefore, Idle;
    DWORD Count, Index;

    pQueryThreadCycleTime = (QUERY_THREAD_CYCLE_TIME)GetProcAddress(Kernel32, "QueryThreadCycleTime");
    pQueryIdleProcessorCycleTime = (QUERY_IDLE_PROCESSOR_CYCLE_TIME)GetProcAddress(Kernel32, "QueryIdleProcessorCycleTime");
    if (!pQueryThreadCycleTime || !pQueryIdleProcessorCycleTime)
    {
        skip("Cycle times are not available\n");
        return;
    }

    GetSystemInfo(&Info);
    Count = min(Info.dwNumberOfProcessors, MAXIMUM_WAIT_OBJECTS - 1);
    StopSpinning = 0;
    IdleBefore = IdleCycles();
    for (Index = 0; Index < Count; Index++)
        Threads[Index] = CreateThread(NULL, 0, ComputeSpinner, NULL, 0, NULL);
    Threads[Count] = CreateThread(NULL, 0, YieldSpinner, NULL, 0, NULL);

    Sleep(FAIRNESS_WINDOW_MS);
    Idle = IdleCycles() - IdleBefore;
    StopSpinning = 1;
    ok(WaitForMultipleObjects(Count + 1, Threads, TRUE, 10000) == WAIT_OBJECT_0, "The spinners did not stop\n");

    for (Index = 0; Index < Count; Index++)
        BusyCycles += ThreadCycles(Threads[Index]);
    YieldCycles = ThreadCycles(Threads[Count]);
    for (Index = 0; Index <= Count; Index++)
        CloseHandle(Threads[Index]);

    trace("A yielding thread used %I64u cycles beside %lu busy threads that used %I64u; the processors idled %I64u\n",
          YieldCycles, Count, BusyCycles, Idle);
    /* TODO: the processor share a yielding thread gets beside busy threads needs a non-timing check */
}

START_TEST(os_version)
{
    RTL_OSVERSIONINFOEXW Unsized, Sized;
    NTSTATUS Status;

    memset(&Unsized, 0, sizeof(Unsized));
    Status = RtlGetVersion((PRTL_OSVERSIONINFOW)&Unsized);
    ok(Status == STATUS_SUCCESS, "RtlGetVersion without a size returned %#lx\n", Status);

    memset(&Sized, 0, sizeof(Sized));
    Sized.dwOSVersionInfoSize = sizeof(Sized);
    Status = RtlGetVersion((PRTL_OSVERSIONINFOW)&Sized);
    ok(Status == STATUS_SUCCESS, "RtlGetVersion returned %#lx\n", Status);
    ok(Sized.dwMajorVersion >= 10 && Sized.dwBuildNumber != 0, "The version is %lu.%lu.%lu\n",
       Sized.dwMajorVersion, Sized.dwMinorVersion, Sized.dwBuildNumber);
    ok(Unsized.dwMajorVersion == Sized.dwMajorVersion && Unsized.dwMinorVersion == Sized.dwMinorVersion &&
       Unsized.dwBuildNumber == Sized.dwBuildNumber, "The version without a size is %lu.%lu.%lu\n",
       Unsized.dwMajorVersion, Unsized.dwMinorVersion, Unsized.dwBuildNumber);
    ok(Unsized.wProductType == 0, "The product type was written without a size\n");
}

START_TEST(dll_directory)
{
    WCHAR Temp[MAX_PATH], Directory[MAX_PATH], Source[MAX_PATH], Target[MAX_PATH];
    DWORD ExitCode, Elapsed;
    HMODULE Module;
    BOOL Finished;

    if (AppSmokeIsRole("inherit"))
    {
        Module = LoadLibraryW(PROBE_DLL);
        ok(Module != NULL, "The child did not find the DLL in the inherited directory: %lu\n", GetLastError());
        if (Module)
            FreeLibrary(Module);
        return;
    }

    if (AppSmokeIsRole("default"))
    {
        Module = LoadLibraryW(PROBE_DLL);
        ok(Module == NULL, "The child found the DLL without a DLL directory\n");
        if (Module)
            FreeLibrary(Module);
        return;
    }

    Module = LoadLibraryW(L"version.dll");
    if (!Module || !GetModuleFileNameW(Module, Source, ARRAYSIZE(Source)) ||
        !GetTempPathW(ARRAYSIZE(Temp), Temp))
    {
        skip("No source DLL or temporary directory\n");
        return;
    }

    _snwprintf(Directory, ARRAYSIZE(Directory) - 1, L"%lsapsmk%lu", Temp, GetCurrentProcessId());
    Directory[ARRAYSIZE(Directory) - 1] = 0;
    _snwprintf(Target, ARRAYSIZE(Target) - 1, L"%ls\\" PROBE_DLL, Directory);
    Target[ARRAYSIZE(Target) - 1] = 0;
    if (!CreateDirectoryW(Directory, NULL) || !CopyFileW(Source, Target, FALSE))
    {
        skip("Cannot stage the probe DLL in %ls: %lu\n", Directory, GetLastError());
        RemoveDirectoryW(Directory);
        return;
    }

    Module = LoadLibraryW(PROBE_DLL);
    ok(Module == NULL, "The probe DLL loads before SetDllDirectory\n");
    if (Module)
        FreeLibrary(Module);

    ok(SetDllDirectoryW(Directory), "SetDllDirectory: %lu\n", GetLastError());
    Module = LoadLibraryW(PROBE_DLL);
    ok(Module != NULL, "The probe DLL does not load from the DLL directory: %lu\n", GetLastError());
    if (Module)
        FreeLibrary(Module);

    Finished = AppSmokeRunSelf("dll_directory", "inherit", &ExitCode, &Elapsed);
    ok(Finished && !ExitCode, "Child with an inherited DLL directory: exit code %#lx after %lu ms\n", ExitCode, Elapsed);

    ok(SetDllDirectoryW(NULL), "SetDllDirectory(NULL): %lu\n", GetLastError());
    Finished = AppSmokeRunSelf("dll_directory", "default", &ExitCode, &Elapsed);
    ok(Finished && !ExitCode, "Child without a DLL directory: exit code %#lx after %lu ms\n", ExitCode, Elapsed);

    DeleteFileW(Target);
    RemoveDirectoryW(Directory);
}

START_TEST(child_start)
{
    DWORD ExitCode, Elapsed, FirstCode = 0, Slowest = 0;
    UINT Index, Failed = 0;
    BOOL Finished;

    if (AppSmokeIsRole("child"))
    {
        ok(GetModuleHandleW(L"kernel32.dll") != NULL, "kernel32 is not loaded\n");
        ok(GetDesktopWindow() != NULL, "No desktop window\n");
        return;
    }

    for (Index = 0; Index < CHILD_COUNT && Failed < 3; ++Index)
    {
        Finished = AppSmokeRunSelf("child_start", "child", &ExitCode, &Elapsed);
        if (!Finished || ExitCode)
        {
            if (!Failed)
                FirstCode = ExitCode;
            ++Failed;
        }
        if (Elapsed > Slowest)
            Slowest = Elapsed;
    }

    ok(Failed == 0, "%u of %u children failed to start; first exit code %#lx\n", Failed, Index, FirstCode);
    trace("Slowest of %u children: %lu ms\n", Index, Slowest);
}

static volatile LONG StartedParameter;

static DWORD WINAPI ReportParameter(void *Context)
{
    InterlockedExchange(&StartedParameter, (LONG)(ULONG_PTR)Context);
    return (DWORD)(ULONG_PTR)Context + 1;
}

static void CheckThreadStart(HANDLE Thread, LONG Parameter)
{
    DWORD ExitCode = 0;

    ok(Thread != NULL, "The thread was not created, error %lu\n", GetLastError());
    if (!Thread)
        return;
    ok(WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0, "The thread did not finish\n");
    ok(GetExitCodeThread(Thread, &ExitCode), "GetExitCodeThread failed with %lu\n", GetLastError());
    ok(ExitCode == (DWORD)Parameter + 1, "Exit code %lu, expected %lu\n", ExitCode, (DWORD)Parameter + 1);
    ok(StartedParameter == Parameter, "The routine got %ld, expected %ld\n", StartedParameter, Parameter);
    CloseHandle(Thread);
}

START_TEST(thread_start)
{
    DWORD ExitCode, Elapsed;
    BOOL Finished;

    if (AppSmokeIsRole("child"))
    {
        InterlockedExchange(&StartedParameter, 0);
        CheckThreadStart(CreateThread(NULL, 0, ReportParameter, (void *)0x1234, 0, NULL), 0x1234);
        InterlockedExchange(&StartedParameter, 0);
        CheckThreadStart(CreateRemoteThread(GetCurrentProcess(), NULL, 0, ReportParameter, (void *)0x5678, 0, NULL),
                         0x5678);
        return;
    }

    Finished = AppSmokeRunSelf("thread_start", "child", &ExitCode, &Elapsed);
    ok(Finished, "The child did not finish\n");
    ok(ExitCode == 0, "The child exited with %#lx\n", ExitCode);
}

START_TEST(environment)
{
    USHORT ProcessMachine = IMAGE_FILE_MACHINE_UNKNOWN, NativeMachine = IMAGE_FILE_MACHINE_UNKNOWN;
    const WCHAR *Native = NULL;
    WCHAR Value[64] = L"";
    DWORD ExitCode, Elapsed, Length;
    BOOL Finished;

    if (AppSmokeIsRole("child"))
    {
        Length = GetEnvironmentVariableW(L"APPSMOKE_INHERITED", Value, ARRAYSIZE(Value));
        ok(Length == 3 && !wcscmp(Value, L"yes"), "The child got %lu characters of its parent's variable\n", Length);
        return;
    }

    ok(IsWow64Process2(GetCurrentProcess(), &ProcessMachine, &NativeMachine), "IsWow64Process2: %lu\n", GetLastError());
    if (NativeMachine == IMAGE_FILE_MACHINE_AMD64)
        Native = L"AMD64";
    else if (NativeMachine == IMAGE_FILE_MACHINE_ARM64)
        Native = L"ARM64";

    /* WOW64 Implementation Details: a 32-bit process sees x86, and the native architecture in PROCESSOR_ARCHITEW6432 */
    if (ProcessMachine == IMAGE_FILE_MACHINE_I386 && Native != NULL)
    {
        Length = GetEnvironmentVariableW(L"PROCESSOR_ARCHITECTURE", Value, ARRAYSIZE(Value));
        ok(Length != 0 && !wcscmp(Value, L"x86"), "PROCESSOR_ARCHITECTURE is %ls\n", Length ? Value : L"not set");
        Length = GetEnvironmentVariableW(L"PROCESSOR_ARCHITEW6432", Value, ARRAYSIZE(Value));
        ok(Length != 0 && !wcscmp(Value, Native), "PROCESSOR_ARCHITEW6432 is %ls\n", Length ? Value : L"not set");
    }
    else if (sizeof(void *) == 8)
    {
        Length = GetEnvironmentVariableW(L"PROCESSOR_ARCHITEW6432", Value, ARRAYSIZE(Value));
        ok(Length == 0, "A 64-bit process has PROCESSOR_ARCHITEW6432 %ls\n", Value);
    }

    ok(SetEnvironmentVariableW(L"APPSMOKE_INHERITED", L"yes"), "SetEnvironmentVariable: %lu\n", GetLastError());
    Finished = AppSmokeRunSelf("environment", "child", &ExitCode, &Elapsed);
    ok(Finished && !ExitCode, "Child of the environment: exit code %#lx after %lu ms\n", ExitCode, Elapsed);
    SetEnvironmentVariableW(L"APPSMOKE_INHERITED", NULL);
}

static DWORD WINAPI BlockedWaiter(void *Context)
{
    LONG Compare = 0;

    InterlockedExchange(&WaiterState, 1);
    SetEvent(WaiterStarted);
    while (WaitValue == Compare)
        pRtlWaitOnAddress((const void *)&WaitValue, &Compare, sizeof(WaitValue), NULL);
    InterlockedExchange(&WaiterState, 2);
    return 0;
}

static DWORD WINAPI PollingWaiter(void *Context)
{
    LARGE_INTEGER Timeout;
    LONG Compare = 0;

    Timeout.QuadPart = -10000;
    InterlockedExchange(&WaiterState, 1);
    SetEvent(WaiterStarted);
    for (;;)
        pRtlWaitOnAddress((const void *)&WaitValue, &Compare, sizeof(WaitValue), &Timeout);
    return 0;
}

static void CALLBACK CountApc(ULONG_PTR Context)
{
    InterlockedIncrement(&ApcCount);
}

static HANDLE StartWaiter(LPTHREAD_START_ROUTINE Routine)
{
    HANDLE Thread, Handles[2];

    InterlockedExchange(&WaitValue, 0);
    InterlockedExchange(&WaiterState, 0);
    if (!WaiterStarted)
        WaiterStarted = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(WaiterStarted != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (!WaiterStarted)
        return NULL;
    ResetEvent(WaiterStarted);
    Thread = CreateThread(NULL, 0, Routine, NULL, 0, NULL);
    if (!Thread)
        return NULL;
    Handles[0] = WaiterStarted;
    Handles[1] = Thread;
    WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, INFINITE);
    /* TODO: no signal shows the waiter blocked inside RtlWaitOnAddress before it is woken or terminated */
    return Thread;
}

START_TEST(alert_wait)
{
    DWORD ExitCode, Elapsed, Wait;
    LARGE_INTEGER Timeout;
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    NTSTATUS Status;
    LONG Compare = 0;
    HANDLE Thread;
    BOOL Finished;

    pRtlWaitOnAddress = (RTL_WAIT_ON_ADDRESS)GetProcAddress(Ntdll, "RtlWaitOnAddress");
    pRtlWakeAddressSingle = (RTL_WAKE_ADDRESS)GetProcAddress(Ntdll, "RtlWakeAddressSingle");
    if (!pRtlWaitOnAddress || !pRtlWakeAddressSingle)
    {
        skip("RtlWaitOnAddress is unavailable\n");
        return;
    }

    if (AppSmokeIsRole("exit"))
    {
        Thread = StartWaiter(BlockedWaiter);
        ok(Thread != NULL && WaiterState == 1, "The waiter did not start\n");
        return;
    }

    if (AppSmokeIsRole("terminate"))
    {
        Thread = StartWaiter(BlockedWaiter);
        ok(Thread != NULL, "The waiter did not start\n");
        if (Thread)
        {
            ok(TerminateThread(Thread, 7), "TerminateThread: %lu\n", GetLastError());
            Wait = WaitForSingleObject(Thread, INFINITE);
            ExitCode = 0;
            GetExitCodeThread(Thread, &ExitCode);
            ok(Wait == WAIT_OBJECT_0 && ExitCode == 7, "A blocked waiter did not terminate: wait %lu exit code %lu\n", Wait, ExitCode);
            CloseHandle(Thread);
        }
        return;
    }

    if (AppSmokeIsRole("terminate_polling"))
    {
        Thread = StartWaiter(PollingWaiter);
        ok(Thread != NULL, "The waiter did not start\n");
        if (Thread)
        {
            ok(TerminateThread(Thread, 9), "TerminateThread: %lu\n", GetLastError());
            Wait = WaitForSingleObject(Thread, INFINITE);
            ExitCode = 0;
            GetExitCodeThread(Thread, &ExitCode);
            ok(Wait == WAIT_OBJECT_0 && ExitCode == 9, "A polling waiter did not terminate: wait %lu exit code %lu\n", Wait, ExitCode);
            CloseHandle(Thread);
        }
        return;
    }

    Thread = StartWaiter(BlockedWaiter);
    ok(Thread != NULL && WaiterState == 1, "The waiter did not start\n");
    if (Thread)
    {
        InterlockedExchange(&WaitValue, 1);
        pRtlWakeAddressSingle((const void *)&WaitValue);
        Wait = WaitForSingleObject(Thread, INFINITE);
        ok(Wait == WAIT_OBJECT_0 && WaiterState == 2, "A woken waiter did not return: wait %lu state %ld\n", Wait, WaiterState);
        if (Wait != WAIT_OBJECT_0)
            TerminateThread(Thread, 1);
        CloseHandle(Thread);
    }

    Finished = AppSmokeRunSelf("alert_wait", "terminate", &ExitCode, &Elapsed);
    ok(Finished && !ExitCode, "Terminating a blocked waiter failed: exit code %#lx after %lu ms\n", ExitCode, Elapsed);

    Finished = AppSmokeRunSelf("alert_wait", "terminate_polling", &ExitCode, &Elapsed);
    ok(Finished && !ExitCode, "Terminating a polling waiter failed: exit code %#lx after %lu ms\n", ExitCode, Elapsed);

    InterlockedExchange(&WaitValue, 0);
    InterlockedExchange(&ApcCount, 0);
    ok(QueueUserAPC(CountApc, GetCurrentThread(), 0), "QueueUserAPC: %lu\n", GetLastError());
    Timeout.QuadPart = -100 * 10000;
    Status = pRtlWaitOnAddress((const void *)&WaitValue, &Compare, sizeof(WaitValue), &Timeout);
    ok(Status == STATUS_TIMEOUT, "An address wait with a queued APC returned %#lx\n", (ULONG)Status);
    /* TODO: the address wait lasting its whole timeout beside a queued APC needs a non-timing check */
    ok(ApcCount == 0, "The address wait delivered %ld APCs\n", ApcCount);
    Wait = SleepEx(0, TRUE);
    ok(Wait == WAIT_IO_COMPLETION && ApcCount == 1, "The queued APC was not delivered afterwards: %lu, %ld\n", Wait, ApcCount);

    Finished = AppSmokeRunSelf("alert_wait", "exit", &ExitCode, &Elapsed);
    ok(Finished && !ExitCode, "A process with a blocked waiter did not exit: exit code %#lx after %lu ms\n", ExitCode, Elapsed);
}
