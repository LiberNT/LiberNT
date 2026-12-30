/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A growable context stream keeps its order and its claims while it grows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgmms2/context_stream_core.c"
#include <hostrt.h>

#define START_DEPTH 4
#define ENTRIES 5000

static DXGMMS2_CONTEXT_STREAM_MANAGER Manager;
static ULONGLONG NextTag, NextRetired;

static DXGMMS2_CONTEXT_STREAM_HANDLE
CreateStream(ULONG Depth, ULONG Flags, NTSTATUS Expected)
{
    DXGMMS2_CREATE_CONTEXT_STREAM_INFO_V1 Info;
    DXGMMS2_CONTEXT_STREAM_HANDLE Stream = NULL;

    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = sizeof(Info);
    Info.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
    Info.QueueDepth = Depth;
    Info.Flags = Flags;
    HOST_CHECK(Dxgmms2ContextStreamCreate(&Manager, &Info, &Stream) == Expected);
    return Stream;
}

static NTSTATUS
Admit(DXGMMS2_CONTEXT_STREAM_HANDLE Stream, ULONG Kind)
{
    ULONGLONG Sequence = 0, Transaction = 0;
    NTSTATUS Status;

    if (Kind == 0)
    {
        DXGMMS2_ADMIT_CONTEXT_WORK_V1 Work = {sizeof(Work), DXGMMS2_CONTEXT_STREAM_VERSION_1, NextTag + 1};

        Status = Dxgmms2ContextStreamAdmitWork(&Manager, Stream, &Work, &Sequence);
    }
    else if (Kind == 1)
    {
        DXGMMS2_ADMIT_CONTEXT_WAIT_V1 Wait = {sizeof(Wait), DXGMMS2_CONTEXT_STREAM_VERSION_1, 0, 0, 7, NextTag + 1, NextTag + 1};

        Status = Dxgmms2ContextStreamAdmitWait(&Manager, Stream, &Wait, &Sequence);
    }
    else
    {
        DXGMMS2_ADMIT_CONTEXT_SIGNAL_V1 Signal = {sizeof(Signal), DXGMMS2_CONTEXT_STREAM_VERSION_1, 0, 1, &Stream, &Sequence, 9, NextTag + 1, NextTag + 1};

        Status = Dxgmms2ContextStreamAdmitSignal(&Manager, &Signal, &Transaction);
    }
    if (NT_SUCCESS(Status))
    {
        NextTag++;
        HOST_CHECK(Sequence == NextTag);
    }
    return Status;
}

static DXGMMS2_CONTEXT_ACTION_V1
Claim(DXGMMS2_CONTEXT_STREAM_HANDLE Stream, ULONGLONG Tag)
{
    DXGMMS2_CONTEXT_ACTION_V1 Action;

    RtlZeroMemory(&Action, sizeof(Action));
    Action.Size = sizeof(Action);
    Action.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
    HOST_CHECK(Dxgmms2ContextStreamClaimNextAction(&Manager, Stream, &Action) == STATUS_SUCCESS);
    HOST_CHECK(Action.ClientTag == Tag);
    return Action;
}

static VOID
Finish(DXGMMS2_CONTEXT_STREAM_HANDLE Stream, const DXGMMS2_CONTEXT_ACTION_V1 *Action)
{
    HOST_CHECK(Dxgmms2ContextStreamCommitAction(&Manager, Stream, Action->Sequence, Action->ClaimToken, STATUS_SUCCESS) == STATUS_SUCCESS);
    if (Action->Type == Dxgmms2ContextActionWork)
        HOST_CHECK(Dxgmms2ContextStreamCompleteWork(&Manager, Stream, Action->Sequence, STATUS_SUCCESS) == STATUS_SUCCESS);
}

static VOID
Drain(DXGMMS2_CONTEXT_STREAM_HANDLE Stream, ULONG Most)
{
    DXGMMS2_CONTEXT_RETIREMENT_V1 Records[16];
    ULONG Count, Index;

    while (Most != 0)
    {
        HOST_CHECK(NT_SUCCESS(Dxgmms2ContextStreamDrainRetirements(&Manager, Stream, Records, min(Most, 16), &Count)));
        if (Count == 0)
            return;
        for (Index = 0; Index < Count; ++Index)
        {
            NextRetired++;
            HOST_CHECK(Records[Index].ClientTag == NextRetired);
            HOST_CHECK(Records[Index].TerminalStatus == STATUS_SUCCESS);
        }
        Most -= Count;
    }
}

int
main(void)
{
    DXGMMS2_CONTEXT_STREAM_HANDLE Stream;
    DXGMMS2_CONTEXT_ACTION_V1 Action;
    ULONG Index;

    Dxgmms2ContextStreamManagerInitialize(&Manager);
    HOST_CHECK(Dxgmms2ContextStreamManagerStart(&Manager, 1) == STATUS_SUCCESS);

    Stream = CreateStream(START_DEPTH, 0, STATUS_SUCCESS);
    for (Index = 0; Index < START_DEPTH; ++Index)
        HOST_CHECK(Admit(Stream, 0) == STATUS_SUCCESS);
    for (Index = 0; Index < 3; ++Index)
        HOST_CHECK(Admit(Stream, Index) == STATUS_DEVICE_BUSY);
    for (Index = 0; Index < START_DEPTH; ++Index)
    {
        Action = Claim(Stream, Index + 1);
        Finish(Stream, &Action);
    }
    Drain(Stream, MAXULONG);
    HOST_CHECK(Dxgmms2ContextStreamDestroy(&Manager, Stream) == STATUS_SUCCESS);

    (VOID)CreateStream(START_DEPTH, 2, STATUS_INVALID_PARAMETER);
    NextTag = NextRetired = 0;
    Stream = CreateStream(START_DEPTH, DXGMMS2_CONTEXT_STREAM_CREATE_GROWABLE, STATUS_SUCCESS);
    for (Index = 0; Index < START_DEPTH; ++Index)
        HOST_CHECK(Admit(Stream, 0) == STATUS_SUCCESS);
    for (Index = 0; Index < 3; ++Index)
    {
        Action = Claim(Stream, Index + 1);
        Finish(Stream, &Action);
    }
    Drain(Stream, 2);
    Action = Claim(Stream, 4);
    for (Index = START_DEPTH; Index < ENTRIES; ++Index)
        HOST_CHECK(Admit(Stream, Index % 2 != 0 ? 2 : 0) == STATUS_SUCCESS);
    Finish(Stream, &Action);
    for (Index = START_DEPTH; Index < ENTRIES; ++Index)
    {
        Action = Claim(Stream, Index + 1);
        Finish(Stream, &Action);
    }
    HOST_CHECK(Admit(Stream, 1) == STATUS_SUCCESS);
    HOST_CHECK(Dxgmms2ContextStreamResolveWait(&Manager, Stream, NextTag, STATUS_SUCCESS) == STATUS_SUCCESS);
    Drain(Stream, MAXULONG);
    HOST_CHECK(NextRetired == ENTRIES + 1);

    while (NextTag - NextRetired < DXGMMS2_CONTEXT_STREAM_MAX_GROWN_DEPTH)
        HOST_CHECK(Admit(Stream, 0) == STATUS_SUCCESS);
    for (Index = 0; Index < 3; ++Index)
        HOST_CHECK(Admit(Stream, Index) == STATUS_DEVICE_BUSY);
    while (NextRetired < NextTag)
    {
        Action = Claim(Stream, NextRetired + 1);
        Finish(Stream, &Action);
        Drain(Stream, MAXULONG);
    }
    HOST_CHECK(Dxgmms2ContextStreamDestroy(&Manager, Stream) == STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
