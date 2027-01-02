/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the power manager tells a session's window manager when it starts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

typedef struct _SESSION_POWER_INIT_REPLY
{
    PBOOLEAN NoMoreInput;
    PBOOLEAN ForceMonitorOff;
    PVOID Reserved[2];
    ULONG Values[8];
} SESSION_POWER_INIT_REPLY, *PSESSION_POWER_INIT_REPLY;

C_ASSERT(sizeof(PVOID) != 8 || sizeof(SESSION_POWER_INIT_REPLY) == 0x40);

static
NTSTATUS
QuerySessionPowerInit(
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    RtlFillMemory(Buffer, Length, 0xCC);
    return ZwPowerInformation(SessionPowerInit, InputBuffer, InputBufferLength, Buffer, Length);
}

static
BOOLEAN
IsUntouched(
    _In_reads_bytes_(Length) const UCHAR *Buffer,
    _In_ ULONG Length)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (Buffer[Index] != 0xCC)
            return FALSE;
    }

    return TRUE;
}

START_TEST(PoSessionPowerInit)
{
    SESSION_POWER_INIT_REPLY First, Second;
    UCHAR Large[0x80];
    ULONG Input = 0;
    ULONG Index;
    NTSTATUS Status;

    Status = QuerySessionPowerInit(NULL, 0, &First, sizeof(First));
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ok(First.NoMoreInput != NULL, "no input flag is NULL\n");
    ok(First.ForceMonitorOff != NULL, "monitor off flag is NULL\n");
    if (First.NoMoreInput != NULL)
    {
        ok(MmIsAddressValid(First.NoMoreInput), "no input flag %p is not mapped\n", First.NoMoreInput);
        trace("no input flag %p = %u\n", First.NoMoreInput, *First.NoMoreInput);
        ok(*First.NoMoreInput <= TRUE, "no input flag holds %u\n", *First.NoMoreInput);
    }
    if (First.ForceMonitorOff != NULL)
    {
        ok(MmIsAddressValid(First.ForceMonitorOff), "monitor off flag %p is not mapped\n", First.ForceMonitorOff);
        trace("monitor off flag %p = %u\n", First.ForceMonitorOff, *First.ForceMonitorOff);
        ok(*First.ForceMonitorOff <= TRUE, "monitor off flag holds %u\n", *First.ForceMonitorOff);
    }
    ok(First.NoMoreInput != First.ForceMonitorOff, "both flags are at %p\n", First.NoMoreInput);
    trace("state %p %p\n", First.Reserved[0], First.Reserved[1]);
    for (Index = 0; Index < RTL_NUMBER_OF(First.Values); Index++)
        trace("value %lu is 0x%lx\n", Index, First.Values[Index]);

    Status = QuerySessionPowerInit(NULL, 0, &Second, sizeof(Second));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_pointer(Second.NoMoreInput, First.NoMoreInput);
    ok_eq_pointer(Second.ForceMonitorOff, First.ForceMonitorOff);

    Status = QuerySessionPowerInit(NULL, 0, Large, sizeof(First) - 1);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(IsUntouched(Large, sizeof(First) - 1), "a short buffer was written\n");

    Status = QuerySessionPowerInit(NULL, 0, Large, sizeof(Large));
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(IsUntouched(Large, sizeof(Large)), "a long buffer was written\n");

    Status = QuerySessionPowerInit(NULL, 0, Large, 0);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    Status = QuerySessionPowerInit(&Input, sizeof(Input), &Second, sizeof(Second));
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok(IsUntouched((PUCHAR)&Second, sizeof(Second)), "the reply was written with an input buffer\n");
}

START_TEST(PoSystemVideoState)
{
    ULONG State[2];
    NTSTATUS Status;

    State[0] = State[1] = 0xCCCCCCCC;
    Status = ZwPowerInformation(SystemVideoState, NULL, 0, State, sizeof(ULONG));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(State[0], 1UL);
    ok_eq_ulong(State[1], 0xCCCCCCCC);

    State[0] = 0xCCCCCCCC;
    Status = ZwPowerInformation(SystemVideoState, NULL, 0, State, sizeof(ULONG) - 1);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok_eq_ulong(State[0], 0xCCCCCCCC);

    State[0] = State[1] = 0xCCCCCCCC;
    Status = ZwPowerInformation(SystemVideoState, NULL, 0, State, sizeof(State));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(State[0], 1UL);
    ok_eq_ulong(State[1], 0xCCCCCCCC);

    Status = ZwPowerInformation(SystemVideoState, NULL, 0, NULL, 0);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    State[0] = 0xCCCCCCCC;
    State[1] = 0;
    Status = ZwPowerInformation(SystemVideoState, &State[1], sizeof(ULONG), State, sizeof(ULONG));
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    ok_eq_ulong(State[0], 0xCCCCCCCC);
}
