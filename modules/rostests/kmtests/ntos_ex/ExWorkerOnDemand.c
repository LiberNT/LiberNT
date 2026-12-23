/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A delayed work item queued while every delayed worker waits gets a worker of its own
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define CHAIN_LENGTH 32

typedef struct _CHAIN_LINK
{
    WORK_QUEUE_ITEM Item;
    KEVENT Started;
    ULONG Index;
} CHAIN_LINK, *PCHAIN_LINK;

static PCHAIN_LINK ChainLinks;
static volatile LONG ChainOutstanding;
static KEVENT ChainDone;

/* Each link queues the next one and waits until the last one runs, so the chain holds CHAIN_LENGTH workers at once */
static
VOID
NTAPI
ChainWorker(
    _In_ PVOID Context)
{
    PCHAIN_LINK Link = Context;
    PCHAIN_LINK Next;

    KeSetEvent(&Link->Started, IO_NO_INCREMENT, FALSE);

    if (Link->Index + 1 < CHAIN_LENGTH)
    {
        Next = &ChainLinks[Link->Index + 1];
        ExQueueWorkItem(&Next->Item, DelayedWorkQueue);
        KeWaitForSingleObject(&ChainLinks[CHAIN_LENGTH - 1].Started, Executive, KernelMode, FALSE, NULL);
    }

    if (InterlockedDecrement(&ChainOutstanding) == 0)
        KeSetEvent(&ChainDone, IO_NO_INCREMENT, FALSE);
}

START_TEST(ExWorkerOnDemand)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;
    ULONG Index;

    ChainLinks = ExAllocatePoolZero(NonPagedPool, CHAIN_LENGTH * sizeof(CHAIN_LINK), 'dOWE');
    if (ChainLinks == NULL)
    {
        skip(FALSE, "Cannot allocate the work item chain\n");
        return;
    }

    for (Index = 0; Index < CHAIN_LENGTH; Index++)
    {
        ChainLinks[Index].Index = Index;
        KeInitializeEvent(&ChainLinks[Index].Started, NotificationEvent, FALSE);
        ExInitializeWorkItem(&ChainLinks[Index].Item, ChainWorker, &ChainLinks[Index]);
    }
    ChainOutstanding = CHAIN_LENGTH;
    KeInitializeEvent(&ChainDone, NotificationEvent, FALSE);

    ExQueueWorkItem(&ChainLinks[0].Item, DelayedWorkQueue);

    /* The bound only keeps a failing system from hanging here; the chain needs no time of its own */
    Timeout.QuadPart = -5LL * 1000 * 1000 * 10;
    Status = KeWaitForSingleObject(&ChainLinks[CHAIN_LENGTH - 1].Started, Executive, KernelMode, FALSE, &Timeout);
    ok(Status == STATUS_SUCCESS, "The last of %u nested delayed work items did not start: 0x%08lx\n",
       CHAIN_LENGTH, Status);

    if (Status != STATUS_SUCCESS)
    {
        for (Index = 0; Index < CHAIN_LENGTH; Index++)
        {
            if (KeReadStateEvent(&ChainLinks[Index].Started) == 0)
                trace("Link %lu never started\n", Index);
            KeSetEvent(&ChainLinks[Index].Started, IO_NO_INCREMENT, FALSE);
        }
    }

    KeWaitForSingleObject(&ChainDone, Executive, KernelMode, FALSE, NULL);
    ok_eq_long(ChainOutstanding, 0);
    ExFreePoolWithTag(ChainLinks, 'dOWE');
    ChainLinks = NULL;
}
