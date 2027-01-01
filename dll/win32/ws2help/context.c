/*
 * PROJECT:     LiberNT Windows Sockets Helper
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The table that finds the context of a socket by its handle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ws2help.h>

typedef struct _CONTEXT_BUCKET
{
    PWAH_HASH_TABLE Contexts;
    /* Shared to look a context up, exclusive to change what a lookup can see */
    SRWLOCK LookupLock;
    /* Owned to change the bucket and to enumerate it, a callback may change the bucket it is called for */
    CRITICAL_SECTION ChangeLock;
} CONTEXT_BUCKET, *PCONTEXT_BUCKET;

typedef struct _CONTEXT_TABLE
{
    DWORD Mask;
    CONTEXT_BUCKET Buckets[ANYSIZE_ARRAY];
} CONTEXT_TABLE, *PCONTEXT_TABLE;

HANDLE ghWriterEvent;
DWORD gdwSpinCount;
DWORD gHandleToIndexMask;

static const DWORD BucketSizes[] =
{
    31, 61, 127, 257, 521, 1031, 2053, 4099, 8191, 16381, 32749, 65537, 131071, 261983
};

static PCONTEXT_BUCKET
BucketOf(PWAH_HANDLE_TABLE Table, HANDLE Handle)
{
    PCONTEXT_TABLE Contexts = (PCONTEXT_TABLE)Table;

    return &Contexts->Buckets[((ULONG_PTR)Handle >> 2) & Contexts->Mask];
}

static PWAH_HANDLE *
SlotOf(PWAH_HASH_TABLE Contexts, HANDLE Handle)
{
    return &Contexts->Handles[(ULONG_PTR)Handle % Contexts->Size];
}

static DWORD
NextSize(DWORD Size)
{
    DWORD Index;

    for (Index = 0; Index < ARRAYSIZE(BucketSizes); Index++)
    {
        if (BucketSizes[Index] > Size)
            return BucketSizes[Index];
    }

    return Size * 2;
}

/* On return no lookup uses the context that was in the slot */
static VOID
SetSlot(PCONTEXT_BUCKET Bucket, PWAH_HANDLE *Slot, PWAH_HANDLE Context)
{
    AcquireSRWLockExclusive(&Bucket->LookupLock);
    *Slot = Context;
    ReleaseSRWLockExclusive(&Bucket->LookupLock);
}

static BOOL
CopyContexts(PWAH_HASH_TABLE To, PWAH_HASH_TABLE From)
{
    PWAH_HANDLE *Slot;
    DWORD Index;

    for (Index = 0; Index < From->Size; Index++)
    {
        if (!From->Handles[Index])
            continue;

        Slot = SlotOf(To, From->Handles[Index]->Handle);
        if (*Slot)
            return FALSE;

        *Slot = From->Handles[Index];
    }

    return TRUE;
}

/* Gives every context of the bucket and the new one a slot of its own */
static BOOL
GrowBucket(PCONTEXT_BUCKET Bucket, PWAH_HANDLE Context)
{
    PWAH_HASH_TABLE Old = Bucket->Contexts, New = NULL;
    DWORD Size = Old ? Old->Size : 0;

    do
    {
        if (New)
            HeapFree(GlobalHeap, 0, New);

        Size = NextSize(Size);
        New = HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, FIELD_OFFSET(WSH_HASH_TABLE, Handles[Size]));
        if (!New)
            return FALSE;

        New->Size = Size;
        *SlotOf(New, Context->Handle) = Context;
    } while (Old && !CopyContexts(New, Old));

    AcquireSRWLockExclusive(&Bucket->LookupLock);
    Bucket->Contexts = New;
    ReleaseSRWLockExclusive(&Bucket->LookupLock);

    if (Old)
        HeapFree(GlobalHeap, 0, Old);

    return TRUE;
}

static VOID
DeleteTable(PCONTEXT_TABLE OldTable, DWORD Buckets)
{
    while (Buckets--)
    {
        if (OldTable->Buckets[Buckets].Contexts)
            HeapFree(GlobalHeap, 0, OldTable->Buckets[Buckets].Contexts);

        DeleteCriticalSection(&OldTable->Buckets[Buckets].ChangeLock);
    }

    HeapFree(GlobalHeap, 0, OldTable);
}

DWORD
WINAPI
WahCreateHandleContextTable(OUT PWAH_HANDLE_TABLE *Table)
{
    PCONTEXT_TABLE New;
    DWORD ErrorCode, Index;

    ErrorCode = WS2HELP_PROLOG();
    if (ErrorCode != ERROR_SUCCESS)
        return ErrorCode;

    New = HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, FIELD_OFFSET(CONTEXT_TABLE, Buckets[gHandleToIndexMask + 1]));
    if (!New)
        return WSA_NOT_ENOUGH_MEMORY;

    New->Mask = gHandleToIndexMask;

    for (Index = 0; Index <= New->Mask; Index++)
    {
        InitializeSRWLock(&New->Buckets[Index].LookupLock);
        if (!InitializeCriticalSectionAndSpinCount(&New->Buckets[Index].ChangeLock, gdwSpinCount))
        {
            DeleteTable(New, Index);
            return WSA_NOT_ENOUGH_MEMORY;
        }
    }

    *Table = (PWAH_HANDLE_TABLE)New;
    return ERROR_SUCCESS;
}

DWORD
WINAPI
WahDestroyHandleContextTable(IN PWAH_HANDLE_TABLE Table)
{
    PCONTEXT_TABLE Contexts = (PCONTEXT_TABLE)Table;

    if (!Contexts)
        return ERROR_INVALID_PARAMETER;

    DeleteTable(Contexts, Contexts->Mask + 1);
    return ERROR_SUCCESS;
}

/* Returns what the last callback returned */
BOOL
WINAPI
WahEnumerateHandleContexts(IN PWAH_HANDLE_TABLE Table, IN PWAH_HANDLE_ENUMERATE_PROC Callback, IN PVOID Context)
{
    PCONTEXT_TABLE Contexts = (PCONTEXT_TABLE)Table;
    PCONTEXT_BUCKET Bucket;
    PWAH_HANDLE Found;
    DWORD Index, Slot;
    BOOL Continue = TRUE;

    for (Index = 0; Continue && Index <= Contexts->Mask; Index++)
    {
        Bucket = &Contexts->Buckets[Index];

        EnterCriticalSection(&Bucket->ChangeLock);

        for (Slot = 0; Continue && Bucket->Contexts && Slot < Bucket->Contexts->Size; Slot++)
        {
            Found = Bucket->Contexts->Handles[Slot];
            if (Found)
                Continue = Callback(Context, Found);
        }

        LeaveCriticalSection(&Bucket->ChangeLock);
    }

    return Continue;
}

/* Returns the context itself, the one with the same handle that it replaces, or NULL when there is no memory */
PWAH_HANDLE
WINAPI
WahInsertHandleContext(IN PWAH_HANDLE_TABLE Table, IN PWAH_HANDLE Handle)
{
    PCONTEXT_BUCKET Bucket = BucketOf(Table, Handle->Handle);
    PWAH_HANDLE *Slot = NULL, Result = Handle;

    EnterCriticalSection(&Bucket->ChangeLock);

    if (Bucket->Contexts)
        Slot = SlotOf(Bucket->Contexts, Handle->Handle);

    if (Slot && (!*Slot || (*Slot)->Handle == Handle->Handle))
    {
        if (*Slot)
            Result = *Slot;

        SetSlot(Bucket, Slot, Handle);
    }
    else if (!GrowBucket(Bucket, Handle))
    {
        Result = NULL;
    }

    LeaveCriticalSection(&Bucket->ChangeLock);
    return Result;
}

PWAH_HANDLE
WINAPI
WahReferenceContextByHandle(IN PWAH_HANDLE_TABLE Table, IN HANDLE Handle)
{
    PCONTEXT_BUCKET Bucket = BucketOf(Table, Handle);
    PWAH_HANDLE Context = NULL;

    AcquireSRWLockShared(&Bucket->LookupLock);

    if (Bucket->Contexts)
        Context = *SlotOf(Bucket->Contexts, Handle);

    if (Context && Context->Handle == Handle)
        InterlockedIncrement(&Context->RefCount);
    else
        Context = NULL;

    ReleaseSRWLockShared(&Bucket->LookupLock);
    return Context;
}

/* On success no lookup uses the context any more, the caller may free it */
DWORD
WINAPI
WahRemoveHandleContext(IN PWAH_HANDLE_TABLE Table, IN PWAH_HANDLE Handle)
{
    PCONTEXT_BUCKET Bucket = BucketOf(Table, Handle->Handle);
    PWAH_HANDLE *Slot = NULL;
    DWORD ErrorCode = ERROR_INVALID_PARAMETER;

    EnterCriticalSection(&Bucket->ChangeLock);

    if (Bucket->Contexts)
        Slot = SlotOf(Bucket->Contexts, Handle->Handle);

    if (Slot && *Slot == Handle)
    {
        SetSlot(Bucket, Slot, NULL);
        ErrorCode = ERROR_SUCCESS;
    }

    LeaveCriticalSection(&Bucket->ChangeLock);
    return ErrorCode;
}
