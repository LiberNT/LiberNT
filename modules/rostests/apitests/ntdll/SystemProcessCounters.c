/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the counters and times of the processes in the system process list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static PSYSTEM_PROCESS_INFORMATION
QueryProcesses(VOID)
{
    PVOID Buffer = NULL;
    ULONG Length = 0x10000;
    NTSTATUS Status;

    do
    {
        if (Buffer != NULL)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        Length *= 2;
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
        if (Buffer == NULL)
            return NULL;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Length, NULL);
    } while (Status == STATUS_INFO_LENGTH_MISMATCH);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        return Buffer;
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    return NULL;
}

static PSYSTEM_PROCESS_INFORMATION
FindProcess(PSYSTEM_PROCESS_INFORMATION Information, HANDLE ProcessId)
{
    while (Information->UniqueProcessId != ProcessId)
    {
        if (Information->NextEntryOffset == 0)
            return NULL;
        Information = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Information + Information->NextEntryOffset);
    }
    return Information;
}

START_TEST(SystemProcessCounters)
{
    SYSTEM_TIMEOFDAY_INFORMATION TimeOfDay;
    PSYSTEM_PROCESS_INFORMATION List, Entry, Idle;
    VM_COUNTERS_EX Counters;
    HANDLE Read, Write;
    CHAR Data[1000];
    DWORD Written;
    PVOID Commitment;
    SIZE_T Size = 16 * 1024 * 1024;
    NTSTATUS Status;

    Commitment = NULL;
    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Commitment, 0, &Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Size = 0;
    Status = NtFreeVirtualMemory(NtCurrentProcess(), &Commitment, &Size, MEM_RELEASE);
    ok_ntstatus(Status, STATUS_SUCCESS);

    FillMemory(Data, sizeof(Data), 'x');
    ok(CreatePipe(&Read, &Write, NULL, sizeof(Data)), "CreatePipe failed, error %lu\n", GetLastError());
    ok(WriteFile(Write, Data, sizeof(Data), &Written, NULL), "WriteFile failed, error %lu\n", GetLastError());

    List = QueryProcesses();
    ok(List != NULL, "No process list\n");
    if (List == NULL)
        return;
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessVmCounters, &Counters, sizeof(Counters), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Entry = FindProcess(List, NtCurrentTeb()->ClientId.UniqueProcess);
    ok(Entry != NULL, "This process is not listed\n");
    if (Entry != NULL)
    {
        ok(Entry->QuotaPagedPoolUsage != 0, "No paged pool\n");
        ok(Entry->QuotaNonPagedPoolUsage >= sizeof(Data), "Nonpaged pool %lu\n", (ULONG)Entry->QuotaNonPagedPoolUsage);
        ok(Entry->QuotaPagedPoolUsage == Counters.QuotaPagedPoolUsage, "Paged pool %lu, expected %lu\n",
           (ULONG)Entry->QuotaPagedPoolUsage, (ULONG)Counters.QuotaPagedPoolUsage);
        ok(Entry->QuotaPeakPagedPoolUsage == Counters.QuotaPeakPagedPoolUsage, "Peak paged pool %lu, expected %lu\n",
           (ULONG)Entry->QuotaPeakPagedPoolUsage, (ULONG)Counters.QuotaPeakPagedPoolUsage);
        ok(Entry->QuotaNonPagedPoolUsage == Counters.QuotaNonPagedPoolUsage, "Nonpaged pool %lu, expected %lu\n",
           (ULONG)Entry->QuotaNonPagedPoolUsage, (ULONG)Counters.QuotaNonPagedPoolUsage);
        ok(Entry->QuotaPeakNonPagedPoolUsage == Counters.QuotaPeakNonPagedPoolUsage,
           "Peak nonpaged pool %lu, expected %lu\n", (ULONG)Entry->QuotaPeakNonPagedPoolUsage, (ULONG)Counters.QuotaPeakNonPagedPoolUsage);
        ok(Entry->PeakPagefileUsage == Counters.PeakPagefileUsage, "Peak commitment %lu, expected %lu\n",
           (ULONG)Entry->PeakPagefileUsage, (ULONG)Counters.PeakPagefileUsage);
        ok(Entry->PeakPagefileUsage >= Entry->PagefileUsage + 8 * 1024 * 1024, "Peak commitment %lu, commitment %lu\n",
           (ULONG)Entry->PeakPagefileUsage, (ULONG)Entry->PagefileUsage);
    }

    Status = NtQuerySystemInformation(SystemTimeOfDayInformation, &TimeOfDay, sizeof(TimeOfDay), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Entry = FindProcess(List, UlongToHandle(4));
    ok(Entry != NULL, "The System process is not listed\n");
    Idle = FindProcess(List, NULL);
    ok(Idle != NULL, "The idle process is not listed\n");
    if (Entry != NULL && Idle != NULL)
    {
        ok(Entry->CreateTime.QuadPart >= TimeOfDay.BootTime.QuadPart, "System was created at %I64d, boot at %I64d\n",
           Entry->CreateTime.QuadPart, TimeOfDay.BootTime.QuadPart);
        ok(Idle->CreateTime.QuadPart == Entry->CreateTime.QuadPart, "Idle was created at %I64d, System at %I64d\n",
           Idle->CreateTime.QuadPart, Entry->CreateTime.QuadPart);
    }
    CloseHandle(Read);
    CloseHandle(Write);
    RtlFreeHeap(RtlGetProcessHeap(), 0, List);
}
