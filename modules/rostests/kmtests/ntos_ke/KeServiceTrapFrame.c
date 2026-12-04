/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that handling an exception inside a system service keeps the thread's trap frame
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <kmt_test.h>

static
DECLSPEC_NOINLINE
VOID
RaiseStatus(
    _In_ NTSTATUS Status)
{
    ExRaiseStatus(Status);
}

static
DECLSPEC_NOINLINE
NTSTATUS
RaiseThroughFinally(
    _Out_ PBOOLEAN FinallyRan)
{
    NTSTATUS Status = STATUS_SUCCESS;

    *FinallyRan = FALSE;
    _SEH2_TRY
    {
        _SEH2_TRY
        {
            RaiseStatus(STATUS_DATATYPE_MISALIGNMENT);
        }
        _SEH2_FINALLY
        {
            *FinallyRan = TRUE;
        }
        _SEH2_END;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

START_TEST(KeServiceTrapFrame)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PKTRAP_FRAME TrapFrame = Thread->TrapFrame;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN FinallyRan;
    ULONG Index;

    if (skip(TrapFrame != NULL, "the test does not run inside a system service\n"))
        return;

    _SEH2_TRY
    {
        RaiseStatus(STATUS_ACCESS_VIOLATION);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok_eq_hex(Status, STATUS_ACCESS_VIOLATION);
    ok_eq_pointer(Thread->TrapFrame, TrapFrame);

    for (Index = 0; Index < 3; Index++)
    {
        Status = RaiseThroughFinally(&FinallyRan);
        ok_eq_hex(Status, STATUS_DATATYPE_MISALIGNMENT);
        ok_eq_bool(FinallyRan, TRUE);
        ok_eq_pointer(Thread->TrapFrame, TrapFrame);
    }

    Status = STATUS_SUCCESS;
    _SEH2_TRY
    {
        ProbeForWrite((PVOID)(ULONG_PTR)0x10001, sizeof(ULONG), sizeof(ULONG));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok_eq_hex(Status, STATUS_DATATYPE_MISALIGNMENT);
    ok_eq_pointer(Thread->TrapFrame, TrapFrame);
}
