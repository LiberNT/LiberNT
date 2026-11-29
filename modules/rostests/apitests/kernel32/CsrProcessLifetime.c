/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a process's subsystem state lives exactly as long as the process
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define NEVER_RAN_CHILDREN 40
#define NEVER_RAN_THREADS 4

typedef NTSTATUS (NTAPI *PRTL_CREATE_USER_THREAD)(HANDLE, PSECURITY_DESCRIPTOR, BOOLEAN, ULONG, SIZE_T, SIZE_T,
                                                  PTHREAD_START_ROUTINE, PVOID, PHANDLE, PCLIENT_ID);

static HANDLE NativeGo;
static UINT NativeCodePage;

static DWORD WINAPI IdleThread(LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    Sleep(INFINITE);
    return 0;
}

static VOID NeverRanChild(VOID)
{
    HANDLE Thread;
    ULONG Index;

    for (Index = 0; Index < NEVER_RAN_THREADS; Index++)
    {
        Thread = CreateThread(NULL, 0, IdleThread, NULL, CREATE_SUSPENDED, NULL);
        if (!Thread)
            ExitProcess(2);
        TerminateThread(Thread, 0);
        CloseHandle(Thread);
    }
    TerminateProcess(GetCurrentProcess(), 0);
    ExitProcess(6);
}

static DWORD WINAPI NativeThread(LPVOID Parameter)
{
    WCHAR Directory[MAX_PATH];
    WCHAR Name[MAX_PATH];
    UINT Unique;

    UNREFERENCED_PARAMETER(Parameter);
    WaitForSingleObject(NativeGo, INFINITE);
    Sleep(500);
    if (!GetTempPathW(ARRAYSIZE(Directory), Directory))
        ExitProcess(7);
    Unique = GetTempFileNameW(Directory, L"lnt", 0, Name);
    if (!Unique)
        ExitProcess(3);
    DeleteFileW(Name);
    ExitProcess(GetConsoleCP() == NativeCodePage ? 0 : 8);
    return 0;
}

static VOID NativeChild(VOID)
{
    PRTL_CREATE_USER_THREAD pRtlCreateUserThread;
    HANDLE Thread;
    NTSTATUS Status;

    pRtlCreateUserThread = (PRTL_CREATE_USER_THREAD)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlCreateUserThread");
    NativeCodePage = GetConsoleCP();
    NativeGo = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!pRtlCreateUserThread || !NativeCodePage || !NativeGo)
        ExitProcess(4);
    Status = pRtlCreateUserThread(GetCurrentProcess(), NULL, FALSE, 0, 0, 0, NativeThread, NULL, &Thread, NULL);
    if (Status < 0)
        ExitProcess(5);
    CloseHandle(Thread);
    SetEvent(NativeGo);
    ExitThread(0);
}

static BOOL IsProcessReferenced(DWORD ProcessId, const FILETIME *CreationTime)
{
    FILETIME Creation, Exit, Kernel, User;
    HANDLE Process;
    BOOL Same = FALSE;

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    if (!Process)
        return FALSE;
    if (GetProcessTimes(Process, &Creation, &Exit, &Kernel, &User))
        Same = CompareFileTime(&Creation, CreationTime) == 0;
    CloseHandle(Process);
    return Same;
}

static BOOL RunChild(PCSTR Argv0, PCSTR Mode, DWORD *ExitCode, DWORD *ProcessId, FILETIME *CreationTime)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    FILETIME Exit, Kernel, User;
    CHAR CommandLine[MAX_PATH + 64];

    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" CsrProcessLifetime %s", Argv0, Mode);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessA(%s) failed with %lu\n", Mode, GetLastError());
        return FALSE;
    }
    ok(WaitForSingleObject(Process.hProcess, 20000) == WAIT_OBJECT_0, "The %s child did not end\n", Mode);
    GetExitCodeProcess(Process.hProcess, ExitCode);
    GetProcessTimes(Process.hProcess, CreationTime, &Exit, &Kernel, &User);
    *ProcessId = Process.dwProcessId;
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return TRUE;
}

static VOID TestThreadsThatNeverRan(PCSTR Argv0)
{
    static DWORD ProcessIds[NEVER_RAN_CHILDREN];
    static FILETIME CreationTimes[NEVER_RAN_CHILDREN];
    ULONG Started = 0, Referenced = 0, Index;
    DWORD ExitCode, Waited;

    for (Index = 0; Index < NEVER_RAN_CHILDREN; Index++)
    {
        if (!RunChild(Argv0, "neverran", &ExitCode, &ProcessIds[Started], &CreationTimes[Started]))
            break;
        ok(ExitCode == 0, "never-ran child %lu exited with %lu\n", Index, ExitCode);
        Started++;
    }

    for (Waited = 0; Waited <= 5000; Waited += 250)
    {
        Referenced = 0;
        for (Index = 0; Index < Started; Index++)
        {
            if (IsProcessReferenced(ProcessIds[Index], &CreationTimes[Index]))
                Referenced++;
        }
        if (!Referenced)
            break;
        Sleep(250);
    }
    trace("never-ran children=%lu still referenced=%lu after %lu ms\n", Started, Referenced, Waited);
    ok(Referenced == 0, "%lu of %lu children whose threads never ran are still referenced\n", Referenced, Started);
}

static VOID TestNativeThreadOutlivesMainThread(PCSTR Argv0)
{
    FILETIME CreationTime;
    DWORD ExitCode = 1, ProcessId, Waited;
    BOOL Referenced = TRUE;

    if (!RunChild(Argv0, "native", &ExitCode, &ProcessId, &CreationTime))
        return;
    ok(ExitCode == 0, "the native thread's subsystem calls after the main thread ended gave %lu\n", ExitCode);

    for (Waited = 0; Waited <= 5000; Waited += 100)
    {
        Referenced = IsProcessReferenced(ProcessId, &CreationTime);
        if (!Referenced)
            break;
        Sleep(100);
    }
    ok(!Referenced, "the native-thread child is still referenced after %lu ms\n", Waited);
}

START_TEST(CsrProcessLifetime)
{
    char **Argv;
    int Argc = winetest_get_mainargs(&Argv);

    if (Argc >= 3 && !strcmp(Argv[2], "neverran"))
        NeverRanChild();
    if (Argc >= 3 && !strcmp(Argv[2], "native"))
        NativeChild();

    if (!GetConsoleCP())
    {
        skip("No console is attached\n");
        return;
    }

    TestThreadsThatNeverRan(Argv[0]);
    TestNativeThreadOutlivesMainThread(Argv[0]);
}
