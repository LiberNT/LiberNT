/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that new ETW activity ids are unique, also when the system time is set back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <evntprov.h>

#define ONE_SECOND 10000000LL
#define ID_COUNT 16
#define MAX_TRIES 1000000

static ULONG (WINAPI *pEtwEventActivityIdControl)(ULONG, GUID *);
static GUID Ids[4 * ID_COUNT];
static ULONG Count;

static
VOID
CreateIds(
    _In_ PCSTR Label)
{
    static const GUID Zero;
    ULONG Index, Other, Error, Tries;

    for (Index = 0; Index < ID_COUNT; Index++)
    {
        Tries = 0;
        do
        {
            Error = pEtwEventActivityIdControl(EVENT_ACTIVITY_CTRL_CREATE_ID, &Ids[Count]);
        } while (Error == ERROR_RETRY && ++Tries < MAX_TRIES);
        ok(Error == ERROR_SUCCESS, "%s: id %lu returned %lu after %lu tries\n", Label, Index, Error, Tries);
        if (Error != ERROR_SUCCESS)
            return;
        ok(memcmp(&Ids[Count], &Zero, sizeof(Zero)) != 0, "%s: id %lu is empty\n", Label, Index);
        for (Other = 0; Other < Count; Other++)
        {
            if (!memcmp(&Ids[Other], &Ids[Count], sizeof(Ids[Count])))
                break;
        }
        ok(Other == Count, "%s: id %lu is the same as id %lu\n", Label, Count, Other);
        Count++;
    }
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

START_TEST(EtwActivityId)
{
    BOOLEAN Enabled;

    pEtwEventActivityIdControl = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "EtwEventActivityIdControl");
    ok(pEtwEventActivityIdControl != NULL, "EtwEventActivityIdControl is missing\n");
    if (!pEtwEventActivityIdControl)
        return;
    CreateIds("first");

    if (!NT_SUCCESS(RtlAdjustPrivilege(SE_SYSTEMTIME_PRIVILEGE, TRUE, FALSE, &Enabled)))
    {
        skip("Setting the system time needs an administrator\n");
        return;
    }
    if (MoveClock(-3600 * ONE_SECOND))
    {
        CreateIds("set back");
        CreateIds("next");
        if (MoveClock(3600 * ONE_SECOND))
            CreateIds("set forward");
    }
    RtlAdjustPrivilege(SE_SYSTEMTIME_PRIVILEGE, Enabled, FALSE, &Enabled);
}
