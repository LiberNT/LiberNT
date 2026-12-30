/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for TerminateProcessOnMemoryExhaustion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define STATUS_FATAL_MEMORY_EXHAUSTION_ ((DWORD)0xC00001AD)
#define SURVIVED 55

static void (WINAPI *pTerminateProcessOnMemoryExhaustion)(SIZE_T);

static void CheckChild(LPCWSTR Path, SIZE_T Size, SIZE_T ProcessLimit, SIZE_T JobLimit)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = { { { { 0 } } } };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    UINT Exceptions = 0;
    DWORD Code = 0;
    HANDLE Job = NULL;
    WCHAR Command[MAX_PATH + 100];
    DEBUG_EVENT Event;
    BOOL Running = TRUE;

    _snwprintf(Command, _countof(Command), L"\"%s\" TerminateProcessOnMemoryExhaustion %Ix", Path, Size);
    ok(CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS | CREATE_SUSPENDED, NULL, NULL, &Startup,
                      &Process), "no child, error %lu\n", GetLastError());
    if (ProcessLimit || JobLimit)
    {
        Job = CreateJobObjectW(NULL, NULL);
        Limits.BasicLimitInformation.LimitFlags = (ProcessLimit ? JOB_OBJECT_LIMIT_PROCESS_MEMORY : 0) |
                                                  (JobLimit ? JOB_OBJECT_LIMIT_JOB_MEMORY : 0);
        Limits.ProcessMemoryLimit = ProcessLimit;
        Limits.JobMemoryLimit = JobLimit;
        ok(SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)), "error %lu\n", GetLastError());
        ok(AssignProcessToJobObject(Job, Process.hProcess), "error %lu\n", GetLastError());
    }
    ResumeThread(Process.hThread);

    while (Running && WaitForDebugEvent(&Event, INFINITE))
    {
        const EXCEPTION_RECORD *Record = &Event.u.Exception.ExceptionRecord;
        DWORD Answer = DBG_CONTINUE;

        if (Event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT)
        {
            Code = Event.u.ExitProcess.dwExitCode;
            Running = FALSE;
        }
        else if (Event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT)
        {
            CloseHandle(Event.u.LoadDll.hFile);
        }
        else if (Event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT)
        {
            CloseHandle(Event.u.CreateProcessInfo.hFile);
        }
        else if (Event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT && Record->ExceptionCode != EXCEPTION_BREAKPOINT)
        {
            Answer = DBG_EXCEPTION_NOT_HANDLED;
            Exceptions++;
            ok(Record->ExceptionCode == STATUS_FATAL_MEMORY_EXHAUSTION_, "exception 0x%08lx\n", Record->ExceptionCode);
            ok(Record->ExceptionFlags & EXCEPTION_NONCONTINUABLE, "exception flags 0x%lx\n", Record->ExceptionFlags);
            ok(Record->NumberParameters == 5, "%lu parameters\n", Record->NumberParameters);
            if (Record->NumberParameters == 5)
            {
                ok(Record->ExceptionInformation[0] == Size, "the size is %Ix, not %Ix\n", (UINT_PTR)Record->ExceptionInformation[0], (UINT_PTR)Size);
                ok(Record->ExceptionInformation[1] != 0, "the process uses no private memory\n");
                ok(Record->ExceptionInformation[3] == JobLimit, "the limit is %Ix, not %Ix\n",
                   (UINT_PTR)Record->ExceptionInformation[3], (UINT_PTR)JobLimit);
                ok(Record->ExceptionInformation[4] == 0, "the last parameter is %Ix\n", (UINT_PTR)Record->ExceptionInformation[4]);
            }
        }
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Answer);
    }
    ok(Exceptions == 1, "%u exceptions\n", Exceptions);
    ok(Code == STATUS_FATAL_MEMORY_EXHAUSTION_, "the child ended with 0x%08lx\n", Code);
    WaitForSingleObject(Process.hProcess, INFINITE);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    if (Job)
        CloseHandle(Job);
}

START_TEST(TerminateProcessOnMemoryExhaustion)
{
    WCHAR Path[MAX_PATH];
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);

    pTerminateProcessOnMemoryExhaustion = (void *)GetProcAddress(GetModuleHandleW(L"kernelbase.dll"),
                                                                 "TerminateProcessOnMemoryExhaustion");
    if (Count > 2)
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        pTerminateProcessOnMemoryExhaustion((SIZE_T)_strtoui64(Arguments[2], NULL, 16));
        ExitProcess(SURVIVED);
    }

    ok(pTerminateProcessOnMemoryExhaustion != NULL, "TerminateProcessOnMemoryExhaustion is missing\n");
    if (!pTerminateProcessOnMemoryExhaustion)
        return;

    GetModuleFileNameW(NULL, Path, _countof(Path));
    CheckChild(Path, 0x309, 0, 0);
    CheckChild(Path, 0, 0, 0);
    CheckChild(Path, 0x7fffffff, 0, 0);
    CheckChild(Path, 0x309, 0x3000000, 0);
    CheckChild(Path, 0x309, 0x3000000, 0x5000000);
}
