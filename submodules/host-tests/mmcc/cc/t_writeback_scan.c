/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the lazy-writer scan over maps whose writeback fails
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#include "ntos/cc/api/ccclose.c"
#include "ntos/cc/api/ccinit.c"
#include <hostrt.h>

static CC_NT_MAP Maps[2];
static ULONG Dirty[2], Attempts[2];
static NTSTATUS Errors[2];
static ULONG Next, Refusals, Releases;
static BOOLEAN StartLazyScan;

static ULONG MapIndex(PCC_MAP Map)
{
    ULONG Index = (ULONG)(CONTAINING_RECORD(Map, CC_NT_MAP, Map) - Maps);

    HOST_CHECK(Index < RTL_NUMBER_OF(Maps));
    return Index;
}

PCC_MAP CcDirtyNextMapAccept(PCC_CACHE Cache, BOOLEAN (*Accept)(PCC_MAP Map), PBOOLEAN Accepted)
{
    ULONG Tries, Index;
    KIRQL OldIrql;

    HOST_CHECK(Cache == &CcNtCache);
    if (StartLazyScan && Attempts[0] == 1)
    {
        ULONG Flushed;

        StartLazyScan = FALSE;
        HOST_CHECK(CcRosFlushDirtyPages(~0u, &Flushed, TRUE, TRUE) == STATUS_IO_DEVICE_ERROR && Flushed == 0);
    }
    for (Tries = 0; Tries < RTL_NUMBER_OF(Maps); Tries++)
    {
        Index = Next++ % RTL_NUMBER_OF(Maps);
        if (Dirty[Index] == 0)
            continue;
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        *Accepted = Accept(&Maps[Index].Map);
        KeLowerIrql(OldIrql);
        return &Maps[Index].Map;
    }
    return NULL;
}

NTSTATUS CcMapFlush(PCC_MAP Map, ULONG64 Offset, ULONG64 Length, ULONG MaximumPages, PCC_FLUSH_LOG_ROUTINE LogRoutine,
                    PVOID LogContext, PULONG PagesFlushed)
{
    ULONG Index = MapIndex(Map);

    HOST_CHECK(Offset == 0 && Length == (ULONG64)-1 && LogRoutine == NULL && LogContext == &Maps[Index]);
    HOST_CHECK(Maps[Index].ReferenceCount > 1 && !KeReadStateEvent(&Maps[Index].LazyWriteGate));
    Attempts[Index]++;
    if (NT_SUCCESS(Errors[Index]))
    {
        *PagesFlushed = min(Dirty[Index], MaximumPages);
        Dirty[Index] -= *PagesFlushed;
    }
    return Errors[Index];
}

static BOOLEAN NTAPI RefuseWrite(PVOID Context, BOOLEAN Wait)
{
    (void)Context;
    (void)Wait;
    Refusals++;
    return FALSE;
}

static BOOLEAN NTAPI AcquireWrite(PVOID Context, BOOLEAN Wait)
{
    ULONG Index;

    (void)Wait;
    for (Index = 0; Index < RTL_NUMBER_OF(Maps); Index++)
        HOST_CHECK(Context == &Maps[Index] || Maps[Index].ReferenceCount == 1);
    return TRUE;
}

static VOID NTAPI ReleaseWrite(PVOID Context) { HOST_CHECK(Context == &Maps[1]); Releases++; }

static VOID ResetMap(ULONG Index, ULONG Pages, NTSTATUS Error)
{
    PCC_NT_MAP NtMap = &Maps[Index];
    PCC_NT_MAP_BUCKET Bucket = CcNtMapBucket(NtMap->Pointers);

    if (NtMap->Link.Flink)
        RemoveEntryList(&NtMap->Link);
    RtlZeroMemory(NtMap, sizeof(*NtMap));
    NtMap->ReferenceCount = 1;
    KeInitializeEvent(&NtMap->LazyWriteGate, SynchronizationEvent, TRUE);
    InsertTailList(&Bucket->List, &NtMap->Link);
    Dirty[Index] = Pages;
    Errors[Index] = Error;
    Attempts[Index] = 0;
}

static NTSTATUS Flush(ULONG Target, BOOLEAN Wait, ULONG Expected)
{
    ULONG Written = ~0u;
    NTSTATUS Status = CcRosFlushDirtyPages(Target, &Written, Wait, FALSE);

    HOST_CHECK_MSG(Written == Expected, "wrote %u pages, expected %u", Written, Expected);
    HOST_CHECK(Maps[0].ReferenceCount == 1 && Maps[1].ReferenceCount == 1);
    HOST_CHECK(KeReadStateEvent(&Maps[0].LazyWriteGate) && KeReadStateEvent(&Maps[1].LazyWriteGate));
    HOST_CHECK(HostIrql == PASSIVE_LEVEL && !KeAreApcsDisabled());
    return Status;
}

int main(void)
{
    CcNtInitializeMapTable();
    ResetMap(0, 1, STATUS_IO_DEVICE_ERROR);
    ResetMap(1, 3, STATUS_SUCCESS);
    Maps[1].Callbacks.AcquireForLazyWrite = AcquireWrite;
    Maps[1].Callbacks.ReleaseFromLazyWrite = ReleaseWrite;
    Maps[1].LazyWriteContext = &Maps[1];
    HOST_CHECK(Flush(~0u, TRUE, 3) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(Attempts[0] == 1 && Dirty[0] == 1 && Dirty[1] == 0 && Releases == 1);
    Errors[0] = STATUS_SUCCESS;
    HOST_CHECK(Flush(~0u, TRUE, 1) == STATUS_SUCCESS && Dirty[0] == 0);

    Dirty[0] = 1;
    Maps[0].Callbacks.AcquireForLazyWrite = RefuseWrite;
    Dirty[1] = 4;
    HOST_CHECK(Flush(2, FALSE, 2) == STATUS_SUCCESS && Dirty[1] == 2);
    HOST_CHECK(Flush(~0u, FALSE, 2) == STATUS_SUCCESS && Dirty[0] == 1 && Dirty[1] == 0);
    HOST_CHECK(Refusals > 0 && Refusals <= 2);

    ResetMap(0, 2, STATUS_SUCCESS);
    ResetMap(1, 2, STATUS_SUCCESS);
    HOST_CHECK(Flush(3, TRUE, 3) == STATUS_SUCCESS && Dirty[0] + Dirty[1] == 1);

    /* Run the lazy writer between the shutdown scan's visits to a failed map */
    ResetMap(0, 1, STATUS_IO_DEVICE_ERROR);
    ResetMap(1, 0, STATUS_SUCCESS);
    StartLazyScan = TRUE;
    HOST_CHECK(Flush(~0u, TRUE, 0) == STATUS_IO_DEVICE_ERROR && !StartLazyScan);
    HOST_CHECK(Attempts[0] == 2 && Dirty[0] == 1);
    Errors[0] = STATUS_SUCCESS;
    HOST_CHECK(Flush(~0u, TRUE, 1) == STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
