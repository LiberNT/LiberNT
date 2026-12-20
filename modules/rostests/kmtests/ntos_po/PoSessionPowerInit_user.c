/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process asking for what the power manager tells a session's window manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ndk/pofuncs.h>

START_TEST(PoSessionPowerInitUser)
{
    UCHAR Reply[0x40];
    NTSTATUS Status;
    ULONG Index;
    BOOLEAN Untouched = TRUE;

    RtlFillMemory(Reply, sizeof(Reply), 0xCC);
    Status = NtPowerInformation(SessionPowerInit, NULL, 0, Reply, sizeof(Reply));
    ok_eq_hex(Status, STATUS_ACCESS_DENIED);
    for (Index = 0; Index < sizeof(Reply); Index++)
    {
        if (Reply[Index] != 0xCC)
            Untouched = FALSE;
    }
    ok(Untouched, "a process was handed the session's power state\n");
}

START_TEST(PoSystemVideoStateUser)
{
    ULONG State = 0xCCCCCCCC;
    NTSTATUS Status;

    Status = NtPowerInformation(SystemVideoState, NULL, 0, &State, sizeof(State));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(State, 1UL);
}
