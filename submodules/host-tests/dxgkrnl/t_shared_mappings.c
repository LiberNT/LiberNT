/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A moved allocation has its GPU mappings rewritten in every process of its adapter
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#ifndef __MINGW_ATTRIB_UNUSED
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#endif
#include "drivers/directx/dxgkrnl/context.c"
#include <hostrt.h>

#define PROCESS_COUNT 5

static DXGKRNL_PROCESS Processes[PROCESS_COUNT];
static BOOLEAN Maps[PROCESS_COUNT];
static NTSTATUS FlushStatus[PROCESS_COUNT];
static ULONG Refreshed[PROCESS_COUNT], Flushed[PROCESS_COUNT];
static LONG PinnedAtRefresh[PROCESS_COUNT];
static PDXGKVMM_ALLOCATION ExpectedAllocation;

static ULONG
IndexOf(PDXGKRNL_PROCESS Process)
{
    ULONG Index = (ULONG)(Process - Processes);

    HOST_CHECK(Index < PROCESS_COUNT);
    return Index;
}

BOOLEAN
DxgkGpuVaRefreshAllocation(PDXGKRNL_ADAPTER Adapter, PDXGKRNL_PROCESS Process, PDXGKVMM_ALLOCATION Allocation)
{
    ULONG Index = IndexOf(Process);

    HOST_CHECK(Adapter == Process->Adapter);
    HOST_CHECK(Allocation == ExpectedAllocation);
    Refreshed[Index]++;
    PinnedAtRefresh[Index] = Process->Lifetime.ReferenceCount;
    return Maps[Index];
}

NTSTATUS
DxgkGpuVaFlushPageTableUpdates(PDXGKRNL_PROCESS Process)
{
    ULONG Index = IndexOf(Process);

    HOST_CHECK_MSG(Refreshed[Index] == Flushed[Index] + 1, "process %lu is flushed right after its own rewrite", Index);
    Flushed[Index]++;
    return FlushStatus[Index];
}

PETHREAD NTAPI
PsGetCurrentThread(VOID)
{
    return (PETHREAD)(ULONG_PTR)0x1000;
}

static DXGKRNL_ADAPTER Adapter, OtherAdapter;
static DXGKVMM_ALLOCATION Allocation;

static VOID
AddProcess(ULONG Index, PDXGKRNL_ADAPTER Owner, BOOLEAN PagingProcess, DXGK_PROCESS_LIFETIME_STATE State, BOOLEAN MapsAllocation)
{
    PDXGKRNL_PROCESS Process = &Processes[Index];

    Process->Adapter = Owner;
    Process->PagingProcess = PagingProcess;
    Process->Lifetime.ReferenceCount = 1;
    Process->Lifetime.State = State;
    Maps[Index] = MapsAllocation;
    InsertTailList(&DxgkProcessListHead, &Process->GlobalProcessListEntry);
}

static VOID
Setup(VOID)
{
    RtlZeroMemory(Processes, sizeof(Processes));
    RtlZeroMemory(Refreshed, sizeof(Refreshed));
    RtlZeroMemory(Flushed, sizeof(Flushed));
    RtlZeroMemory(FlushStatus, sizeof(FlushStatus));
    RtlZeroMemory(PinnedAtRefresh, sizeof(PinnedAtRefresh));
    RtlZeroMemory(&Allocation, sizeof(Allocation));
    ExInitializeFastMutex(&DxgkProcessListLock);
    InitializeListHead(&DxgkProcessListHead);
    Allocation.Adapter = &Adapter;
    ExpectedAllocation = &Allocation;
    AddProcess(0, &Adapter, FALSE, DxgkProcessLifetimeReady, TRUE);
    AddProcess(1, &OtherAdapter, FALSE, DxgkProcessLifetimeReady, TRUE);
    AddProcess(2, &Adapter, TRUE, DxgkProcessLifetimeReady, TRUE);
    AddProcess(3, &Adapter, FALSE, DxgkProcessLifetimeCreating, TRUE);
    AddProcess(4, &Adapter, FALSE, DxgkProcessLifetimeReady, TRUE);
}

static VOID
CheckPinsReleased(PCSTR Case)
{
    ULONG Index;

    for (Index = 0; Index < PROCESS_COUNT; ++Index)
    {
        HOST_CHECK_MSG(Processes[Index].Lifetime.ReferenceCount == 1, "%s: process %lu holds %ld references afterwards", Case, Index, Processes[Index].Lifetime.ReferenceCount);
        HOST_CHECK_MSG(Processes[Index].GlobalProcessListEntry.Flink != NULL, "%s: process %lu is still listed", Case, Index);
    }
}

static VOID
EveryProcessOfTheAdapter(VOID)
{
    Setup();
    HOST_CHECK_MSG(DxgkRefreshAllocationMappings(&Adapter, &Allocation, TRUE), "every process: all flushes are reported as done");
    HOST_CHECK_MSG(Refreshed[0] == 1 && Refreshed[4] == 1, "the mappings of both ready processes of the adapter were rewritten once (%lu, %lu)", Refreshed[0], Refreshed[4]);
    HOST_CHECK_MSG(Refreshed[1] == 0, "a process of another adapter is left alone");
    HOST_CHECK_MSG(Refreshed[2] == 0, "the paging process is left alone");
    HOST_CHECK_MSG(Refreshed[3] == 0, "a process still being created is left alone");
    HOST_CHECK_MSG(PinnedAtRefresh[0] == 2 && PinnedAtRefresh[4] == 2, "each process is pinned while its mappings are rewritten");
    HOST_CHECK_MSG(Flushed[0] == 1 && Flushed[4] == 1, "each rewritten process is flushed once");
    CheckPinsReleased("every process");
}

static VOID
OnlyProcessesThatMapIt(VOID)
{
    Setup();
    Maps[0] = FALSE;
    DxgkRefreshAllocationMappings(&Adapter, &Allocation, TRUE);
    HOST_CHECK_MSG(Refreshed[0] == 1 && Refreshed[4] == 1, "every ready process of the adapter is searched");
    HOST_CHECK_MSG(Flushed[0] == 0, "a process without a mapping of the allocation is not flushed");
    HOST_CHECK_MSG(Flushed[4] == 1, "the process that maps it is flushed");
    CheckPinsReleased("mapping processes");
}

static VOID
NoFlushRequested(VOID)
{
    Setup();
    DxgkRefreshAllocationMappings(&Adapter, &Allocation, FALSE);
    HOST_CHECK_MSG(Refreshed[0] == 1 && Refreshed[4] == 1, "without a flush the mappings are still rewritten");
    HOST_CHECK_MSG(Flushed[0] == 0 && Flushed[4] == 0, "without a flush nothing is flushed");
    CheckPinsReleased("no flush");
}

static VOID
FailedFlush(VOID)
{
    Setup();
    FlushStatus[0] = STATUS_NO_MEMORY;
    HOST_CHECK_MSG(!DxgkRefreshAllocationMappings(&Adapter, &Allocation, TRUE), "failed flush: the failure is reported");
    HOST_CHECK_MSG(Refreshed[4] == 1 && Flushed[4] == 1, "failed flush: the next process is still rewritten and flushed");
    CheckPinsReleased("failed flush");
}

int main(void)
{
    EveryProcessOfTheAdapter();
    OnlyProcessesThatMapIt();
    NoFlushRequested();
    FailedFlush();
    return HOST_CHECK_DONE();
}
