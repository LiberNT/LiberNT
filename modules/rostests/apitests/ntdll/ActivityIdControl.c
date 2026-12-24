/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how new ETW activity ids are made
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <evntprov.h>
#include <ntwmi.h>

#define ID_COUNT 5000

typedef union _ACTIVITY_ID
{
    GUID Guid;
    ULONG64 Part[2];
} ACTIVITY_ID;

static ULONG (WINAPI *pEtwEventActivityIdControl)(ULONG, GUID *);

static
VOID
TestProcessor(
    _In_ ULONG Processor,
    _Inout_ PULONG64 Base)
{
    ACTIVITY_ID First = { { 0 } }, Second = { { 0 } }, Third = { { 0 } };
    ULONG FirstError, ThirdError, Length = 0;
    NTSTATUS Status;

    if (!SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << Processor))
    {
        skip("Processor %lu cannot be used\n", Processor);
        return;
    }
    FirstError = pEtwEventActivityIdControl(EVENT_ACTIVITY_CTRL_CREATE_ID, &First.Guid);
    ok(FirstError == ERROR_SUCCESS, "Processor %lu: error %lu\n", Processor, FirstError);
    Status = NtTraceControl(EtwActivityIdCreate, NULL, 0, &Second, sizeof(Second), &Length);
    ok(Status == STATUS_SUCCESS, "Processor %lu: status 0x%lx\n", Processor, Status);
    ThirdError = pEtwEventActivityIdControl(EVENT_ACTIVITY_CTRL_CREATE_ID, &Third.Guid);
    ok(ThirdError == ERROR_SUCCESS, "Processor %lu: error %lu\n", Processor, ThirdError);

    if (Status != STATUS_SUCCESS || FirstError != ERROR_SUCCESS || ThirdError != ERROR_SUCCESS)
        return;

    if (!*Base)
        *Base = First.Part[0] & 0xFFFFFFFFFFFFULL;
    ok(First.Part[0] == (*Base | (ULONG64)Processor << 48), "Processor %lu: 0x%I64x, base 0x%I64x\n", Processor,
       First.Part[0], *Base);
    ok(Second.Part[0] == First.Part[0], "Processor %lu: 0x%I64x after 0x%I64x\n", Processor, Second.Part[0],
       First.Part[0]);
    ok(Third.Part[0] == First.Part[0], "Processor %lu: 0x%I64x after 0x%I64x\n", Processor, Third.Part[0],
       First.Part[0]);
    ok(Second.Part[1] > First.Part[1], "Processor %lu: 0x%I64x after 0x%I64x\n", Processor, Second.Part[1],
       First.Part[1]);
    ok(Third.Part[1] > Second.Part[1], "Processor %lu: 0x%I64x after 0x%I64x\n", Processor, Third.Part[1],
       Second.Part[1]);
}

static
VOID
TestMany(VOID)
{
    ACTIVITY_ID Id = { { 0 } }, Last = { { 0 } };
    ULONG Index, Error = ERROR_SUCCESS;

    for (Index = 0; Index < ID_COUNT; Index++)
    {
        Error = pEtwEventActivityIdControl(EVENT_ACTIVITY_CTRL_CREATE_ID, &Id.Guid);
        if (Error != ERROR_SUCCESS || Id.Part[1] <= Last.Part[1])
            break;
        Last = Id;
    }
    ok(Error == ERROR_SUCCESS, "Id %lu returned %lu\n", Index, Error);
    if (Error != ERROR_SUCCESS)
        return;
    ok(Index == ID_COUNT, "Id %lu is 0x%I64x after 0x%I64x\n", Index, Id.Part[1], Last.Part[1]);
}

START_TEST(ActivityIdControl)
{
    static const ULONG Sizes[] = { 0, 8, 15, 17, 32 };
    DWORD_PTR ProcessMask, SystemMask;
    ULONG64 Base = 0, Buffer[4];
    ULONG Index, Length;
    NTSTATUS Status;

    pEtwEventActivityIdControl = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "EtwEventActivityIdControl");
    ok(pEtwEventActivityIdControl != NULL, "EtwEventActivityIdControl is missing\n");
    if (!pEtwEventActivityIdControl)
        return;

    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        Status = NtTraceControl(EtwActivityIdCreate, NULL, 0, Buffer, Sizes[Index], &Length);
        ok(Status == STATUS_INVALID_PARAMETER, "Size %lu: status 0x%lx\n", Sizes[Index], Status);
    }

    if (!GetProcessAffinityMask(GetCurrentProcess(), &ProcessMask, &SystemMask))
    {
        ok(FALSE, "GetProcessAffinityMask failed, error %lu\n", GetLastError());
        return;
    }
    for (Index = 0; Index < sizeof(ProcessMask) * 8; Index++)
    {
        if (ProcessMask & ((DWORD_PTR)1 << Index))
            TestProcessor(Index, &Base);
    }
    TestMany();
    SetThreadAffinityMask(GetCurrentThread(), ProcessMask);
}
