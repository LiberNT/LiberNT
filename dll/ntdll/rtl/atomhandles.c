/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory, lock and handles of user-mode atom tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#define NDEBUG
#include <debug.h>

#define RTLP_ATOM_HANDLE_COUNT 0x4000

typedef struct _RTLP_ATOM_HANDLE
{
    RTL_HANDLE_TABLE_ENTRY Handle;
    PRTL_ATOM_TABLE_ENTRY Entry;
} RTLP_ATOM_HANDLE, *PRTLP_ATOM_HANDLE;

C_ASSERT(sizeof(RTLP_ATOM_HANDLE) % sizeof(RTL_HANDLE_TABLE_ENTRY) == 0);
C_ASSERT(MAXINTATOM + RTLP_ATOM_HANDLE_COUNT - 1 == MAXUSHORT);

PRTL_ATOM_TABLE
RtlpAllocAtomTable(
    _In_ ULONG Size)
{
    ASSERT(Size >= FIELD_OFFSET(RTL_ATOM_TABLE, Buckets));
    return RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size);
}

VOID
RtlpFreeAtomTable(
    _In_ PRTL_ATOM_TABLE Table)
{
    RtlFreeHeap(RtlGetProcessHeap(), 0, Table);
}

PRTL_ATOM_TABLE_ENTRY
RtlpAllocAtomTableEntry(
    _In_ ULONG Size)
{
    ASSERT(Size > FIELD_OFFSET(RTL_ATOM_TABLE_ENTRY, Name));
    return RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size);
}

VOID
RtlpFreeAtomTableEntry(
    _In_ PRTL_ATOM_TABLE_ENTRY Entry)
{
    RtlFreeHeap(RtlGetProcessHeap(), 0, Entry);
}

NTSTATUS
RtlpInitAtomTableLock(
    _Inout_ PRTL_ATOM_TABLE Table)
{
    return RtlInitializeCriticalSection(&Table->CriticalSection);
}

VOID
RtlpDestroyAtomTableLock(
    _Inout_ PRTL_ATOM_TABLE Table)
{
    RtlDeleteCriticalSection(&Table->CriticalSection);
}

BOOLEAN
RtlpLockAtomTable(
    _Inout_ PRTL_ATOM_TABLE Table)
{
    return NT_SUCCESS(RtlEnterCriticalSection(&Table->CriticalSection));
}

VOID
RtlpUnlockAtomTable(
    _Inout_ PRTL_ATOM_TABLE Table)
{
    RtlLeaveCriticalSection(&Table->CriticalSection);
}

BOOLEAN
RtlpCreateAtomHandleTable(
    _Inout_ PRTL_ATOM_TABLE Table)
{
    RtlInitializeHandleTable(RTLP_ATOM_HANDLE_COUNT, sizeof(RTLP_ATOM_HANDLE), &Table->RtlHandleTable);
    return TRUE;
}

VOID
RtlpDestroyAtomHandleTable(
    _Inout_ PRTL_ATOM_TABLE Table)
{
    RtlDestroyHandleTable(&Table->RtlHandleTable);
}

BOOLEAN
RtlpCreateAtomHandle(
    _Inout_ PRTL_ATOM_TABLE Table,
    _Inout_ PRTL_ATOM_TABLE_ENTRY Entry)
{
    PRTLP_ATOM_HANDLE Handle;
    ULONG Index;

    Handle = (PRTLP_ATOM_HANDLE)RtlAllocateHandle(&Table->RtlHandleTable, &Index);
    if (Handle == NULL)
        return FALSE;

    if (Index >= RTLP_ATOM_HANDLE_COUNT)
    {
        Handle->Handle.Flags = RTL_HANDLE_VALID;
        RtlFreeHandle(&Table->RtlHandleTable, &Handle->Handle);
        return FALSE;
    }

    Handle->Entry = Entry;
    Handle->Handle.Flags = RTL_HANDLE_VALID;
    Entry->HandleIndex = (USHORT)Index;
    Entry->Atom = (RTL_ATOM)(MAXINTATOM + Index);
    return TRUE;
}

VOID
RtlpFreeAtomHandle(
    _Inout_ PRTL_ATOM_TABLE Table,
    _In_ PRTL_ATOM_TABLE_ENTRY Entry)
{
    PRTL_HANDLE_TABLE_ENTRY Handle;

    if (RtlIsValidIndexHandle(&Table->RtlHandleTable, Entry->HandleIndex, &Handle))
    {
        ASSERT(((PRTLP_ATOM_HANDLE)Handle)->Entry == Entry);
        RtlFreeHandle(&Table->RtlHandleTable, Handle);
    }
}

PRTL_ATOM_TABLE_ENTRY
RtlpGetAtomEntry(
    _In_ PRTL_ATOM_TABLE Table,
    _In_ ULONG Index)
{
    PRTL_HANDLE_TABLE_ENTRY Handle;

    if (!RtlIsValidIndexHandle(&Table->RtlHandleTable, Index, &Handle))
        return NULL;

    ASSERT(((PRTLP_ATOM_HANDLE)Handle)->Entry != NULL);
    return ((PRTLP_ATOM_HANDLE)Handle)->Entry;
}
