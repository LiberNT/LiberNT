/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interlocked lists whose header has 8 bytes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

C_ASSERT(sizeof(SLIST_HEADER) == sizeof(ULONGLONG));

VOID
NTAPI
RtlInitializeSListHead(
    _Out_ PSLIST_HEADER SListHead)
{
    SListHead->Alignment = 0;
}

PSLIST_ENTRY
NTAPI
RtlFirstEntrySList(
    _In_ const SLIST_HEADER *SListHead)
{
    return *(PSLIST_ENTRY const volatile *)&SListHead->Next.Next;
}

WORD
NTAPI
RtlQueryDepthSList(
    _In_ PSLIST_HEADER SListHead)
{
    return ReadUShortNoFence(&SListHead->Depth);
}

PSLIST_ENTRY
FASTCALL
RtlInterlockedPushListSList(
    _Inout_ PSLIST_HEADER SListHead,
    _Inout_ __drv_aliasesMem PSLIST_ENTRY List,
    _Inout_ PSLIST_ENTRY ListEnd,
    _In_ ULONG Count)
{
    SLIST_HEADER Old, New;
    ULONGLONG Seen = SListHead->Alignment;

    do
    {
        Old.Alignment = Seen;
        ListEnd->Next = Old.Next.Next;
        New.Next.Next = List;
        New.Depth = (WORD)(Old.Depth + Count);
        New.Sequence = Old.Sequence + 1;
        Seen = (ULONGLONG)InterlockedCompareExchange64((LONG64 volatile *)&SListHead->Alignment,
                                                       (LONG64)New.Alignment,
                                                       (LONG64)Old.Alignment);
    } while (Seen != Old.Alignment);
    return Old.Next.Next;
}

PSLIST_ENTRY
NTAPI
RtlInterlockedPushListSListEx(
    _Inout_ PSLIST_HEADER SListHead,
    _Inout_ PSLIST_ENTRY List,
    _Inout_ PSLIST_ENTRY ListEnd,
    _In_ DWORD Count)
{
    return RtlInterlockedPushListSList(SListHead, List, ListEnd, Count);
}
