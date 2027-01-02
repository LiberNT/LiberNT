/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test ending a process that never had a thread and creating threads in it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static
ULONG
HandleCountOf(
    _In_ HANDLE Handle)
{
    OBJECT_BASIC_INFORMATION Info;
    NTSTATUS Status;

    Status = NtQueryObject(Handle, ObjectBasicInformation, &Info, sizeof(Info), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status) ? Info.HandleCount : 0;
}

static
VOID
Test_ThreadlessProcessClosesInheritedHandles(VOID)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    PROCESS_BASIC_INFORMATION Basic;
    HANDLE Read;
    HANDLE Write;
    HANDLE Process = NULL;
    DWORD Available;
    NTSTATUS Status;
    BOOL Peeked;

    if (!CreatePipe(&Read, &Write, &Attributes, 0))
    {
        skip("CreatePipe failed with %lu\n", GetLastError());
        return;
    }
    ok(SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0), "SetHandleInformation failed with %lu\n", GetLastError());

    Status = NtCreateProcessEx(&Process, PROCESS_ALL_ACCESS, NULL, NtCurrentProcess(),
                               PROCESS_CREATE_FLAGS_INHERIT_HANDLES, NULL, NULL, NULL, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        CloseHandle(Read);
        CloseHandle(Write);
        return;
    }

    ok_long(HandleCountOf(Write), 2);

    Status = NtTerminateProcess(Process, STATUS_UNSUCCESSFUL);
    ok_ntstatus(Status, STATUS_NOTHING_TO_TERMINATE);
    ok_long(WaitForSingleObject(Process, 0), WAIT_OBJECT_0);

    Status = NtQueryInformationProcess(Process, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) ok_ntstatus(Basic.ExitStatus, STATUS_PENDING);

    ok_long(HandleCountOf(Write), 1);

    NtClose(Process);
    ok_long(HandleCountOf(Write), 1);

    CloseHandle(Write);
    SetLastError(0xdeadbeef);
    Available = 0xdeadbeef;
    Peeked = PeekNamedPipe(Read, NULL, 0, NULL, &Available, NULL);
    ok(!Peeked, "PeekNamedPipe succeeded with %lu bytes available\n", Available);
    ok_long(GetLastError(), ERROR_BROKEN_PIPE);

    CloseHandle(Read);
}

static
ULONG
ThreadCountOf(
    _In_ HANDLE Process)
{
    PROCESS_BASIC_INFORMATION Basic;
    PSYSTEM_PROCESS_INFORMATION Entry;
    PVOID Buffer;
    ULONG Size = 0x100000;
    ULONG Count = 0;
    NTSTATUS Status;

    Status = NtQueryInformationProcess(Process, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return 0;

    Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Buffer == NULL) return 0;

    Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    for (Entry = Buffer; NT_SUCCESS(Status); Entry = (PVOID)((PUCHAR)Entry + Entry->NextEntryOffset))
    {
        if ((ULONG_PTR)Entry->UniqueProcessId == Basic.UniqueProcessId) Count = Entry->NumberOfThreads;
        if (Entry->NextEntryOffset == 0) break;
    }

    HeapFree(GetProcessHeap(), 0, Buffer);
    return Count;
}

static
VOID
CheckNoNewThread(
    _In_ HANDLE Process)
{
    HANDLE Thread = NULL;
    NTSTATUS Status;

    Status = NtCreateThreadEx(&Thread, THREAD_ALL_ACCESS, NULL, Process, (PVOID)GetModuleHandleW(NULL), NULL,
                              THREAD_CREATE_FLAGS_CREATE_SUSPENDED, 0, 0, 0, NULL);
    ok_ntstatus(Status, STATUS_PROCESS_IS_TERMINATING);
    ok_long(ThreadCountOf(Process), 0);

    if (Thread != NULL)
    {
        NtTerminateThread(Thread, STATUS_UNSUCCESSFUL);
        NtClose(Thread);
    }
}

static
VOID
Test_NoThreadInTerminatedThreadlessProcess(VOID)
{
    HANDLE Process = NULL;
    NTSTATUS Status;

    Status = NtCreateProcessEx(&Process, PROCESS_ALL_ACCESS, NULL, NtCurrentProcess(), 0, NULL, NULL, NULL, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = NtTerminateProcess(Process, STATUS_UNSUCCESSFUL);
    ok_ntstatus(Status, STATUS_NOTHING_TO_TERMINATE);

    CheckNoNewThread(Process);
    NtClose(Process);
}

static
VOID
Test_NoThreadInEndedProcess(VOID)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    WCHAR Path[MAX_PATH];
    NTSTATUS Status;
    BOOL Created;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Created = CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Info);
    ok(Created, "CreateProcessW failed with %lu\n", GetLastError());
    if (!Created) return;

    Status = NtTerminateProcess(Info.hProcess, STATUS_UNSUCCESSFUL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(WaitForSingleObject(Info.hProcess, INFINITE), WAIT_OBJECT_0);
    ok_long(WaitForSingleObject(Info.hThread, INFINITE), WAIT_OBJECT_0);

    CheckNoNewThread(Info.hProcess);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

START_TEST(NtTerminateProcess)
{
    Test_ThreadlessProcessClosesInheritedHandles();
    Test_NoThreadInTerminatedThreadlessProcess();
    Test_NoThreadInEndedProcess();
}
