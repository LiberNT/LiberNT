/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests process start, environment and DLL directory inheritance and termination in an address wait
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "appsmoke.h"

#define PROBE_DLL L"apsmkdir.dll"
#define CHILD_COUNT 16
#define SMOKE_THREAD_WAITING 5
#define SMOKE_WAIT_USER_REQUEST 6
#define SMOKE_WAIT_ALERT_BY_THREAD_ID 37
#define SMOKE_THREAD_PRIORITY_BOOST 14

typedef LONG NTSTATUS;
typedef NTSTATUS (NTAPI *RTL_WAIT_ON_ADDRESS)(const void *, const void *, SIZE_T, const LARGE_INTEGER *);
typedef void (NTAPI *RTL_WAKE_ADDRESS)(const void *);

NTSTATUS NTAPI RtlGetVersion(PRTL_OSVERSIONINFOW);
NTSTATUS NTAPI NtQuerySystemInformation(ULONG, PVOID, ULONG, PULONG);
NTSTATUS NTAPI NtSetInformationThread(HANDLE, ULONG, PVOID, ULONG);

typedef struct
{
    LARGE_INTEGER Reserved1[3];
    ULONG Reserved2;
    PVOID StartAddress;
    HANDLE UniqueProcess;
    HANDLE UniqueThread;
    LONG Priority;
    LONG BasePriority;
    ULONG Reserved3;
    ULONG ThreadState;
    ULONG WaitReason;
} SMOKE_THREAD_INFORMATION;

typedef struct
{
    ULONG NextEntryOffset;
    ULONG NumberOfThreads;
    BYTE Reserved1[48];
    USHORT ImageNameLength;
    USHORT ImageNameMaximumLength;
    PWSTR ImageNameBuffer;
    LONG BasePriority;
    HANDLE UniqueProcessId;
    HANDLE InheritedFromUniqueProcessId;
    ULONG HandleCount;
    ULONG SessionId;
    PVOID Reserved3;
    SIZE_T PeakVirtualSize;
    SIZE_T VirtualSize;
    ULONG Reserved4;
    SIZE_T PeakWorkingSetSize;
    SIZE_T WorkingSetSize;
    PVOID Reserved5;
    SIZE_T QuotaPagedPoolUsage;
    PVOID Reserved6;
    SIZE_T QuotaNonPagedPoolUsage;
    SIZE_T PagefileUsage;
    SIZE_T PeakPagefileUsage;
    SIZE_T PrivatePageCount;
    LARGE_INTEGER Reserved7[6];
} SMOKE_PROCESS_INFORMATION;

static BOOL QueryThreadWait(DWORD ThreadId, ULONG *State, ULONG *Reason)
{
    SMOKE_PROCESS_INFORMATION *Process;
    SMOKE_THREAD_INFORMATION *Threads;
    ULONG Size = 0x40000, Needed = 0, Index;
    NTSTATUS Status;
    BYTE *Buffer;
    BOOL Found = FALSE;

    for (;;)
    {
        Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Buffer)
            return FALSE;
        Status = NtQuerySystemInformation(5, Buffer, Size, &Needed);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            break;
        HeapFree(GetProcessHeap(), 0, Buffer);
        Size = max(Size * 2, Needed + 0x10000);
    }

    Process = (SMOKE_PROCESS_INFORMATION *)Buffer;
    while (Status == STATUS_SUCCESS && !Found)
    {
        if (Process->UniqueProcessId == (HANDLE)(ULONG_PTR)GetCurrentProcessId())
        {
            Threads = (SMOKE_THREAD_INFORMATION *)(Process + 1);
            for (Index = 0; Index < Process->NumberOfThreads && !Found; Index++)
            {
                if (Threads[Index].UniqueThread == (HANDLE)(ULONG_PTR)ThreadId)
                {
                    *State = Threads[Index].ThreadState;
                    *Reason = Threads[Index].WaitReason;
                    Found = TRUE;
                }
            }
        }
        if (!Process->NextEntryOffset)
            break;
        Process = (SMOKE_PROCESS_INFORMATION *)((BYTE *)Process + Process->NextEntryOffset);
    }

    HeapFree(GetProcessHeap(), 0, Buffer);
    return Found;
}

static BOOL WaitForThreadWait(DWORD ThreadId, ULONG Reason)
{
    ULONG State = 0, Current = 0;

    while (QueryThreadWait(ThreadId, &State, &Current))
    {
        if (State == SMOKE_THREAD_WAITING && Current == Reason)
            return TRUE;
        SwitchToThread();
    }
    trace("Thread %lu state %lu wait reason %lu\n", ThreadId, State, Current);
    return FALSE;
}

static RTL_WAIT_ON_ADDRESS pRtlWaitOnAddress;
static RTL_WAKE_ADDRESS pRtlWakeAddressSingle;
static volatile LONG WaitValue;
static volatile LONG WaiterState;
static volatile LONG ApcCount;
static HANDLE WaiterStarted;

static volatile LONG PartnerRan;

static DWORD WINAPI YieldPartner(void *Context)
{
    HANDLE *Events = (HANDLE *)Context;

    SetEvent(Events[0]);
    WaitForSingleObject(Events[1], INFINITE);
    InterlockedExchange(&PartnerRan, 1);
    return 0;
}

static BOOL DisableBoost(HANDLE Thread, BOOL Raw)
{
    ULONG Disable = 1;

    if (Raw)
        return NtSetInformationThread(Thread, SMOKE_THREAD_PRIORITY_BOOST, &Disable, sizeof(Disable)) == STATUS_SUCCESS;
    return SetThreadPriorityBoost(Thread, TRUE);
}

static void CheckYield(const char *Name, BOOL UseSwitch, BOOL Raw)
{
    HANDLE Events[2], Thread = NULL;
    DWORD Processor = GetCurrentProcessorNumber();
    DWORD_PTR Mask, Previous = 0;
    BOOL Switched = FALSE;
    LONG Ran;

    Events[0] = CreateEventW(NULL, FALSE, FALSE, NULL);
    Events[1] = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Events[0] && Events[1], "%s: CreateEventW failed with %lu\n", Name, GetLastError());
    if (Processor >= sizeof(DWORD_PTR) * 8)
    {
        skip("%s: processor %lu is outside the affinity mask\n", Name, Processor);
        Processor = sizeof(DWORD_PTR) * 8;
    }
    if (Events[0] && Events[1] && Processor < sizeof(DWORD_PTR) * 8)
    {
        Mask = (DWORD_PTR)1 << Processor;
        Previous = SetThreadAffinityMask(GetCurrentThread(), Mask);
        ok(Previous != 0, "%s: SetThreadAffinityMask failed with %lu\n", Name, GetLastError());
        ok(DisableBoost(GetCurrentThread(), Raw), "%s: disabling the priority boost failed\n", Name);
        InterlockedExchange(&PartnerRan, 0);
        Thread = CreateThread(NULL, 0, YieldPartner, Events, CREATE_SUSPENDED, NULL);
        ok(Thread != NULL, "%s: CreateThread failed with %lu\n", Name, GetLastError());
    }
    if (Thread)
    {
        ok(SetThreadAffinityMask(Thread, Mask) != 0, "%s: SetThreadAffinityMask failed with %lu\n", Name,
           GetLastError());
        ok(DisableBoost(Thread, Raw), "%s: disabling the priority boost failed\n", Name);
        ResumeThread(Thread);
        ok(WaitForSingleObject(Events[0], INFINITE) == WAIT_OBJECT_0, "%s: the partner did not start\n", Name);
        ok(WaitForThreadWait(GetThreadId(Thread), SMOKE_WAIT_USER_REQUEST), "%s: the partner never waited\n", Name);
        SetEvent(Events[1]);
        if (UseSwitch)
            Switched = SwitchToThread();
        else
            Sleep(0);
        Ran = PartnerRan;
        if (UseSwitch)
            ok(Switched, "%s: no thread was ready on the processor\n", Name);
        ok(Ran == 1, "%s: the ready partner did not run when the processor was yielded\n", Name);
        ok(WaitForSingleObject(Thread, INFINITE) == WAIT_OBJECT_0, "%s: the partner did not finish\n", Name);
        CloseHandle(Thread);
    }
    if (Previous)
        SetThreadAffinityMask(GetCurrentThread(), Previous);
    SetThreadPriorityBoost(GetCurrentThread(), FALSE);
    if (Events[0])
        CloseHandle(Events[0]);
    if (Events[1])
        CloseHandle(Events[1]);
}

START_TEST(yield_fairness)
{
    CheckYield("SwitchToThread", TRUE, FALSE);
    CheckYield("SwitchToThread, ThreadPriorityBoost 1", TRUE, TRUE);
    CheckYield("Sleep(0)", FALSE, FALSE);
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
    ok(WaitForThreadWait(GetThreadId(Thread), SMOKE_WAIT_ALERT_BY_THREAD_ID),
       "The waiter did not block in its address wait\n");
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
