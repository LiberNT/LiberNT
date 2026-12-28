/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The size of a thread stack that is asked for as a reservation
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static ULONG_PTR StackSize;

static VOID ReadStackSize(VOID)
{
    PTEB Teb = NtCurrentTeb();

    StackSize = (ULONG_PTR)Teb->NtTib.StackBase - (ULONG_PTR)Teb->DeallocationStack;
}

static DWORD WINAPI Win32Routine(PVOID Parameter)
{
    ReadStackSize();
    return 0;
}

static ULONG NTAPI NativeRoutine(PVOID Parameter)
{
    ReadStackSize();
    RtlExitUserThread(STATUS_SUCCESS);
    return 0;
}

START_TEST(ThreadStackReserve)
{
    static const ULONGLONG Sizes[] = { 0x200000, 0x210000, 0x100000000, 0x100010000, 0x300200000, 0x20000000000 };
    HANDLE Thread;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
    {
        if (Sizes[i] > MAXULONG_PTR)
            continue;

        StackSize = 0;
        Thread = CreateThread(NULL, (SIZE_T)Sizes[i], Win32Routine, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        ok(Thread != NULL, "%I64x: CreateThread: %lu\n", Sizes[i], GetLastError());
        if (Thread != NULL)
        {
            WaitForSingleObject(Thread, INFINITE);
            CloseHandle(Thread);
            ok(StackSize == Sizes[i], "%I64x: CreateThread stack of %p\n", Sizes[i], (PVOID)StackSize);
        }

        StackSize = 0;
        Status = RtlCreateUserThread(NtCurrentProcess(), NULL, FALSE, 0, (SIZE_T)Sizes[i], 0x1000,
                                     (PVOID)NativeRoutine, NULL, &Thread, NULL);
        ok(Status == STATUS_SUCCESS, "%I64x: RtlCreateUserThread: %lx\n", Sizes[i], Status);
        if (NT_SUCCESS(Status))
        {
            WaitForSingleObject(Thread, INFINITE);
            CloseHandle(Thread);
            ok(StackSize == Sizes[i], "%I64x: RtlCreateUserThread stack of %p\n", Sizes[i], (PVOID)StackSize);
        }
    }
}
