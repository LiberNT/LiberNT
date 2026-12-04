/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     ExTryQueueWorkItem behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef BOOLEAN (NTAPI *PTRY_QUEUE)(PWORK_QUEUE_ITEM, WORK_QUEUE_TYPE);

typedef struct _TRY_QUEUE_CONTEXT
{
    WORK_QUEUE_ITEM Item;
    KEVENT Done;
    volatile LONG Runs;
} TRY_QUEUE_CONTEXT, *PTRY_QUEUE_CONTEXT;

static
VOID
NTAPI
TryQueueWorker(
    _In_ PVOID Parameter)
{
    PTRY_QUEUE_CONTEXT Context = Parameter;

    InterlockedIncrement(&Context->Runs);
    KeSetEvent(&Context->Done, IO_NO_INCREMENT, FALSE);
}

START_TEST(ExTryQueueWorkItem)
{
    UNICODE_STRING Name;
    PTRY_QUEUE TryQueue;
    TRY_QUEUE_CONTEXT Context;
    LARGE_INTEGER Timeout;
    WORK_QUEUE_TYPE Type;

    RtlInitUnicodeString(&Name, L"ExTryQueueWorkItem");
    TryQueue = MmGetSystemRoutineAddress(&Name);
    if (!TryQueue)
    {
        skip(FALSE, "ExTryQueueWorkItem missing\n");
        return;
    }

    for (Type = CriticalWorkQueue; Type <= HyperCriticalWorkQueue; Type++)
    {
        RtlZeroMemory(&Context, sizeof(Context));
        KeInitializeEvent(&Context.Done, NotificationEvent, FALSE);
        ExInitializeWorkItem(&Context.Item, TryQueueWorker, &Context);
        ok_eq_bool(TryQueue(&Context.Item, Type), TRUE);
        Timeout.QuadPart = -10LL * 10000000;
        ok_eq_hex(KeWaitForSingleObject(&Context.Done, Executive, KernelMode, FALSE, &Timeout), STATUS_SUCCESS);
        ok_eq_long(Context.Runs, 1L);
    }
}
