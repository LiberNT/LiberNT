/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Query and change the adjustment of the system time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SYSTEMTIME_PRIVILEGE 12

START_TEST(SystemTimeAdjustment)
{
    static const BOOL Values[] = { 1, 2, 0x80, 0x100, 0x101 };
    DWORD Adjustment = 0, Increment = 0, New, Other;
    BOOL Disabled = 0x55, State;
    ULONG i;
    BOOLEAN Enabled;
    NTSTATUS Status;

    ok(GetSystemTimeAdjustment(&Adjustment, &Increment, &Disabled), "Error %lu\n", GetLastError());
    ok(Adjustment && Increment, "Got %lu and %lu\n", Adjustment, Increment);
    ok(Disabled == FALSE || Disabled == TRUE, "Got %d\n", Disabled);

    Status = RtlAdjustPrivilege(SYSTEMTIME_PRIVILEGE, FALSE, FALSE, &Enabled);
    if (!NT_SUCCESS(Status))
    {
        skip("The system time cannot be changed: %lx\n", Status);
        return;
    }
    SetLastError(0xdeadbeef);
    ok(!SetSystemTimeAdjustment(Increment, TRUE), "Changed the time without the privilege\n");
    ok_err(ERROR_PRIVILEGE_NOT_HELD);

    RtlAdjustPrivilege(SYSTEMTIME_PRIVILEGE, TRUE, FALSE, &Enabled);
    SetLastError(0xdeadbeef);
    ok(SetSystemTimeAdjustment(Increment + 1, FALSE), "Error %lu\n", GetLastError());
    ok_err(0xdeadbeef);
    ok(GetSystemTimeAdjustment(&New, &Other, &State), "Error %lu\n", GetLastError());
    ok(New == Increment + 1 && Other == Increment && !State, "Got %lu, %lu and %d\n", New, Other, State);
    for (i = 0; i < RTL_NUMBER_OF(Values); i++)
    {
        ok(SetSystemTimeAdjustment(Increment, Values[i]), "%x: error %lu\n", Values[i], GetLastError());
        ok(GetSystemTimeAdjustment(&New, &Other, &State), "%x: error %lu\n", Values[i], GetLastError());
        ok(Other == Increment && State == (BOOLEAN)Values[i], "%x: got %lu and %x\n", Values[i], Other, State);
    }
    SetSystemTimeAdjustment(Adjustment, Disabled);
    RtlAdjustPrivilege(SYSTEMTIME_PRIVILEGE, FALSE, FALSE, &Enabled);
}
