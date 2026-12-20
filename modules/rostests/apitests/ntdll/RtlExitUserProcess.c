/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Process exit ends the other threads before DLL_PROCESS_DETACH
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define EXIT_CODE 0x55
#define EXIT_SETTLE_MS 300
#define EXIT_LIMIT_MS 10000

typedef VOID (NTAPI *PRTL_EXIT_USER_PROCESS)(NTSTATUS);

typedef struct _EXIT_RESULT
{
    LONG Detached;
    DWORD SpinState;
    DWORD SleepState;
    LONG SpinAdvanced;
    DWORD WaiterStackState;
    DWORD WaiterTebState;
    LONG WakeReturned;
    LONG LockReached;
    LONG LockAcquired;
} EXIT_RESULT, *PEXIT_RESULT;

typedef enum _EXIT_LOCK_MODE
{
    ExitLockNone,
    ExitLockSrwExclusive,
    ExitLockSrwShared,
    ExitLockSrwExclusiveAfterShared,
    ExitLockCriticalSection
} EXIT_LOCK_MODE;

static volatile LONG SpinCounter;
static volatile LONG WaitValue;
static volatile LONG WaiterReady;
static PVOID volatile WaiterStack;
static PVOID volatile WaiterTeb;
static HANDLE SpinThread, SleepThread, AddressThread;
static PEXIT_RESULT Result;
static RTL_SRWLOCK ExitLock;
static RTL_CRITICAL_SECTION ExitCriticalSection;
static EXIT_LOCK_MODE ExitLockMode;

static DWORD WINAPI
SpinInUserMode(LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    for (;;)
        InterlockedIncrement(&SpinCounter);
    return 0;
}

static DWORD WINAPI
SleepInKernel(LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    Sleep(INFINITE);
    return 0;
}

static DWORD WINAPI
WaitOnAddressInKernel(LPVOID Parameter)
{
    LONG Compare = 0;

    UNREFERENCED_PARAMETER(Parameter);
    WaiterStack = &Compare;
    WaiterTeb = NtCurrentTeb();
    InterlockedExchange(&WaiterReady, 1);
    while (WaitValue == 0)
        RtlWaitOnAddress((PVOID)&WaitValue, &Compare, sizeof(Compare), NULL);
    return 0;
}

static DWORD WINAPI
HoldLock(LPVOID Parameter)
{
    if (ExitLockMode == ExitLockCriticalSection)
        RtlEnterCriticalSection(&ExitCriticalSection);
    else if (ExitLockMode == ExitLockSrwExclusiveAfterShared)
        RtlAcquireSRWLockShared(&ExitLock);
    else
        RtlAcquireSRWLockExclusive(&ExitLock);
    SetEvent((HANDLE)Parameter);
    Sleep(INFINITE);
    return 0;
}

static DWORD
QueryState(PVOID Address)
{
    MEMORY_BASIC_INFORMATION Info;

    if (VirtualQuery(Address, &Info, sizeof(Info)) != sizeof(Info))
        return 0;
    return Info.State;
}

static VOID NTAPI
ExitTlsCallback(PVOID Module, DWORD Reason, PVOID Reserved)
{
    LONG Before;

    UNREFERENCED_PARAMETER(Module);
    UNREFERENCED_PARAMETER(Reserved);
    if (Reason == DLL_PROCESS_DETACH && Result != NULL && ExitLockMode != ExitLockNone)
    {
        InterlockedExchange(&Result->LockReached, 1);
        if (ExitLockMode == ExitLockCriticalSection)
            RtlEnterCriticalSection(&ExitCriticalSection);
        else if (ExitLockMode == ExitLockSrwShared)
            RtlAcquireSRWLockShared(&ExitLock);
        else
            RtlAcquireSRWLockExclusive(&ExitLock);
        InterlockedExchange(&Result->LockAcquired, 1);
        return;
    }
    if (Reason != DLL_PROCESS_DETACH || Result == NULL || SpinThread == NULL)
        return;
    Result->SpinState = WaitForSingleObject(SpinThread, INFINITE);
    Result->SleepState = WaitForSingleObject(SleepThread, INFINITE);
    Before = SpinCounter;
    Sleep(50);
    Result->SpinAdvanced = (SpinCounter != Before);
    Result->WaiterStackState = QueryState(WaiterStack);
    Result->WaiterTebState = QueryState(WaiterTeb);
    InterlockedExchange(&Result->Detached, 1);
    InterlockedExchange(&WaitValue, 1);
    RtlWakeAddressAll((PVOID)&WaitValue);
    InterlockedExchange(&Result->WakeReturned, 1);
}

#if defined(_MSC_VER)
#pragma section(".CRT$XLB", long, read)
__declspec(allocate(".CRT$XLB")) PIMAGE_TLS_CALLBACK ExitTlsCallbackEntry = ExitTlsCallback;
#else
PIMAGE_TLS_CALLBACK ExitTlsCallbackEntry __attribute__((section(".CRT$XLB"), used)) = ExitTlsCallback;
#endif

static void
RunChild(const char *MappingName, const char *Mode)
{
    PRTL_EXIT_USER_PROCESS ExitUserProcess =
        (PRTL_EXIT_USER_PROCESS)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlExitUserProcess");
    HANDLE Mapping = OpenFileMappingA(FILE_MAP_WRITE, FALSE, MappingName);

    if (Mapping == NULL)
        ExitProcess(2);
    Result = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Result));
    if (Result == NULL || ExitUserProcess == NULL)
        ExitProcess(3);
    if (strncmp(Mode, "lock-", 5) == 0)
    {
        HANDLE Held = CreateEventW(NULL, TRUE, FALSE, NULL);
        HANDLE Holder;

        RtlInitializeSRWLock(&ExitLock);
        RtlInitializeCriticalSection(&ExitCriticalSection);
        if (strcmp(Mode, "lock-srw-exclusive") == 0)
            ExitLockMode = ExitLockSrwExclusive;
        else if (strcmp(Mode, "lock-srw-shared") == 0)
            ExitLockMode = ExitLockSrwShared;
        else if (strcmp(Mode, "lock-srw-after-shared") == 0)
            ExitLockMode = ExitLockSrwExclusiveAfterShared;
        else
            ExitLockMode = ExitLockCriticalSection;
        Holder = (Held != NULL) ? CreateThread(NULL, 0, HoldLock, Held, 0, NULL) : NULL;
        if (Holder == NULL)
            ExitProcess(4);
        WaitForSingleObject(Held, INFINITE);
        ExitProcess(EXIT_CODE);
    }
    SpinThread = CreateThread(NULL, 0, SpinInUserMode, NULL, 0, NULL);
    SleepThread = CreateThread(NULL, 0, SleepInKernel, NULL, 0, NULL);
    AddressThread = CreateThread(NULL, 0, WaitOnAddressInKernel, NULL, 0, NULL);
    if (SpinThread == NULL || SleepThread == NULL || AddressThread == NULL)
        ExitProcess(4);
    while (WaiterReady == 0)
        Sleep(1);
    Sleep(EXIT_SETTLE_MS);
    if (strcmp(Mode, "rtl") == 0)
        ExitUserProcess(EXIT_CODE);
    ExitProcess(EXIT_CODE);
}

static void
TestExit(const char *Mode)
{
    PROCESS_INFORMATION Info = {0};
    STARTUPINFOA Startup = {0};
    char Name[64], Command[MAX_PATH + 128];
    char **Argv;
    HANDLE Mapping;
    PEXIT_RESULT Shared;
    DWORD Wait, Code = 0xdeadbeef;

    sprintf(Name, "Local\\RtlExitUserProcess_%lu_%s", GetCurrentProcessId(), Mode);
    Mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(EXIT_RESULT), Name);
    ok(Mapping != NULL, "%s: CreateFileMapping failed: %lu\n", Mode, GetLastError());
    if (Mapping == NULL)
        return;
    Shared = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Shared));
    ok(Shared != NULL, "%s: MapViewOfFile failed: %lu\n", Mode, GetLastError());
    if (Shared == NULL)
    {
        CloseHandle(Mapping);
        return;
    }
    Shared->Detached = 0;
    Shared->SpinState = 0xdeadbeef;
    Shared->SleepState = 0xdeadbeef;
    Shared->SpinAdvanced = -1;
    Shared->WaiterStackState = 0xdeadbeef;
    Shared->WaiterTebState = 0xdeadbeef;
    Shared->WakeReturned = 0;
    Shared->LockReached = 0;
    Shared->LockAcquired = 0;
    winetest_get_mainargs(&Argv);
    sprintf(Command, "\"%s\" RtlExitUserProcess child %s %s", Argv[0], Name, Mode);
    Startup.cb = sizeof(Startup);
    ok(CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info),
       "%s: CreateProcess failed: %lu\n", Mode, GetLastError());
    if (Info.hProcess != NULL)
    {
        Wait = WaitForSingleObject(Info.hProcess, EXIT_LIMIT_MS);
        ok(Wait == WAIT_OBJECT_0, "%s: child did not exit: %lu\n", Mode, Wait);
        if (Wait != WAIT_OBJECT_0)
            TerminateProcess(Info.hProcess, 1);
        GetExitCodeProcess(Info.hProcess, &Code);
        ok(Code == EXIT_CODE, "%s: exit code %#lx\n", Mode, Code);
        if (strncmp(Mode, "lock-", 5) == 0)
        {
            ok(Shared->LockReached == 1, "%s: DLL_PROCESS_DETACH did not reach the lock\n", Mode);
            ok(Shared->LockAcquired == 0,
               "%s: a lock owned by a thread ended by the exit was acquired during DLL_PROCESS_DETACH\n", Mode);
            CloseHandle(Info.hThread);
            CloseHandle(Info.hProcess);
            UnmapViewOfFile(Shared);
            CloseHandle(Mapping);
            return;
        }
        ok(Shared->Detached == 1, "%s: DLL_PROCESS_DETACH did not reach the executable\n", Mode);
        ok(Shared->SpinState == WAIT_OBJECT_0,
           "%s: a thread running in user mode was alive during DLL_PROCESS_DETACH: %lu\n", Mode, Shared->SpinState);
        ok(Shared->SleepState == WAIT_OBJECT_0,
           "%s: a thread waiting in the kernel was alive during DLL_PROCESS_DETACH: %lu\n", Mode, Shared->SleepState);
        ok(Shared->SpinAdvanced == 0, "%s: a thread kept running during DLL_PROCESS_DETACH: %ld\n",
           Mode, Shared->SpinAdvanced);
        ok(Shared->WaiterStackState == MEM_COMMIT,
           "%s: the stack of a thread ended by the exit was gone during DLL_PROCESS_DETACH: %#lx\n",
           Mode, Shared->WaiterStackState);
        ok(Shared->WaiterTebState == MEM_COMMIT,
           "%s: the TEB of a thread ended by the exit was gone during DLL_PROCESS_DETACH: %#lx\n",
           Mode, Shared->WaiterTebState);
        ok(Shared->WakeReturned == 1,
           "%s: waking an address a thread ended by the exit waited on did not return\n", Mode);
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    UnmapViewOfFile(Shared);
    CloseHandle(Mapping);
}

static DWORD WINAPI
ExitAtOnce(LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return 0;
}

static DWORD WINAPI
WaitForRelease(LPVOID Parameter)
{
    return WaitForSingleObject((HANDLE)Parameter, EXIT_LIMIT_MS);
}

/* The exit walk resumes from a thread that has already ended; the walk must still reach the threads after it */
static void
TestWalkPastEndedThread(void)
{
    HANDLE Ended, Later, Release, Current, Next = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Found = FALSE;
    ULONG Steps;

    Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Release != NULL, "CreateEvent failed: %lu\n", GetLastError());
    if (Release == NULL)
        return;
    Ended = CreateThread(NULL, 0, ExitAtOnce, NULL, 0, NULL);
    ok(Ended != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Ended == NULL)
    {
        CloseHandle(Release);
        return;
    }
    ok(WaitForSingleObject(Ended, EXIT_LIMIT_MS) == WAIT_OBJECT_0, "The first thread did not end\n");
    Later = CreateThread(NULL, 0, WaitForRelease, Release, 0, NULL);
    ok(Later != NULL, "CreateThread failed: %lu\n", GetLastError());

    Current = Ended;
    for (Steps = 0; Steps < 64 && !Found; Steps++)
    {
        Status = NtGetNextThread(NtCurrentProcess(), Current, THREAD_QUERY_LIMITED_INFORMATION, 0, 0, &Next);
        if (Current != Ended)
            CloseHandle(Current);
        Current = Ended;
        if (!NT_SUCCESS(Status))
            break;
        Current = Next;
        Found = (Later != NULL && GetThreadId(Next) == GetThreadId(Later));
    }
    if (Current != Ended)
        CloseHandle(Current);
    ok(Found, "The walk from the ended thread did not reach the later one (0x%lx after %lu steps)\n", Status, Steps);

    SetEvent(Release);
    if (Later != NULL)
    {
        WaitForSingleObject(Later, EXIT_LIMIT_MS);
        CloseHandle(Later);
    }
    CloseHandle(Ended);
    CloseHandle(Release);
}

START_TEST(RtlExitUserProcess)
{
    char **Argv;
    int Argc = winetest_get_mainargs(&Argv);

    if (Argc >= 5 && strcmp(Argv[2], "child") == 0)
    {
        RunChild(Argv[3], Argv[4]);
        return;
    }
    TestWalkPastEndedThread();
    TestExit("rtl");
    TestExit("kernel32");
    TestExit("lock-srw-exclusive");
    TestExit("lock-srw-shared");
    TestExit("lock-srw-after-shared");
    TestExit("lock-critical-section");
}
