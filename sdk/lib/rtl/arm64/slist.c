/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARM64 singly linked list headers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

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
}

PSLIST_ENTRY
NTAPI
RtlFirstEntrySList(
    _In_ const SLIST_HEADER *SListHead)
{
    return (PSLIST_ENTRY)(ULONG_PTR)ReadULong64Acquire(&SListHead->Region);
}

WORD
NTAPI
RtlQueryDepthSList(
    _In_ PSLIST_HEADER SListHead)
{
    return (WORD)ReadULong64NoFence(&SListHead->Alignment);
}
