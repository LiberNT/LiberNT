/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the process and thread creation routines of a driver are told
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include "PsProcessNotify.h"

static WCHAR CommandPath[MAX_PATH];

static
BOOL
CreateChild(
    _In_ PCWSTR Arguments,
    _In_ DWORD Flags,
    _In_opt_ HANDLE Parent,
    _Out_writes_(PSNOTIFY_TEXT) PWCHAR CommandLine,
    _Out_ PPROCESS_INFORMATION Child)
{
    STARTUPINFOEXW Startup;
    SIZE_T Size = 0;
    BOOL Success;
    DWORD Error;

    RtlZeroMemory(&Startup, sizeof(Startup));
    RtlZeroMemory(Child, sizeof(*Child));
    Startup.StartupInfo.cb = sizeof(Startup);
    StringCchPrintfW(CommandLine, PSNOTIFY_TEXT, L"\"%ls\" %ls", CommandPath, Arguments);

    if (Parent != NULL)
    {
        InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
        Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
        if (Startup.lpAttributeList == NULL)
            return FALSE;
        InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size);
        UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS,
                                  &Parent, sizeof(Parent), NULL, NULL);
    }

    Success = CreateProcessW(CommandPath, CommandLine, NULL, NULL, FALSE,
                             Flags | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                             NULL, NULL, &Startup.StartupInfo, Child);
    Error = GetLastError();
    if (Startup.lpAttributeList != NULL)
    {
        DeleteProcThreadAttributeList(Startup.lpAttributeList);
        HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    }
    SetLastError(Error);
    return Success;
}

static
VOID
QueryProcess(
    _In_ DWORD ProcessId,
    _Out_ PPSNOTIFY_PROCESS Result)
{
    DWORD Length = sizeof(*Result);

    RtlZeroMemory(Result, sizeof(*Result));
    Result->ProcessId = ProcessId;
    ok_eq_int(KmtSendBufferToDriver(IOCTL_PSNOTIFY_PROCESS, Result, sizeof(*Result), &Length), ERROR_SUCCESS);
}

static
VOID
QueryThread(
    _In_ DWORD ThreadId,
    _Out_ PPSNOTIFY_THREAD Result)
{
    DWORD Length = sizeof(*Result);

    RtlZeroMemory(Result, sizeof(*Result));
    Result->ThreadId = ThreadId;
    ok_eq_int(KmtSendBufferToDriver(IOCTL_PSNOTIFY_THREAD, Result, sizeof(*Result), &Length), ERROR_SUCCESS);
}

static
VOID
CheckCreation(
    _In_ PCSTR Label,
    _In_ const PSNOTIFY_PROCESS *Result,
    _In_ DWORD ParentProcessId,
    _In_ PCWSTR CommandLine)
{
    WCHAR Expected[PSNOTIFY_TEXT];

    StringCchPrintfW(Expected, PSNOTIFY_TEXT, L"\\??\\%ls", CommandPath);

    ok(Result->Creations == 1, "%s: %lu creations reported\n", Label, Result->Creations);
    ok(Result->ParentProcessId == ParentProcessId, "%s: parent %lu, expected %lu\n",
       Label, Result->ParentProcessId, ParentProcessId);
    ok(Result->CreatingProcessId == GetCurrentProcessId(), "%s: created by process %lu, expected %lu\n",
       Label, Result->CreatingProcessId, GetCurrentProcessId());
    ok(Result->CreatingThreadId == GetCurrentThreadId(), "%s: created by thread %lu, expected %lu\n",
       Label, Result->CreatingThreadId, GetCurrentThreadId());
    ok(Result->CurrentProcessId == GetCurrentProcessId(), "%s: called in process %lu, expected %lu\n",
       Label, Result->CurrentProcessId, GetCurrentProcessId());
    ok(Result->CurrentThreadId == GetCurrentThreadId(), "%s: called on thread %lu, expected %lu\n",
       Label, Result->CurrentThreadId, GetCurrentThreadId());
    ok(Result->Irql == 0, "%s: called at IRQL %lu\n", Label, Result->Irql);
    ok(Result->NormalApcsDisabled != 0, "%s: normal kernel APCs are enabled\n", Label);
    ok(Result->HasFileObject != 0, "%s: no file object\n", Label);
    ok(Result->FileOpenNameAvailable != 0, "%s: no name the file was opened with\n", Label);
    ok(_wcsicmp(Result->ImageFileName, Expected) == 0, "%s: image '%ls', expected '%ls'\n",
       Label, Result->ImageFileName, Expected);
    ok(wcscmp(Result->CommandLine, CommandLine) == 0, "%s: command line '%ls', expected '%ls'\n",
       Label, Result->CommandLine, CommandLine);
}

static
VOID
CheckThread(
    _In_ PCSTR Label,
    _In_ DWORD ThreadId)
{
    PSNOTIFY_THREAD Result;

    QueryThread(ThreadId, &Result);
    ok(Result.Creations == 1, "%s: %lu creations reported\n", Label, Result.Creations);
    ok(Result.CurrentProcessId == GetCurrentProcessId(), "%s: called in process %lu, expected %lu\n",
       Label, Result.CurrentProcessId, GetCurrentProcessId());
    ok(Result.CurrentThreadId == GetCurrentThreadId(), "%s: called on thread %lu, expected %lu\n",
       Label, Result.CurrentThreadId, GetCurrentThreadId());
    ok(Result.SubsystemsCreations == 1, "%s: %lu creations reported to the subsystems routine\n",
       Label, Result.SubsystemsCreations);
    ok(Result.SubsystemsCurrentProcessId == GetCurrentProcessId(),
       "%s: subsystems routine called in process %lu, expected %lu\n",
       Label, Result.SubsystemsCurrentProcessId, GetCurrentProcessId());
    ok(Result.SubsystemsCurrentThreadId == GetCurrentThreadId(),
       "%s: subsystems routine called on thread %lu, expected %lu\n",
       Label, Result.SubsystemsCurrentThreadId, GetCurrentThreadId());
}

static
VOID
EndChild(
    _In_ PPROCESS_INFORMATION Child)
{
    TerminateProcess(Child->hProcess, 0);
    WaitForSingleObject(Child->hProcess, INFINITE);
}

static
DWORD
WINAPI
ReturnThread(
    _In_ PVOID Parameter)
{
    return PtrToUlong(Parameter);
}

static
VOID
TestSystemThread(VOID)
{
    PSNOTIFY_THREAD Result;
    DWORD ThreadId = 0, Length = sizeof(ThreadId);

    ok_eq_int(KmtSendBufferToDriver(IOCTL_PSNOTIFY_SYSTEM_THREAD, &ThreadId, 0, &Length), ERROR_SUCCESS);
    CheckThread("system thread", ThreadId);
    QueryThread(ThreadId, &Result);
    ok(Result.NonSystemCreations == 0, "system thread: reported as a user thread\n");
}

static
VOID
TestUserThread(VOID)
{
    PSNOTIFY_THREAD Result;
    DWORD ThreadId;
    HANDLE Thread;

    Thread = CreateThread(NULL, 0, ReturnThread, NULL, CREATE_SUSPENDED, &ThreadId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread == NULL)
        return;

    CheckThread("user thread", ThreadId);
    ResumeThread(Thread);
    WaitForSingleObject(Thread, INFINITE);

    QueryThread(ThreadId, &Result);
    ok(Result.Creations == 1, "user thread: %lu creations reported\n", Result.Creations);
    ok(Result.NonSystemCreations == 1, "user thread: %lu creations reported to the non-system routine\n",
       Result.NonSystemCreations);
    ok(Result.NonSystemCurrentProcessId == GetCurrentProcessId(), "user thread: called in process %lu\n",
       Result.NonSystemCurrentProcessId);
    ok(Result.NonSystemCurrentThreadId == ThreadId, "user thread: called on thread %lu, expected %lu\n",
       Result.NonSystemCurrentThreadId, ThreadId);
    CloseHandle(Thread);
}

static
VOID
TestProcess(VOID)
{
    PROCESS_INFORMATION Finished, First, Second;
    WCHAR CommandLine[PSNOTIFY_TEXT];
    PSNOTIFY_PROCESS Result;
    DWORD ExitCode = 0;
    BOOL Success;

    Success = CreateChild(L"/c exit 7", 0, NULL, CommandLine, &Finished);
    ok(Success, "finished: CreateProcessW failed: %lu\n", GetLastError());
    if (!Success)
        return;
    WaitForSingleObject(Finished.hProcess, INFINITE);
    GetExitCodeProcess(Finished.hProcess, &ExitCode);
    ok_eq_int(ExitCode, 7);
    QueryProcess(Finished.dwProcessId, &Result);
    CheckCreation("finished", &Result, GetCurrentProcessId(), CommandLine);
    ok(Result.Exits == 1, "finished: %lu exits reported\n", Result.Exits);

    Success = CreateChild(L"/c rem first", CREATE_SUSPENDED, NULL, CommandLine, &First);
    ok(Success, "suspended: CreateProcessW failed: %lu\n", GetLastError());
    if (!Success)
        return;
    QueryProcess(First.dwProcessId, &Result);
    CheckCreation("suspended", &Result, GetCurrentProcessId(), CommandLine);
    ok(Result.Exits == 0, "suspended: %lu exits reported\n", Result.Exits);
    CheckThread("first thread", First.dwThreadId);

    Success = CreateChild(L"/c rem second", CREATE_SUSPENDED, First.hProcess, CommandLine, &Second);
    ok(Success, "other parent: CreateProcessW failed: %lu\n", GetLastError());
    if (Success)
    {
        QueryProcess(Second.dwProcessId, &Result);
        CheckCreation("other parent", &Result, First.dwProcessId, CommandLine);
        EndChild(&Second);
        QueryProcess(Second.dwProcessId, &Result);
        ok(Result.Exits == 1, "other parent: %lu exits reported\n", Result.Exits);
        CloseHandle(Second.hThread);
        CloseHandle(Second.hProcess);
    }

    EndChild(&First);
    CloseHandle(First.hThread);
    CloseHandle(First.hProcess);
    CloseHandle(Finished.hThread);
    CloseHandle(Finished.hProcess);
}

static
VOID
TestRefusal(VOID)
{
    WCHAR CommandLine[PSNOTIFY_TEXT];
    PSNOTIFY_PROCESS Result;
    PROCESS_INFORMATION Child;
    LONG Status = STATUS_ACCESS_DENIED;
    DWORD Length = 0;
    BOOL Success;

    ok_eq_int(KmtSendBufferToDriver(IOCTL_PSNOTIFY_REFUSE, &Status, sizeof(Status), &Length), ERROR_SUCCESS);
    SetLastError(ERROR_SUCCESS);
    Success = CreateChild(L"/c rem refused", CREATE_SUSPENDED, NULL, CommandLine, &Child);
    ok(!Success, "refused: CreateProcessW succeeded\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "refused: error %lu\n", GetLastError());
    if (Success)
    {
        EndChild(&Child);
        CloseHandle(Child.hThread);
        CloseHandle(Child.hProcess);
    }

    QueryProcess(0, &Result);
    ok(Result.Creations == 1, "refused: %lu creations reported\n", Result.Creations);
    ok(Result.CreationStatus == STATUS_ACCESS_DENIED, "refused: status 0x%08lx\n", Result.CreationStatus);
    ok(wcscmp(Result.CommandLine, CommandLine) == 0, "refused: command line '%ls', expected '%ls'\n",
       Result.CommandLine, CommandLine);
}

START_TEST(PsProcessNotify)
{
    DWORD Error;

    GetSystemDirectoryW(CommandPath, RTL_NUMBER_OF(CommandPath));
    StringCchCatW(CommandPath, RTL_NUMBER_OF(CommandPath), L"\\cmd.exe");

    Error = KmtLoadAndOpenDriver(L"PsProcessNotify", FALSE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
        return;

    TestSystemThread();
    TestUserThread();
    TestProcess();
    TestRefusal();

    KmtCloseDriver();
    KmtUnloadDriver();
}
