/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process that has ended while a handle to it stays open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <tlhelp32.h>

static LONG
CountListed(SYSTEM_INFORMATION_CLASS Class, ULONG ProcessId, PULONG Threads, NTSTATUS *Status)
{
    PSYSTEM_PROCESS_INFORMATION Info;
    PVOID Buffer = NULL;
    ULONG Size = 0x10000;
    LONG Count = 0;

    *Threads = 0;
    do
    {
        if (Buffer)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        Size *= 2;
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (!Buffer)
        {
            *Status = STATUS_NO_MEMORY;
            return -1;
        }
        *Status = NtQuerySystemInformation(Class, Buffer, Size, NULL);
    } while (*Status == STATUS_INFO_LENGTH_MISMATCH && Size < 0x4000000);

    if (!NT_SUCCESS(*Status))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        return -1;
    }
    for (Info = Buffer;; Info = (PVOID)((PUCHAR)Info + Info->NextEntryOffset))
    {
        if (HandleToUlong(Info->UniqueProcessId) == ProcessId)
        {
            Count++;
            *Threads = Info->NumberOfThreads;
        }
        if (!Info->NextEntryOffset)
            break;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    return Count;
}

static LONG
CountSnapshot(ULONG ProcessId)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    LONG Count = 0;
    BOOL More;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return -1;
    for (More = Process32FirstW(Snapshot, &Entry); More; More = Process32NextW(Snapshot, &Entry))
        Count += Entry.th32ProcessID == ProcessId;
    CloseHandle(Snapshot);
    return Count;
}

static VOID
TestList(PCSTR When, ULONG ProcessId, LONG Expected)
{
    static const SYSTEM_INFORMATION_CLASS Classes[] = { SystemProcessInformation, SystemExtendedProcessInformation };
    ULONG Index, Threads;
    NTSTATUS Status;
    LONG Count;

    for (Index = 0; Index < RTL_NUMBER_OF(Classes); Index++)
    {
        Count = CountListed(Classes[Index], ProcessId, &Threads, &Status);
        ok(Count == Expected, "%s, class %d: listed %ld times with %lu threads, status 0x%08lx\n", When, Classes[Index], Count, Threads, Status);
    }
    Count = CountSnapshot(ProcessId);
    ok(Count == Expected, "%s, snapshot: listed %ld times\n", When, Count);
}

START_TEST(ExitedProcess)
{
    WCHAR Command[] = L"cmd.exe /c exit 7";
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Again;
    DWORD Code = 0;
    NTSTATUS Status;

    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        skip("CreateProcessW failed with %lu\n", GetLastError());
        return;
    }
    TestList("running", Process.dwProcessId, 1);
    ResumeThread(Process.hThread);
    WaitForSingleObject(Process.hProcess, INFINITE);
    WaitForSingleObject(Process.hThread, INFINITE);

    TestList("ended, both handles open", Process.dwProcessId, 0);
    CloseHandle(Process.hThread);
    TestList("ended, process handle open", Process.dwProcessId, 0);

    ok(GetExitCodeProcess(Process.hProcess, &Code) && Code == 7, "exit code %lu\n", Code);
    SetLastError(0xdeadbeef);
    Again = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Process.dwProcessId);
    ok(Again != NULL, "OpenProcess failed with %lu\n", GetLastError());
    if (Again)
        CloseHandle(Again);
    Status = NtTerminateProcess(Process.hProcess, 9);
    ok(Status == STATUS_PROCESS_IS_TERMINATING, "NtTerminateProcess returned 0x%08lx\n", Status);
    ok(GetExitCodeProcess(Process.hProcess, &Code) && Code == 7, "exit code %lu after another end\n", Code);
    CloseHandle(Process.hProcess);
    TestList("ended, no handle open", Process.dwProcessId, 0);
}
