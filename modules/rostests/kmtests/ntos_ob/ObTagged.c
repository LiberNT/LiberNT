/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the tagged object reference and open routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define TEST_TAG 'tgOT'

START_TEST(ObTagged)
{
    PEPROCESS Process = PsGetCurrentProcess();
    HANDLE Handle = NULL;
    LONG_PTR Before, After;
    NTSTATUS Status;

    Before = ObfReferenceObject(Process) - 1;
    ObDereferenceObject(Process);

    ok(ObReferenceObjectSafeWithTag(Process, TEST_TAG), "ObReferenceObjectSafeWithTag failed\n");
    After = ObfReferenceObject(Process) - 1;
    ObDereferenceObject(Process);
    ok(After == Before + 1, "the safe reference added %Id references\n", After - Before);
    ObDereferenceObjectDeferDeleteWithTag(Process, TEST_TAG);

    Status = ObReferenceObjectByPointerWithTag(Process, PROCESS_QUERY_INFORMATION, *PsProcessType, KernelMode, TEST_TAG);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) ObfDereferenceObjectWithTag(Process, TEST_TAG);
    Status = ObReferenceObjectByPointerWithTag(Process, 0, *PsThreadType, KernelMode, TEST_TAG);
    ok_eq_hex(Status, STATUS_OBJECT_TYPE_MISMATCH);

    Status = ObOpenObjectByPointerWithTag(Process, OBJ_KERNEL_HANDLE, NULL, PROCESS_QUERY_LIMITED_INFORMATION,
                                          *PsProcessType, KernelMode, TEST_TAG, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Handle != NULL, "no handle\n");
    if (NT_SUCCESS(Status)) ZwClose(Handle);
    Handle = NULL;
    Status = ObOpenObjectByPointerWithTag(Process, OBJ_KERNEL_HANDLE, NULL, 0, *PsThreadType, KernelMode, TEST_TAG, &Handle);
    ok_eq_hex(Status, STATUS_OBJECT_TYPE_MISMATCH);

    After = ObfReferenceObject(Process) - 1;
    ObDereferenceObject(Process);
    ok(After == Before, "the reference count drifted from %Id to %Id\n", Before, After);
}
