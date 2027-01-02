/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Page-backed handle tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

VOID
NTAPI
RtlInitializeHandleTable(ULONG Count, ULONG EntrySize, PRTL_HANDLE_TABLE Table)
{
    ASSERT(Table != NULL);
    RtlZeroMemory(Table, sizeof(*Table));
    Table->MaximumNumberOfHandles = Count;
    Table->SizeOfHandleTableEntry = EntrySize;
}

static BOOLEAN
RtlpGrowHandles(PRTL_HANDLE_TABLE Table)
{
    PRTL_HANDLE_TABLE_ENTRY Entry, Next = NULL;
    ULONG Stride = Table->SizeOfHandleTableEntry;
    PVOID Base;
    SIZE_T Size, Offset;
    NTSTATUS Status;

    ASSERT(Table->FreeHandles == NULL);
    if (Stride < sizeof(*Entry) || Stride > PAGE_SIZE || Stride % sizeof(*Entry))
        return FALSE;

    if (!Table->CommittedHandles)
    {
        if (!Table->MaximumNumberOfHandles || Table->MaximumNumberOfHandles > MAXULONG_PTR / Stride)
            return FALSE;

        Size = (SIZE_T)Table->MaximumNumberOfHandles * Stride;
        Base = NULL;
        Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size, MEM_RESERVE, PAGE_READWRITE);
        if (!NT_SUCCESS(Status))
            return FALSE;

        ASSERT(Base != NULL);
        ASSERT(Size >= Stride);
        Table->CommittedHandles = Base;
        Table->UnCommittedHandles = Base;
        Table->MaxReservedHandles = (PRTL_HANDLE_TABLE_ENTRY)((PUCHAR)Base + Size);
    }

    Base = Table->UnCommittedHandles;
    if ((ULONG_PTR)Base >= (ULONG_PTR)Table->MaxReservedHandles)
        return FALSE;

    Size = PAGE_SIZE;
    ASSERT((ULONG_PTR)Table->MaxReservedHandles - (ULONG_PTR)Base >= Size);
    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size, MEM_COMMIT, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        return FALSE;

    ASSERT(Base == Table->UnCommittedHandles);
    ASSERT(Size == PAGE_SIZE);
    Table->UnCommittedHandles = (PRTL_HANDLE_TABLE_ENTRY)((PUCHAR)Base + Size);
    ASSERT((ULONG_PTR)Table->UnCommittedHandles <= (ULONG_PTR)Table->MaxReservedHandles);

    for (Offset = Size - Size % Stride; Offset; Offset -= Stride)
    {
        Entry = (PRTL_HANDLE_TABLE_ENTRY)((PUCHAR)Base + Offset - Stride);
        Entry->NextFree = Next;
        Next = Entry;
    }

    ASSERT(Next == Base);
    Table->FreeHandles = Next;
    return TRUE;
}

PRTL_HANDLE_TABLE_ENTRY
NTAPI
RtlAllocateHandle(PRTL_HANDLE_TABLE Table, PULONG Index)
{
    PRTL_HANDLE_TABLE_ENTRY Entry;

    ASSERT(Table != NULL);
    if (!Table->FreeHandles && !RtlpGrowHandles(Table))
        return NULL;

    Entry = Table->FreeHandles;
    ASSERT(Entry != NULL);
    ASSERT((ULONG_PTR)Entry >= (ULONG_PTR)Table->CommittedHandles);
    ASSERT((ULONG_PTR)Entry < (ULONG_PTR)Table->UnCommittedHandles);
    Table->FreeHandles = Entry->NextFree;
    Entry->NextFree = NULL;
    if (Index)
        *Index = (ULONG)(((PUCHAR)Entry - (PUCHAR)Table->CommittedHandles) / Table->SizeOfHandleTableEntry);
    return Entry;
}

BOOLEAN
NTAPI
RtlIsValidHandle(PRTL_HANDLE_TABLE Table, PRTL_HANDLE_TABLE_ENTRY Entry)
{
    ULONG_PTR Address = (ULONG_PTR)Entry;
    ULONG Size;

    ASSERT(Table != NULL);
    if (Address < (ULONG_PTR)Table->CommittedHandles || Address >= (ULONG_PTR)Table->UnCommittedHandles)
        return FALSE;

    Size = Table->SizeOfHandleTableEntry;
    ASSERT(Size >= sizeof(*Entry));
    if ((Address % PAGE_SIZE) % Size || Size > PAGE_SIZE - Address % PAGE_SIZE)
        return FALSE;

    return (Entry->Flags & RTL_HANDLE_VALID) != 0;
}

BOOLEAN
NTAPI
RtlIsValidIndexHandle(PRTL_HANDLE_TABLE Table, ULONG Index, PRTL_HANDLE_TABLE_ENTRY *Result)
{
    SIZE_T Bytes;
    PRTL_HANDLE_TABLE_ENTRY Entry;

    ASSERT(Table != NULL);
    ASSERT(Result != NULL);
    if (!Table->CommittedHandles)
        return FALSE;

    Bytes = (ULONG_PTR)Table->UnCommittedHandles - (ULONG_PTR)Table->CommittedHandles;
    ASSERT(Table->SizeOfHandleTableEntry >= sizeof(*Entry));
    if (Index >= Bytes / Table->SizeOfHandleTableEntry)
        return FALSE;

    Entry = (PRTL_HANDLE_TABLE_ENTRY)((PUCHAR)Table->CommittedHandles + (SIZE_T)Index * Table->SizeOfHandleTableEntry);
    if (!RtlIsValidHandle(Table, Entry))
        return FALSE;

    *Result = Entry;
    return TRUE;
}

BOOLEAN
NTAPI
RtlFreeHandle(PRTL_HANDLE_TABLE Table, PRTL_HANDLE_TABLE_ENTRY Entry)
{
    if (!RtlIsValidHandle(Table, Entry))
        return FALSE;

    RtlZeroMemory(Entry, Table->SizeOfHandleTableEntry);
    Entry->NextFree = Table->FreeHandles;
    Table->FreeHandles = Entry;
    return TRUE;
}

VOID
NTAPI
RtlDestroyHandleTable(PRTL_HANDLE_TABLE Table)
{
    PVOID Base;
    SIZE_T Size = 0;
    NTSTATUS Status;

    ASSERT(Table != NULL);
    Base = Table->CommittedHandles;
    if (Base)
    {
        Status = NtFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_RELEASE);
        ASSERT(NT_SUCCESS(Status));
        UNREFERENCED_PARAMETER(Status);
    }
}
