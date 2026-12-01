/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test thread prefetching state and the maximum file section size
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

static BOOLEAN OtherThreadState;
static BOOLEAN OtherThreadPrevious;

static
VOID
NTAPI
OtherThread(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    OtherThreadState = PsIsCurrentThreadPrefetching();
    OtherThreadPrevious = PsSetCurrentThreadPrefetching(TRUE);
    PsSetCurrentThreadPrefetching(FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

START_TEST(PsPrefetching)
{
    OBJECT_ATTRIBUTES Attributes;
    HANDLE ThreadHandle;
    PVOID Thread;
    ULONGLONG MaximumSize;
    BOOLEAN Initial;
    NTSTATUS Status;

    Initial = PsIsCurrentThreadPrefetching();
    ok(Initial == FALSE, "a new test thread is prefetching: %u\n", Initial);
    ok_eq_uint(PsSetCurrentThreadPrefetching(TRUE), Initial);
    ok_eq_uint(PsIsCurrentThreadPrefetching(), TRUE);
    ok_eq_uint(PsSetCurrentThreadPrefetching(TRUE), TRUE);
    ok_eq_uint(PsSetCurrentThreadPrefetching((BOOLEAN)2), TRUE);
    ok_eq_uint(PsIsCurrentThreadPrefetching(), TRUE);

    OtherThreadState = 0xff;
    OtherThreadPrevious = 0xff;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&ThreadHandle, SYNCHRONIZE, &Attributes, NULL, NULL, OtherThread, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, &Thread, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, NULL);
            ObDereferenceObject(Thread);
        }
        ZwClose(ThreadHandle);
        ok_eq_uint(OtherThreadState, FALSE);
        ok_eq_uint(OtherThreadPrevious, FALSE);
    }
    ok_eq_uint(PsIsCurrentThreadPrefetching(), TRUE);

    ok_eq_uint(PsSetCurrentThreadPrefetching(FALSE), TRUE);
    ok_eq_uint(PsIsCurrentThreadPrefetching(), FALSE);
    ok_eq_uint(PsSetCurrentThreadPrefetching(FALSE), FALSE);

    MaximumSize = MmGetMaximumFileSectionSize();
    trace("maximum file section size 0x%I64x\n", MaximumSize);
    ok(MaximumSize != 0 && (MaximumSize & (PAGE_SIZE - 1)) == 0, "maximum file section size 0x%I64x\n", MaximumSize);
    ok(MmGetMaximumFileSectionSize() == MaximumSize, "the maximum file section size changed\n");
}
