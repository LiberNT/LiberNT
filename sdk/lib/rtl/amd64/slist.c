/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AMD64 interlocked list headers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define AMD64_SLIST_POINTER (~(ULONGLONG)15)

C_ASSERT(sizeof(SLIST_HEADER) == 16);
C_ASSERT(FIELD_OFFSET(SLIST_HEADER, Alignment) == 0);
C_ASSERT(FIELD_OFFSET(SLIST_HEADER, Region) == 8);

BOOLEAN RtlpUse16ByteSLists = TRUE;

VOID
NTAPI
RtlInitializeSListHead(
    _Out_ PSLIST_HEADER SListHead)
{
    if ((ULONG_PTR)SListHead & (__alignof(SLIST_HEADER) - 1))
        RtlRaiseStatus(STATUS_DATATYPE_MISALIGNMENT);

    SListHead->Alignment = 0;
    SListHead->Region = 0;
    SListHead->Header16.HeaderType = 1;
}

PSLIST_ENTRY
NTAPI
RtlFirstEntrySList(
    _In_ const SLIST_HEADER *SListHead)
{
    return (PSLIST_ENTRY)(ULONG_PTR)(ReadULong64Acquire(&SListHead->Region) & AMD64_SLIST_POINTER);
}

WORD
NTAPI
RtlQueryDepthSList(
    _In_ PSLIST_HEADER SListHead)
{
    return (WORD)ReadULong64NoFence(&SListHead->Alignment);
}

PSLIST_ENTRY
FASTCALL
RtlInterlockedPushListSList(
    _Inout_ PSLIST_HEADER SListHead,
    _Inout_ __drv_aliasesMem PSLIST_ENTRY List,
    _Inout_ PSLIST_ENTRY ListEnd,
    _In_ ULONG Count)
{
    SLIST_HEADER Old = *SListHead, New;

    ASSERT(((ULONG_PTR)List & 15) == 0);
    do
    {
        ListEnd->Next = (PSLIST_ENTRY)(ULONG_PTR)(Old.Region & AMD64_SLIST_POINTER);
        New = Old;
        New.Header16.Depth = Old.Header16.Depth + Count;
        New.Header16.Sequence = Old.Header16.Sequence + 1;
        New.Header16.NextEntry = (ULONG_PTR)List >> 4;
    } while (!_InterlockedCompareExchange128((LONG64 volatile *)SListHead,
                                             (LONG64)New.Region,
                                             (LONG64)New.Alignment,
                                             (LONG64 *)&Old));
    return (PSLIST_ENTRY)(ULONG_PTR)(Old.Region & AMD64_SLIST_POINTER);
}
