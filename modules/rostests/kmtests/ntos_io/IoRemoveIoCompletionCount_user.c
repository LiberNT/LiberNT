/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NtRemoveIoCompletionEx with a record count whose size wraps around
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

/* The records of this count take 4 GB of 16 bytes each, more than the 32 bits the size is told in */
#define WRAPPING_RECORDS 0x10000000

START_TEST(IoRemoveIoCompletionCount)
{
    FILE_IO_COMPLETION_INFORMATION Entry;
    LARGE_INTEGER NoWait;
    HANDLE Port;
    PVOID Unwritable;
    ULONG Removed;
    NTSTATUS Status;

    Status = NtCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        return;
    }

    Unwritable = VirtualAlloc(NULL, PAGE_SIZE, MEM_RESERVE, PAGE_NOACCESS);
    ok(Unwritable != NULL, "VirtualAlloc failed with %lu\n", GetLastError());
    if (Unwritable == NULL)
    {
        NtClose(Port);
        return;
    }

    Status = NtSetIoCompletion(Port,
                               (PVOID)(ULONG_PTR)0x1111,
                               (PVOID)(ULONG_PTR)0x2222,
                               STATUS_SUCCESS,
                               0x3333);
    ok_eq_hex(Status, STATUS_SUCCESS);

    NoWait.QuadPart = 0;
    Removed = 0xdeadbeef;
    Status = NtRemoveIoCompletionEx(Port,
                                    Unwritable,
                                    WRAPPING_RECORDS,
                                    &Removed,
                                    &NoWait,
                                    FALSE);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok_eq_ulong(Removed, 0xdeadbeef);

    /* A call refused before its first record took nothing off the port */
    RtlZeroMemory(&Entry, sizeof(Entry));
    Status = NtRemoveIoCompletion(Port,
                                  &Entry.KeyContext,
                                  &Entry.ApcContext,
                                  &Entry.IoStatusBlock,
                                  &NoWait);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_pointer(Entry.KeyContext, (PVOID)(ULONG_PTR)0x1111);
    ok_eq_pointer(Entry.ApcContext, (PVOID)(ULONG_PTR)0x2222);
    ok_eq_hex(Entry.IoStatusBlock.Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Entry.IoStatusBlock.Information, 0x3333);

    VirtualFree(Unwritable, 0, MEM_RELEASE);
    NtClose(Port);
}
