/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the exception codes of SSE floating-point errors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <xmmintrin.h>

#define MXCSR_DEFAULT 0x1F80

static const struct
{
    PCSTR Name;
    CHAR Operation;
    ULONG Left;
    ULONG Right;
    ULONG Unmasked;
    NTSTATUS Status64;
    NTSTATUS Status32;
} Tests[] =
{
    { "invalid",         '/', 0x00000000, 0x00000000, 0x0080, STATUS_FLOAT_INVALID_OPERATION, STATUS_FLOAT_MULTIPLE_TRAPS },
    { "denormal",        '/', 0x00000001, 0x3F800000, 0x0100, STATUS_FLOAT_INVALID_OPERATION, STATUS_FLOAT_MULTIPLE_TRAPS },
    { "zero divide",     '/', 0x3F800000, 0x00000000, 0x0200, STATUS_FLOAT_DIVIDE_BY_ZERO,    STATUS_FLOAT_MULTIPLE_TRAPS },
    { "overflow",        '*', 0x7F7FFFFF, 0x7F7FFFFF, 0x0400, STATUS_FLOAT_OVERFLOW,          STATUS_FLOAT_MULTIPLE_FAULTS },
    { "underflow",       '*', 0x00800001, 0x00800001, 0x0800, STATUS_FLOAT_UNDERFLOW,         STATUS_FLOAT_MULTIPLE_FAULTS },
    { "inexact",         '/', 0x3F800000, 0x40400000, 0x1000, STATUS_FLOAT_INEXACT_RESULT,    STATUS_FLOAT_MULTIPLE_FAULTS },
    { "two at a time",   '/', 0x00000000, 0x00000000, 0x0280, STATUS_FLOAT_INVALID_OPERATION, STATUS_FLOAT_MULTIPLE_TRAPS },
};

START_TEST(SimdExceptionCode)
{
    volatile NTSTATUS Status;
    volatile ULONG Parameters;
    volatile ULONG_PTR First, Second;
    volatile float Result;
    float Left, Right;
    NTSTATUS Expected;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        RtlCopyMemory(&Left, &Tests[Index].Left, sizeof(Left));
        RtlCopyMemory(&Right, &Tests[Index].Right, sizeof(Right));
        Expected = sizeof(PVOID) == 8 ? Tests[Index].Status64 : Tests[Index].Status32;
        Status = STATUS_SUCCESS;
        Parameters = 0;
        First = Second = 0xCCCC;

        _SEH2_TRY
        {
            _mm_setcsr(MXCSR_DEFAULT & ~Tests[Index].Unmasked);
            if (Tests[Index].Operation == '/')
                Result = _mm_cvtss_f32(_mm_div_ss(_mm_load_ss(&Left), _mm_load_ss(&Right)));
            else
                Result = _mm_cvtss_f32(_mm_mul_ss(_mm_load_ss(&Left), _mm_load_ss(&Right)));
        }
        _SEH2_EXCEPT((Parameters = _SEH2_GetExceptionInformation()->ExceptionRecord->NumberParameters,
                      First = _SEH2_GetExceptionInformation()->ExceptionRecord->ExceptionInformation[0],
                      Second = _SEH2_GetExceptionInformation()->ExceptionRecord->ExceptionInformation[1],
                      EXCEPTION_EXECUTE_HANDLER))
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        _mm_setcsr(MXCSR_DEFAULT);

        ok(Status == Expected, "%s: got %lx, expected %lx\n", Tests[Index].Name, Status, Expected);
        ok(Parameters == 2, "%s: %lu parameters\n", Tests[Index].Name, Parameters);
        ok(First == 0, "%s: first parameter %lx\n", Tests[Index].Name, (ULONG)First);
        ok((Second & 0x1F80) == (MXCSR_DEFAULT & ~Tests[Index].Unmasked) && (Second & 0x3F) != 0,
           "%s: second parameter %lx\n", Tests[Index].Name, (ULONG)Second);
    }
    (void)Result;
}
