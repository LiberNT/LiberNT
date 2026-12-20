/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How a thread's window manager slot is set and cleared
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

static UCHAR SlotFirst;
static UCHAR SlotSecond;
static UCHAR SlotThird;
static UCHAR SlotStranger;

static
VOID
CheckSlot(
    _In_ PETHREAD Thread,
    _In_opt_ PVOID Expected,
    _In_z_ PCSTR Step)
{
    PVOID Current = PsGetThreadWin32Thread(Thread);

    ok(Current == Expected, "%s: the slot holds %p, expected %p\n", Step, Current, Expected);
    Current = PsGetCurrentThreadWin32Thread();
    ok(Current == Expected, "%s: the current thread's slot holds %p, expected %p\n", Step, Current, Expected);
}

static
VOID
NTAPI
SlotThreadRoutine(
    _In_ PVOID Context)
{
    PETHREAD Thread = PsGetCurrentThread();
    PVOID Previous;

    UNREFERENCED_PARAMETER(Context);

    CheckSlot(Thread, NULL, "a new system thread");

    PsSetThreadWin32Thread(Thread, &SlotFirst, NULL);
    CheckSlot(Thread, &SlotFirst, "set from empty");

    PsSetThreadWin32Thread(Thread, &SlotSecond, NULL);
    CheckSlot(Thread, &SlotSecond, "set over a value, naming no old value");

    PsSetThreadWin32Thread(Thread, &SlotThird, &SlotStranger);
    CheckSlot(Thread, &SlotThird, "set over a value, naming another old value");

    Previous = PsSetThreadWin32Thread(Thread, NULL, &SlotStranger);
    ok_eq_pointer(Previous, &SlotThird);
    CheckSlot(Thread, &SlotThird, "clear naming another old value");

    Previous = PsSetThreadWin32Thread(Thread, NULL, NULL);
    ok_eq_pointer(Previous, &SlotThird);
    CheckSlot(Thread, &SlotThird, "clear naming no old value");

    Previous = PsSetThreadWin32Thread(Thread, NULL, &SlotThird);
    ok_eq_pointer(Previous, &SlotThird);
    CheckSlot(Thread, NULL, "clear naming the old value");

    Previous = PsGetThreadWin32Thread(Thread);
    if (Previous != NULL)
        PsSetThreadWin32Thread(Thread, NULL, Previous);
    ok_eq_pointer(PsGetThreadWin32Thread(Thread), NULL);

    PsTerminateSystemThread(STATUS_SUCCESS);
}

START_TEST(PsWin32Thread)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE ThreadHandle;
    PETHREAD Thread;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, &ObjectAttributes, NULL, NULL, SlotThreadRoutine, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&Thread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ObDereferenceObject(Thread);
    }
    ObCloseHandle(ThreadHandle, KernelMode);
}
