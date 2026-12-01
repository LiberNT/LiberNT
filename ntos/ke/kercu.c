/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Read-copy-update synchronization, sleepable RCU and bound exception callbacks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define KI_RCU_PROCESSOR_SLOTS (MAXIMUM_PROC_PER_GROUP * 32)
#define KI_SRCU_TAG_DEFAULT    'ucrS'

typedef struct _KI_RCU_PROCESSOR
{
    ULONG Depth;
    KIRQL OldIrql;
} KI_RCU_PROCESSOR;

static KI_RCU_PROCESSOR KiRcuProcessors[KI_RCU_PROCESSOR_SLOTS];

typedef struct _KE_SRCU
{
    ULONG Tag;
    volatile LONG Index;
    volatile LONG Readers[2];
    KEVENT ReadersDone;
    FAST_MUTEX SynchronizeLock;
} KE_SRCU;

VOID
FASTCALL
KeRcuReadLock(VOID)
{
    KIRQL OldIrql = KeRaiseIrqlToDpcLevel();
    ULONG Index = KeGetCurrentProcessorNumberEx(NULL);
    KI_RCU_PROCESSOR *State;

    ASSERT(Index < KI_RCU_PROCESSOR_SLOTS);
    State = &KiRcuProcessors[Index];
    if (State->Depth++ == 0)
        State->OldIrql = OldIrql;
    else
        ASSERT(OldIrql == DISPATCH_LEVEL);
}

VOID
FASTCALL
KeRcuReadUnlock(VOID)
{
    ULONG Index = KeGetCurrentProcessorNumberEx(NULL);
    KI_RCU_PROCESSOR *State;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Index < KI_RCU_PROCESSOR_SLOTS);
    State = &KiRcuProcessors[Index];
    ASSERT(State->Depth > 0);
    if (--State->Depth != 0)
        return;
    OldIrql = State->OldIrql;
    KeLowerIrql(OldIrql);
}

static
VOID
NTAPI
KiRcuQuiesceDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);

    ASSERT(KiRcuProcessors[KeGetCurrentProcessorNumberEx(NULL)].Depth == 0);
    KeSignalCallDpcSynchronize(SystemArgument2);
    KeSignalCallDpcDone(SystemArgument1);
}

VOID
NTAPI
KeRcuSynchronize(VOID)
{
    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);
    KeGenericCallDpc(KiRcuQuiesceDpc, NULL);
}

PKE_SRCU
NTAPI
KeSrcuAllocate(
    _In_ ULONG Tag)
{
    PKE_SRCU Rcu;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    if (Tag == 0)
        Tag = KI_SRCU_TAG_DEFAULT;
    Rcu = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Rcu), Tag);
    if (Rcu == NULL)
        return NULL;

    Rcu->Tag = Tag;
    Rcu->Index = 0;
    Rcu->Readers[0] = 0;
    Rcu->Readers[1] = 0;
    KeInitializeEvent(&Rcu->ReadersDone, SynchronizationEvent, FALSE);
    ExInitializeFastMutex(&Rcu->SynchronizeLock);
    return Rcu;
}

VOID
NTAPI
KeSrcuFree(
    _In_ PKE_SRCU Rcu)
{
    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    if (Rcu == NULL)
        return;
    ASSERT(Rcu->Readers[0] == 0 && Rcu->Readers[1] == 0);
    ExFreePoolWithTag(Rcu, Rcu->Tag);
}

VOID
FASTCALL
KeSrcuReadLock(
    _In_ PKE_SRCU Rcu,
    _Out_ PKE_SRCU_LOCK Lock)
{
    LONG Index;

    ASSERT(Rcu != NULL && Lock != NULL);

    for (;;)
    {
        Index = Rcu->Index;
        InterlockedIncrement(&Rcu->Readers[Index & 1]);
        if (InterlockedCompareExchange(&Rcu->Index, Index, Index) == Index)
            break;
        if (InterlockedDecrement(&Rcu->Readers[Index & 1]) == 0)
            KeSetEvent(&Rcu->ReadersDone, IO_NO_INCREMENT, FALSE);
    }

    Lock->Placeholder[0] = (ULONG_PTR)(Index & 1);
    Lock->Placeholder[1] = (ULONG_PTR)Rcu;
}

VOID
FASTCALL
KeSrcuReadUnlock(
    _In_ PKE_SRCU Rcu,
    _In_ PKE_SRCU_LOCK Lock)
{
    LONG Remaining;

    ASSERT(Rcu != NULL && Lock != NULL);
    ASSERT(Lock->Placeholder[1] == (ULONG_PTR)Rcu);
    ASSERT(Lock->Placeholder[0] <= 1);

    Remaining = InterlockedDecrement(&Rcu->Readers[Lock->Placeholder[0]]);
    ASSERT(Remaining >= 0);
    if (Remaining == 0)
        KeSetEvent(&Rcu->ReadersDone, IO_NO_INCREMENT, FALSE);
    Lock->Placeholder[1] = 0;
}

VOID
NTAPI
KeSrcuSynchronize(
    _In_ PKE_SRCU Rcu)
{
    LONG Old;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);
    ASSERT(Rcu != NULL);

    ExAcquireFastMutex(&Rcu->SynchronizeLock);
    Old = InterlockedIncrement(&Rcu->Index) - 1;
    while (InterlockedCompareExchange(&Rcu->Readers[Old & 1], 0, 0) != 0)
        KeWaitForSingleObject(&Rcu->ReadersDone, Executive, KernelMode, FALSE, NULL);
    ExReleaseFastMutex(&Rcu->SynchronizeLock);
}
