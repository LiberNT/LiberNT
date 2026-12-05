/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test NtConvertBetweenAuxiliaryCounterAndPerformanceCounter
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(NtConvertAuxiliaryCounter)
{
    ULONG64 From, To, Back, Error, Error2;
    LARGE_INTEGER Qpc, Frequency;
    NTSTATUS Status;

    NtQueryPerformanceCounter(&Qpc, &Frequency);
    From = Qpc.QuadPart;
    To = Error = 0xdead;
    Status = NtConvertBetweenAuxiliaryCounterAndPerformanceCounter(FALSE, &From, &To, &Error);
#if defined(_M_ARM64)
    ok_ntstatus(Status, STATUS_SUCCESS);
#endif
    if (Status == STATUS_NOT_SUPPORTED)
    {
        ok(To == 0xdead && Error == 0xdead, "outputs %I64u %I64u\n", To, Error);
        skip("no auxiliary counter\n");
        return;
    }
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(To != 0xdead && Error < (ULONG64)Frequency.QuadPart / 100, "converted %I64u, error %I64u\n", To, Error);

    Back = Error2 = 0xdead;
    Status = NtConvertBetweenAuxiliaryCounterAndPerformanceCounter(TRUE, &To, &Back, &Error2);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Back + Error + Error2 + Frequency.QuadPart / 1000 >= From && From + Error + Error2 + Frequency.QuadPart / 1000 >= Back,
       "round trip %I64u -> %I64u -> %I64u\n", From, To, Back);

    Back = 0xdead;
    Status = NtConvertBetweenAuxiliaryCounterAndPerformanceCounter(0x100, &From, &Back, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Back != 0xdead && Back + Frequency.QuadPart / 1000 + Error >= To && To + Frequency.QuadPart / 1000 + Error >= Back,
       "type 0x100 converted %I64u to %I64u\n", From, Back);

    From = 0;
    To = Error = 0xdead;
    Status = NtConvertBetweenAuxiliaryCounterAndPerformanceCounter(FALSE, &From, &To, &Error);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    ok(To == 0xdead && Error == 0xdead, "outputs %I64u %I64u\n", To, Error);

    From = Qpc.QuadPart;
    Status = NtConvertBetweenAuxiliaryCounterAndPerformanceCounter(FALSE, &From, NULL, NULL);
    ok_ntstatus(Status, STATUS_ACCESS_VIOLATION);
    Status = NtConvertBetweenAuxiliaryCounterAndPerformanceCounter(FALSE, NULL, &To, NULL);
    ok_ntstatus(Status, STATUS_ACCESS_VIOLATION);
    Status = NtConvertBetweenAuxiliaryCounterAndPerformanceCounter(FALSE, (PULONGLONG)((ULONG_PTR)&From + 1), &To, NULL);
    ok_ntstatus(Status, STATUS_DATATYPE_MISALIGNMENT);
}
