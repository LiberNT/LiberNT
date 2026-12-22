/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for NtAllocateUuids and changes of the system time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define ONE_SECOND 10000000LL
#define MAX_TRIES 1000000

typedef struct _ALLOCATION
{
    ULARGE_INTEGER Time;
    ULONG Range;
    ULONG Sequence;
    UCHAR Seed[6];
} ALLOCATION;

static
BOOL
Allocate(
    _In_ PCSTR Label,
    _Out_ ALLOCATION *Allocation)
{
    LARGE_INTEGER Before, After;
    NTSTATUS Status;
    ULONG Tries = 0;

    RtlZeroMemory(Allocation, sizeof(*Allocation));
    do
    {
        NtQuerySystemTime(&Before);
        Status = NtAllocateUuids(&Allocation->Time, &Allocation->Range, &Allocation->Sequence, Allocation->Seed);
    } while (Status == STATUS_RETRY && ++Tries < MAX_TRIES);
    NtQuerySystemTime(&After);

    ok(Status == STATUS_SUCCESS, "%s: status 0x%lx after %lu tries\n", Label, Status, Tries);
    if (Status != STATUS_SUCCESS)
        return FALSE;
    ok(Allocation->Range == 10000, "%s: range %lu\n", Label, Allocation->Range);
    ok((LONGLONG)Allocation->Time.QuadPart >= Before.QuadPart - ONE_SECOND &&
       (LONGLONG)Allocation->Time.QuadPart < After.QuadPart,
       "%s: time %I64u, the clock was between %I64d and %I64d\n", Label, Allocation->Time.QuadPart,
       Before.QuadPart, After.QuadPart);
    return TRUE;
}

static
BOOL
MoveClock(
    _In_ LONGLONG Offset)
{
    LARGE_INTEGER Time;
    NTSTATUS Status;

    NtQuerySystemTime(&Time);
    Time.QuadPart += Offset;
    Status = NtSetSystemTime(&Time, NULL);
    ok(Status == STATUS_SUCCESS, "NtSetSystemTime returned 0x%lx\n", Status);
    return NT_SUCCESS(Status);
}

static
VOID
CheckNext(
    _In_ PCSTR Label,
    _In_ const ALLOCATION *First,
    _In_ const ALLOCATION *Second)
{
    ok(Second->Time.QuadPart >= First->Time.QuadPart + First->Range, "%s: time %I64u after %I64u\n", Label,
       Second->Time.QuadPart, First->Time.QuadPart);
    ok(Second->Sequence == First->Sequence, "%s: sequence 0x%lx after 0x%lx\n", Label, Second->Sequence,
       First->Sequence);
    ok(!memcmp(Second->Seed, First->Seed, sizeof(First->Seed)), "%s: the seed has changed\n", Label);
}

static
VOID
TestBurst(VOID)
{
    static ALLOCATION Burst[500];
    NTSTATUS Status = STATUS_SUCCESS;
    LARGE_INTEGER Start, Now;
    ULONG Index;

    NtQuerySystemTime(&Start);
    do
    {
        NtQuerySystemTime(&Now);
    } while (Now.QuadPart - Start.QuadPart < ONE_SECOND);

    for (Index = 0; Index < ARRAYSIZE(Burst) && Status == STATUS_SUCCESS; Index++)
    {
        Status = NtAllocateUuids(&Burst[Index].Time, &Burst[Index].Range, &Burst[Index].Sequence,
                                 Burst[Index].Seed);
    }
    ok(Status == STATUS_SUCCESS, "Call %lu in a row returned 0x%lx\n", Index, Status);
    if (Status != STATUS_SUCCESS)
        return;
    for (Index = 1; Index < ARRAYSIZE(Burst); Index++)
        CheckNext("burst", &Burst[Index - 1], &Burst[Index]);
}

static
VOID
TestClock(
    _In_ LONGLONG Offset,
    _In_ BOOL NewSequence)
{
    ALLOCATION Before, Back, Next, Forward;
    BOOL Allocated;

    if (!Allocate("before", &Before) || !MoveClock(-Offset))
        return;
    Allocated = Allocate("set back", &Back) && Allocate("next", &Next);
    if (!MoveClock(Offset) || !Allocated)
        return;

    if (NewSequence)
    {
        ok(Back.Time.QuadPart < Before.Time.QuadPart, "%I64d: time %I64u after %I64u\n", Offset,
           Back.Time.QuadPart, Before.Time.QuadPart);
        ok(Back.Sequence == Before.Sequence + 1, "%I64d: sequence 0x%lx after 0x%lx\n", Offset, Back.Sequence,
           Before.Sequence);
    }
    else
    {
        CheckNext("set back a little", &Before, &Back);
    }
    CheckNext("next", &Back, &Next);
    if (Allocate("set forward", &Forward))
        CheckNext("set forward", &Next, &Forward);
}

START_TEST(NtAllocateUuids)
{
    ALLOCATION First, Second;
    BOOLEAN Enabled;

    if (!Allocate("first", &First) || !Allocate("second", &Second))
        return;
    CheckNext("second", &First, &Second);
    TestBurst();

    if (!NT_SUCCESS(RtlAdjustPrivilege(SE_SYSTEMTIME_PRIVILEGE, TRUE, FALSE, &Enabled)))
    {
        skip("Setting the system time needs an administrator\n");
        return;
    }
    TestClock(3600 * ONE_SECOND, TRUE);
    TestClock(2 * ONE_SECOND, TRUE);
    TestClock(ONE_SECOND / 100, FALSE);
    RtlAdjustPrivilege(SE_SYSTEMTIME_PRIVILEGE, Enabled, FALSE, &Enabled);
}
