/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pins the \PendingRenameMutex object that smss creates at boot
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * Windows 11 reference (black box): a Mutant named PendingRenameMutex sits
 * at the root of the object manager namespace; it is visible in every
 * object-namespace listing of a live Windows system (vitaliy.org container
 * internals study shows it at the silo root on a running Windows 10/11).
 * Its existence in user mode is not optional: kernel32's MoveFileExW with
 * MOVEFILE_DELAY_UNTIL_REBOOT runs in the calling user process and has to
 * open and wait on this mutex to serialize writers of the
 * PendingFileRenameOperations registry value, so opening it with
 * SYNCHRONIZE | MUTANT_QUERY_STATE has to succeed for user processes.
 * The mutant starts unowned, so a zero-timeout wait acquires it.
 */
#include "precomp.h"

START_TEST(PendingRenameMutex)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE MutantHandle = (HANDLE)0xdeadbeef;
    NTSTATUS Status;
    DWORD WaitResult;

    RtlInitUnicodeString(&Name, L"\\PendingRenameMutex");
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);

    Status = NtOpenMutant(&MutantHandle, SYNCHRONIZE | MUTANT_QUERY_STATE, &ObjectAttributes);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        skip("no \\PendingRenameMutex, cannot pin its behavior\n");
        return;
    }

    /* smss creates it unowned: acquiring must not block */
    WaitResult = WaitForSingleObject(MutantHandle, 0);
    ok(WaitResult == WAIT_OBJECT_0, "zero-timeout wait returned %lu\n", WaitResult);
    if (WaitResult == WAIT_OBJECT_0)
    {
        Status = NtReleaseMutant(MutantHandle, NULL);
        ok_ntstatus(Status, STATUS_SUCCESS);
    }

    NtClose(MutantHandle);
}
