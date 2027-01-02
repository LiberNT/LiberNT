/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The x86 sequenced lists and 64-bit statistics, except for the pop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#undef ExInterlockedPushEntrySList
#undef ExInterlockedAddLargeStatistic

/*
 * The header is one 64-bit value: the first entry, the depth and a sequence
 * number. A torn read does no harm, because the exchange then fails and hands
 * back the whole value.
 */
static
BOOLEAN
ExpReplaceListHeader(
    _Inout_ PSLIST_HEADER ListHead,
    _Inout_ PSLIST_HEADER Seen,
    _In_ SLIST_HEADER Wanted)
{
    const LONGLONG Before = (LONGLONG)Seen->Alignment;

    Seen->Alignment = (ULONGLONG)InterlockedCompareExchange64((volatile LONGLONG *)&ListHead->Alignment,
                                                              (LONGLONG)Wanted.Alignment,
                                                              Before);
    return (LONGLONG)Seen->Alignment == Before;
}

PSLIST_ENTRY
FASTCALL
InterlockedPushEntrySList(
    _Inout_ PSLIST_HEADER ListHead,
    _Inout_ PSLIST_ENTRY ListEntry)
{
    SLIST_HEADER Seen, Wanted;

    Seen.Alignment = *(volatile ULONGLONG *)&ListHead->Alignment;
    do
    {
        ListEntry->Next = Seen.Next.Next;

        Wanted.Next.Next = ListEntry;
        Wanted.Depth = Seen.Depth + 1;
        Wanted.Sequence = Seen.Sequence + 1;
    }
    while (!ExpReplaceListHeader(ListHead, &Seen, Wanted));

    return Seen.Next.Next;
}

/* The list needs no lock. Old drivers still pass one. */
PSLIST_ENTRY
FASTCALL
ExInterlockedPushEntrySList(
    _Inout_ PSLIST_HEADER ListHead,
    _Inout_ PSLIST_ENTRY ListEntry,
    _Inout_opt_ PKSPIN_LOCK Lock)
{
    UNREFERENCED_PARAMETER(Lock);

    return InterlockedPushEntrySList(ListHead, ListEntry);
}

PSLIST_ENTRY
FASTCALL
ExInterlockedFlushSList(
    _Inout_ PSLIST_HEADER ListHead)
{
    SLIST_HEADER Seen, Wanted;

    Seen.Alignment = *(volatile ULONGLONG *)&ListHead->Alignment;
    do
    {
        if (Seen.Next.Next == NULL)
            break;

        /* The sequence number stays, so a pop that is under way notices */
        Wanted.Alignment = 0;
        Wanted.Sequence = Seen.Sequence;
    }
    while (!ExpReplaceListHeader(ListHead, &Seen, Wanted));

    return Seen.Next.Next;
}

/* The two halves are added one after the other, so a reader can miss a carry for a moment. */
VOID
FASTCALL
ExInterlockedAddLargeStatistic(
    _Inout_ PLARGE_INTEGER Addend,
    _In_ ULONG Increment)
{
    const ULONG Before = (ULONG)InterlockedExchangeAdd((volatile LONG *)&Addend->u.LowPart, (LONG)Increment);

    if (Before > MAXULONG - Increment)
        InterlockedIncrement(&Addend->u.HighPart);
}
