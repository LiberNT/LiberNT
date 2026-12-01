/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Bound-range exception callback registration
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define KI_BOUND_TAG 'dnBK'

typedef struct _KI_BOUND_CALLBACK
{
    LIST_ENTRY Links;
    PBOUND_CALLBACK Routine;
} KI_BOUND_CALLBACK, *PKI_BOUND_CALLBACK;

static LIST_ENTRY KiBoundCallbacks = { &KiBoundCallbacks, &KiBoundCallbacks };
static KSPIN_LOCK KiBoundCallbackLock;

PVOID
NTAPI
KeRegisterBoundCallback(
    _In_ PBOUND_CALLBACK CallbackRoutine)
{
    PKI_BOUND_CALLBACK Entry;
    KIRQL OldIrql;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    if (CallbackRoutine == NULL)
        return NULL;
    Entry = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Entry), KI_BOUND_TAG);
    if (Entry == NULL)
        return NULL;
    Entry->Routine = CallbackRoutine;

    KeAcquireSpinLock(&KiBoundCallbackLock, &OldIrql);
    InsertTailList(&KiBoundCallbacks, &Entry->Links);
    KeReleaseSpinLock(&KiBoundCallbackLock, OldIrql);
    /* TODO: the bound-range trap of 32-bit code does not call the registered routines yet */
    return Entry;
}

NTSTATUS
NTAPI
KeDeregisterBoundCallback(
    _In_ PVOID Handle)
{
    PLIST_ENTRY Link;
    KIRQL OldIrql;
    BOOLEAN Found = FALSE;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    KeAcquireSpinLock(&KiBoundCallbackLock, &OldIrql);
    for (Link = KiBoundCallbacks.Flink; Link != &KiBoundCallbacks; Link = Link->Flink)
    {
        if (Link == &((PKI_BOUND_CALLBACK)Handle)->Links)
        {
            RemoveEntryList(Link);
            Found = TRUE;
            break;
        }
    }
    KeReleaseSpinLock(&KiBoundCallbackLock, OldIrql);

    if (!Found)
        return STATUS_INVALID_PARAMETER;
    ExFreePoolWithTag(Handle, KI_BOUND_TAG);
    return STATUS_SUCCESS;
}
