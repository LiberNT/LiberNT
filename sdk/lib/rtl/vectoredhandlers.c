/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vectored exception and continue handlers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define PEB_USING_EXCEPTION_HANDLERS (1 << 2)
#define PEB_USING_CONTINUE_HANDLERS (1 << 3)

typedef struct _VECTORED_ENTRY
{
    LIST_ENTRY Links;
    ULONG References;
    BOOLEAN Removed;
    PVOID EncodedHandler;
} VECTORED_ENTRY, *PVECTORED_ENTRY;

typedef struct _VECTORED_LIST
{
    LIST_ENTRY Entries;
    ULONG Installed;
    LONG PebFlag;
} VECTORED_LIST, *PVECTORED_LIST;

static RTL_SRWLOCK RtlpVectoredLock = RTL_SRWLOCK_INIT;
static VECTORED_LIST RtlpExceptionHandlers =
    { { &RtlpExceptionHandlers.Entries, &RtlpExceptionHandlers.Entries }, 0, PEB_USING_EXCEPTION_HANDLERS };
static VECTORED_LIST RtlpContinueHandlers =
    { { &RtlpContinueHandlers.Entries, &RtlpContinueHandlers.Entries }, 0, PEB_USING_CONTINUE_HANDLERS };

/* An entry stays linked while a dispatcher is in its handler, so that the walk can go on from it */
static
BOOLEAN
RtlpReleaseVectoredEntryLocked(
    _Inout_ PVECTORED_ENTRY Entry)
{
    ASSERT(Entry->References != 0);
    if (--Entry->References != 0)
        return FALSE;

    ASSERT(Entry->Removed);
    RemoveEntryList(&Entry->Links);
    return TRUE;
}

static
PVOID
RtlpAddVectoredEntry(
    _Inout_ PVECTORED_LIST List,
    _In_ ULONG First,
    _In_ PVOID Handler)
{
    PVECTORED_ENTRY Entry;

    Entry = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Entry));
    if (Entry == NULL)
        return NULL;

    Entry->References = 1;
    Entry->Removed = FALSE;
    Entry->EncodedHandler = RtlEncodePointer(Handler);

    RtlAcquireSRWLockExclusive(&RtlpVectoredLock);
    if (First != 0)
        InsertHeadList(&List->Entries, &Entry->Links);
    else
        InsertTailList(&List->Entries, &Entry->Links);
    if (List->Installed++ == 0)
        InterlockedOr((PLONG)&NtCurrentPeb()->CrossProcessFlags, List->PebFlag);
    RtlReleaseSRWLockExclusive(&RtlpVectoredLock);
    return Entry;
}

static
ULONG
RtlpRemoveVectoredEntry(
    _Inout_ PVECTORED_LIST List,
    _In_ PVOID Handle)
{
    PVECTORED_ENTRY Entry = NULL;
    BOOLEAN Found = FALSE, Unlinked = FALSE;
    PLIST_ENTRY Link;

    RtlAcquireSRWLockExclusive(&RtlpVectoredLock);
    for (Link = List->Entries.Flink; Link != &List->Entries; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, VECTORED_ENTRY, Links);
        if (Entry == Handle && !Entry->Removed)
        {
            Found = TRUE;
            break;
        }
    }
    if (Found)
    {
        Entry->Removed = TRUE;
        ASSERT(List->Installed != 0);
        if (--List->Installed == 0)
            InterlockedAnd((PLONG)&NtCurrentPeb()->CrossProcessFlags, ~List->PebFlag);
        Unlinked = RtlpReleaseVectoredEntryLocked(Entry);
    }
    RtlReleaseSRWLockExclusive(&RtlpVectoredLock);

    if (Unlinked)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Entry);
    return Found;
}

static
BOOLEAN
RtlpCallVectoredEntries(
    _Inout_ PVECTORED_LIST List,
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT Context)
{
    EXCEPTION_POINTERS Pointers = { ExceptionRecord, Context };
    PVECTORED_EXCEPTION_HANDLER Handler;
    PVECTORED_ENTRY Entry;
    BOOLEAN Continue = FALSE;
    LIST_ENTRY Unlinked;
    PLIST_ENTRY Link;

    if (!(ReadNoFence((PLONG)&NtCurrentPeb()->CrossProcessFlags) & List->PebFlag))
        return FALSE;

    InitializeListHead(&Unlinked);
    RtlAcquireSRWLockExclusive(&RtlpVectoredLock);
    Link = List->Entries.Flink;
    while (!Continue && Link != &List->Entries)
    {
        Entry = CONTAINING_RECORD(Link, VECTORED_ENTRY, Links);
        if (Entry->Removed)
        {
            Link = Link->Flink;
            continue;
        }
        Entry->References++;
        RtlReleaseSRWLockExclusive(&RtlpVectoredLock);

        Handler = RtlDecodePointer(Entry->EncodedHandler);
        Continue = Handler(&Pointers) == EXCEPTION_CONTINUE_EXECUTION;

        RtlAcquireSRWLockExclusive(&RtlpVectoredLock);
        Link = Link->Flink;
        if (RtlpReleaseVectoredEntryLocked(Entry))
            InsertTailList(&Unlinked, &Entry->Links);
    }
    RtlReleaseSRWLockExclusive(&RtlpVectoredLock);

    while (!IsListEmpty(&Unlinked))
    {
        Entry = CONTAINING_RECORD(RemoveHeadList(&Unlinked), VECTORED_ENTRY, Links);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Entry);
    }
    return Continue;
}

PVOID
NTAPI
RtlAddVectoredExceptionHandler(
    _In_ ULONG FirstHandler,
    _In_ PVECTORED_EXCEPTION_HANDLER VectoredHandler)
{
    return RtlpAddVectoredEntry(&RtlpExceptionHandlers, FirstHandler, VectoredHandler);
}

PVOID
NTAPI
RtlAddVectoredContinueHandler(
    _In_ ULONG FirstHandler,
    _In_ PVECTORED_EXCEPTION_HANDLER VectoredHandler)
{
    return RtlpAddVectoredEntry(&RtlpContinueHandlers, FirstHandler, VectoredHandler);
}

ULONG
NTAPI
RtlRemoveVectoredExceptionHandler(
    _In_ PVOID VectoredHandlerHandle)
{
    return RtlpRemoveVectoredEntry(&RtlpExceptionHandlers, VectoredHandlerHandle);
}

ULONG
NTAPI
RtlRemoveVectoredContinueHandler(
    _In_ PVOID VectoredHandlerHandle)
{
    return RtlpRemoveVectoredEntry(&RtlpContinueHandlers, VectoredHandlerHandle);
}

BOOLEAN
NTAPI
RtlCallVectoredExceptionHandlers(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT Context)
{
    return RtlpCallVectoredEntries(&RtlpExceptionHandlers, ExceptionRecord, Context);
}

VOID
NTAPI
RtlCallVectoredContinueHandlers(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT Context)
{
    RtlpCallVectoredEntries(&RtlpContinueHandlers, ExceptionRecord, Context);
}
