/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The size of a thread stack that is asked for as a reservation, and the right and the flags a caller needs to
 *              get one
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

static VOID TestCreate(HANDLE Process, SIZE_T Reserve, NTSTATUS Expected, PCSTR What)
{
    HANDLE Thread = NULL;
    NTSTATUS Status;

    Status = NtCreateThreadEx(&Thread, THREAD_ALL_ACCESS, NULL, Process, (PVOID)NativeRoutine, NULL, 0, 0, 0, Reserve, NULL);
    ok(Status == Expected, "%s, reserve %p: status %lx, expected %lx\n", What, (PVOID)Reserve, Status, Expected);
    ok((Thread != NULL) == !!NT_SUCCESS(Status), "%s, reserve %p: thread %p\n", What, (PVOID)Reserve, Thread);
    if (NT_SUCCESS(Status) && Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
}

static VOID TestProcessAccess(VOID)
{
    static const struct
    {
        ACCESS_MASK Access;
        NTSTATUS Status;
        PCSTR What;
    } Cases[] =
    {
        { PROCESS_QUERY_LIMITED_INFORMATION, STATUS_ACCESS_DENIED, "query right" },
        { PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, STATUS_ACCESS_DENIED, "memory rights" },
        { PROCESS_CREATE_THREAD, STATUS_SUCCESS, "thread right" },
    };
    const SIZE_T TooLarge = (SIZE_T)1 << (sizeof(SIZE_T) * 8 - 2);
    HANDLE Process, Event;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        if (!DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &Process, Cases[i].Access, FALSE, 0))
        {
            ok(FALSE, "%s: DuplicateHandle: %lu\n", Cases[i].What, GetLastError());
            continue;
        }
        TestCreate(Process, 0, Cases[i].Status, Cases[i].What);
        if (!NT_SUCCESS(Cases[i].Status))
            TestCreate(Process, TooLarge, Cases[i].Status, Cases[i].What);
        CloseHandle(Process);
    }

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEventW: %lu\n", GetLastError());
    TestCreate(Event, 0, STATUS_OBJECT_TYPE_MISMATCH, "event");
    TestCreate(Event, TooLarge, STATUS_OBJECT_TYPE_MISMATCH, "event");
    CloseHandle(Event);

    TestCreate(NULL, TooLarge, STATUS_INVALID_HANDLE, "no handle");
    TestCreate((HANDLE)(LONG_PTR)(LONG)0x80000004, 0, STATUS_INVALID_HANDLE, "kernel handle");
    TestCreate((HANDLE)(LONG_PTR)(LONG)0x80000004, TooLarge, STATUS_INVALID_HANDLE, "kernel handle");
}

static VOID TestCreateFlags(VOID)
{
    static const ULONG Flags[] = { 0x80, 0x81, 0x100, 0x80000000, 0xFFFFFF80 };
    HANDLE Thread;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Flags); i++)
    {
        Thread = NULL;
        Status = NtCreateThreadEx(&Thread, THREAD_ALL_ACCESS, NULL, NtCurrentProcess(), (PVOID)NativeRoutine, NULL,
                                  Flags[i], 0, 0, 0, NULL);
        ok(Status == STATUS_INVALID_PARAMETER_7, "flags %lx: status %lx\n", Flags[i], Status);
        ok(Thread == NULL, "flags %lx: thread %p\n", Flags[i], Thread);
        if (NT_SUCCESS(Status) && Thread != NULL)
        {
            WaitForSingleObject(Thread, INFINITE);
            CloseHandle(Thread);
        }

        Status = NtCreateThreadEx((PHANDLE)1, THREAD_ALL_ACCESS, NULL, NULL, NULL, NULL, Flags[i], 0, 0, 0, NULL);
        ok(Status == STATUS_INVALID_PARAMETER_7, "flags %lx, no handle and no process: status %lx\n", Flags[i], Status);
    }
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

    TestProcessAccess();
    TestCreateFlags();
}
