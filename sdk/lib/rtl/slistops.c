/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Push, pop and flush of lists whose header has 8 bytes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

PSLIST_ENTRY
FASTCALL
RtlInterlockedPushListSList(
    _Inout_ PSLIST_HEADER SListHead,
    _Inout_ __drv_aliasesMem PSLIST_ENTRY List,
    _Inout_ PSLIST_ENTRY ListEnd,
    _In_ ULONG Count);

static
BOOLEAN
RtlpReplaceSList(
    _Inout_ PSLIST_HEADER SListHead,
    _In_ const SLIST_HEADER *New,
    _Inout_ PSLIST_HEADER Old)
{
    ULONGLONG Expected = Old->Alignment;

    Old->Alignment = (ULONGLONG)InterlockedCompareExchange64((LONG64 volatile *)&SListHead->Alignment,
                                                             (LONG64)New->Alignment,
                                                             (LONG64)Expected);
    return Old->Alignment == Expected;
}

PSLIST_ENTRY
NTAPI
RtlInterlockedPushEntrySList(
    _Inout_ PSLIST_HEADER SListHead,
    _Inout_ __drv_aliasesMem PSLIST_ENTRY SListEntry)
{
    return RtlInterlockedPushListSList(SListHead, SListEntry, SListEntry, 1);
}

PSLIST_ENTRY
NTAPI
RtlInterlockedPopEntrySList(
    _Inout_ PSLIST_HEADER SListHead)
{
    SLIST_HEADER Old = *SListHead, New;

    do
    {
        if (!Old.Next.Next)
            return NULL;
        New.Next.Next = Old.Next.Next->Next;
        New.Depth = Old.Depth - 1;
        New.Sequence = Old.Sequence;
    } while (!RtlpReplaceSList(SListHead, &New, &Old));
    return Old.Next.Next;
}

PSLIST_ENTRY
NTAPI
RtlInterlockedFlushSList(
    _Inout_ PSLIST_HEADER SListHead)
{
    SLIST_HEADER Old = *SListHead, New;

    New.Next.Next = NULL;
    New.Depth = 0;
    do
    {
        if (!Old.Next.Next)
            return NULL;
        New.Sequence = Old.Sequence;
    } while (!RtlpReplaceSList(SListHead, &New, &Old));
    return Old.Next.Next;
}
