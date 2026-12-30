/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     The working-set watch query copies to the caller's buffer without its lock and keeps the records when
 *              the copy fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ps/psaccessors.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <unistd.h>

static EPROCESS Process;
static PSP_WS_WATCH Watch;
static int Locked, Faults;
static BOOLEAN FailCopy;
static PUCHAR Pages;
static SIZE_T PageSize;

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    HOST_CHECK(SpinLock == &Watch.SpinLock);
    HOST_CHECK_MSG(!Locked, "watch lock taken twice");
    Locked = 1;
    return PASSIVE_LEVEL;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    HOST_CHECK(SpinLock == &Watch.SpinLock && Locked && NewIrql == PASSIVE_LEVEL);
    Locked = 0;
}

/* The caller's buffer faults on its first write: the query must have dropped its lock by then */
static BOOLEAN UserBufferFault(PVOID Address)
{
    ULONG Size = 99;

    HOST_CHECK((PUCHAR)Address >= Pages && (PUCHAR)Address < Pages + PageSize);
    Faults++;
    HOST_CHECK_MSG(!Locked, "the caller's buffer is written under the watch lock");
    HOST_CHECK(PspQueryWorkingSetWatch(&Process, NULL, 2 * sizeof(PROCESS_WS_WATCH_INFORMATION), &Size, TRUE) == STATUS_NO_MORE_ENTRIES);
    HOST_CHECK(Size == 0);
    PsWatchWorkingSet(&Process, (PVOID)3, (PVOID)4, FALSE);
    if (FailCopy)
        return FALSE;
    return mprotect(Pages, PageSize, PROT_READ | PROT_WRITE) == 0;
}

static PVOID ArmBuffer(BOOLEAN Fail)
{
    HOST_CHECK(mprotect(Pages, PageSize, PROT_NONE) == 0);
    FailCopy = Fail;
    return Pages;
}

int main(void)
{
    PPROCESS_WS_WATCH_INFORMATION Records;
    ULONG Size;
    NTSTATUS Status;

    PageSize = (SIZE_T)sysconf(_SC_PAGESIZE);
    Pages = mmap(NULL, PageSize, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Pages != MAP_FAILED);
    HostFaultHook = UserBufferFault;
    Process.WorkingSetWatch = (PVOID)&Watch;

    PsWatchWorkingSet(&Process, (PVOID)1, (PVOID)2, TRUE);
    HOST_CHECK(Watch.Count == 1 && !Watch.Lost);
    HOST_CHECK(PspQueryWorkingSetWatch(&Process, NULL, 0, &Size, FALSE) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Size == 2 * sizeof(PROCESS_WS_WATCH_INFORMATION));
    HOST_CHECK(Faults == 0);

    Status = PspQueryWorkingSetWatch(&Process, ArmBuffer(TRUE), Size, &Size, FALSE);
    HOST_CHECK_MSG(Status == STATUS_ACCESS_VIOLATION, "a failed copy returned %#x", (ULONG)Status);
    HOST_CHECK(Faults == 1);
    HOST_CHECK_MSG(Watch.Count == 1 && !Watch.Lost, "a failed copy left %u records, %u lost", Watch.Count, Watch.Lost);
    HOST_CHECK(!Watch.QueryInProgress && !Locked);

    Status = PspQueryWorkingSetWatch(&Process, ArmBuffer(FALSE), Size, &Size, FALSE);
    HOST_CHECK(Status == STATUS_SUCCESS && Faults == 2);
    Records = (PPROCESS_WS_WATCH_INFORMATION)Pages;
    HOST_CHECK(Records[0].FaultingPc == (PVOID)1 && Records[0].FaultingVa == (PVOID)3);
    HOST_CHECK(Records[1].FaultingPc == NULL && Records[1].FaultingVa == NULL);
    HOST_CHECK(!Watch.Count && !Watch.Lost && !Watch.QueryInProgress);

    PsWatchWorkingSet(&Process, (PVOID)3, (PVOID)4, FALSE);
    HOST_CHECK(Watch.Count == 1 && Watch.Records[0].FaultingVa == (PVOID)4);
    HostFaultHook = NULL;
    return HOST_CHECK_DONE();
}
