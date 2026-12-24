/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test exception filters that run more than once for the same guarded block
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <pseh/pseh2.h>

#define TEST_CODE 0xE0001234
#define NESTED_CODE 0xE0005678

static ULONG FilterCalls;
static ULONG NestedCalls;

static
DECLSPEC_NOINLINE
LONG
UseStack(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    volatile UCHAR Buffer[4096];
    ULONG Index;

    for (Index = 0; Index < sizeof(Buffer); Index++)
        Buffer[Index] = 0xCC;

    FilterCalls++;
    if (Pointers->ExceptionRecord->ExceptionCode == NESTED_CODE)
        NestedCalls++;
    else if (Pointers->ExceptionRecord->NumberParameters == 1)
        RaiseException(NESTED_CODE, 0, 0, NULL);

    for (Index = 0; Index < sizeof(Buffer); Index++)
    {
        if (Buffer[Index] != 0xCC)
            return EXCEPTION_EXECUTE_HANDLER;
    }
    return EXCEPTION_CONTINUE_EXECUTION;
}

static
DECLSPEC_NOINLINE
ULONG
RaiseAndCheckStack(
    _In_ ULONG Parameters)
{
    volatile UCHAR Guard[2048];
    ULONG_PTR Parameter = 0;
    ULONG Index, Changed = 0;

    for (Index = 0; Index < sizeof(Guard); Index++)
        Guard[Index] = 0x5A;

    RaiseException(TEST_CODE, 0, Parameters, &Parameter);

    for (Index = 0; Index < sizeof(Guard); Index++)
        Changed += (Guard[Index] != 0x5A);
    return Changed;
}

START_TEST(pseh_filter_reuse)
{
    volatile ULONG Changed[6];
    volatile ULONG Round;
    volatile BOOL Handled = FALSE;

    for (Round = 0; Round < ARRAYSIZE(Changed); Round++)
        Changed[Round] = MAXDWORD;

    _SEH2_TRY
    {
        for (Round = 0; Round < ARRAYSIZE(Changed); Round++)
            Changed[Round] = RaiseAndCheckStack(Round >= 3);
    }
    _SEH2_EXCEPT(UseStack(_SEH2_GetExceptionInformation()))
    {
        Handled = TRUE;
    }
    _SEH2_END;

    ok(!Handled, "A filter found its own stack changed\n");
    ok(FilterCalls == 9, "The filter ran %lu times\n", FilterCalls);
    ok(NestedCalls == 3, "The filter ran %lu times inside itself\n", NestedCalls);
    for (Round = 0; Round < ARRAYSIZE(Changed); Round++)
        ok(Changed[Round] == 0, "Round %lu: %lu bytes of the caller's stack changed\n", Round, Changed[Round]);
}
