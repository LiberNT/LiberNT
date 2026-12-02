/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test per-process memory accounting in SystemProcessInformation
 * COPYRIGHT:   Copyright 2026 xor <xor@example.com>
 */

#include "precomp.h"

static
PSYSTEM_PROCESS_INFORMATION
QueryProcessList(VOID)
{
    PVOID Buffer = NULL;
    ULONG Size = 0x10000;
    ULONG Needed = 0;
    NTSTATUS Status;

    for (;;)
    {
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (Buffer == NULL)
            return NULL;

        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, &Needed);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            break;

        RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        Size = Needed + 0x10000;
    }

    if (NT_SUCCESS(Status))
        return Buffer;

    ok(Status == STATUS_SUCCESS, "NtQuerySystemInformation(SystemProcessInformation) returned 0x%lx\n", Status);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    return NULL;
}

static
PSYSTEM_PROCESS_INFORMATION
FindOwnProcess(
    _In_ PSYSTEM_PROCESS_INFORMATION Process)
{
    ULONG_PTR OwnPid = (ULONG_PTR)GetCurrentProcessId();

    for (;;)
    {
        if ((ULONG_PTR)Process->UniqueProcessId == OwnPid)
            return Process;
        if (Process->NextEntryOffset == 0)
            return NULL;
        Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset);
    }
}

static
PSYSTEM_PROCESS_INFORMATION
SnapshotOwnProcess(VOID)
{
    PSYSTEM_PROCESS_INFORMATION List = QueryProcessList();
    PSYSTEM_PROCESS_INFORMATION Own = NULL;
    PSYSTEM_PROCESS_INFORMATION Copy = NULL;

    if (List != NULL)
    {
        Own = FindOwnProcess(List);
        ok(Own != NULL, "own process missing from SystemProcessInformation\n");
        if (Own != NULL)
        {
            Copy = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Copy));
            if (Copy != NULL)
                RtlCopyMemory(Copy, Own, sizeof(*Copy));
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, List);
    }
    return Copy;
}

static
VOID
FreeSnapshot(
    _In_opt_ PSYSTEM_PROCESS_INFORMATION Snapshot)
{
    if (Snapshot != NULL)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Snapshot);
}

START_TEST(SystemProcessMemory)
{
    PSYSTEM_PROCESS_INFORMATION Before = NULL;
    PSYSTEM_PROCESS_INFORMATION Committed = NULL;
    PSYSTEM_PROCESS_INFORMATION Decommitted = NULL;
    PVOID Base = NULL;
    SIZE_T ReserveSize = 64 * 1024 * 1024;
    SIZE_T CommitSize = 32 * 1024 * 1024;
    SIZE_T Size;
    NTSTATUS Status;

    Before = SnapshotOwnProcess();
    ok(Before != NULL, "no baseline process snapshot\n");
    if (Before == NULL)
        return;

    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &ReserveSize,
                                     MEM_RESERVE, PAGE_READWRITE);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Size = CommitSize;
    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size,
                                     MEM_COMMIT, PAGE_READWRITE);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Committed = SnapshotOwnProcess();
    ok(Committed != NULL, "no committed process snapshot\n");
    if (Committed != NULL)
    {
        trace("commit: pagefile %Iu -> %Iu, private %Iu -> %Iu, peak %Iu\n",
              (size_t)Before->PagefileUsage, (size_t)Committed->PagefileUsage,
              (size_t)Before->PrivatePageCount, (size_t)Committed->PrivatePageCount,
              (size_t)Committed->PeakPagefileUsage);
        ok(Committed->PagefileUsage >= Before->PagefileUsage + CommitSize / 2,
           "SystemProcessInformation PagefileUsage did not grow in bytes\n");
        ok(Committed->PrivatePageCount >= Before->PrivatePageCount + CommitSize / 2,
           "SystemProcessInformation PrivatePageCount is not a byte count\n");
        ok(Committed->PeakPagefileUsage >= Committed->PagefileUsage,
           "peak pagefile usage below current usage\n");
    }

    Size = CommitSize;
    Status = NtFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_DECOMMIT);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Decommitted = SnapshotOwnProcess();
    ok(Decommitted != NULL, "no decommitted process snapshot\n");
    if (Committed != NULL && Decommitted != NULL)
    {
        trace("decommit: pagefile %Iu, peak %Iu, committed peak input %Iu\n",
              (size_t)Decommitted->PagefileUsage, (size_t)Decommitted->PeakPagefileUsage,
              (size_t)Committed->PagefileUsage);
        ok(Decommitted->PeakPagefileUsage >= Committed->PagefileUsage,
           "peak pagefile usage did not survive decommit\n");
    }

Cleanup:
    if (Base != NULL)
    {
        Size = 0;
        NtFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_RELEASE);
    }
    FreeSnapshot(Before);
    FreeSnapshot(Committed);
    FreeSnapshot(Decommitted);
}
