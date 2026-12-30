/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reading and writing what a handle table entry says
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define EX_ENTRY_ATTRIBUTES (OBJ_PROTECT_CLOSE | OBJ_INHERIT | OBJ_AUDIT_OBJECT_CLOSE)

/* What an entry names is aligned like a pool block, and the entry leaves the zero bits out */
#define EX_ENTRY_POINTER_SHIFT (sizeof(PVOID) == 8 ? 4 : 3)
C_ASSERT(MEMORY_ALLOCATION_ALIGNMENT == (1 << EX_ENTRY_POINTER_SHIFT));

FORCEINLINE
PVOID
ExGetEntryPointer(
    _In_ const HANDLE_TABLE_ENTRY *Entry)
{
#ifdef _WIN64
    return (PVOID)((ULONG_PTR)(Entry->LowValue >> 20) << EX_ENTRY_POINTER_SHIFT);
#else
    return (PVOID)((ULONG_PTR)Entry->ObjectPointerBits << EX_ENTRY_POINTER_SHIFT);
#endif
}

FORCEINLINE
ULONG
ExGetEntryAttributes(
    _In_ const HANDLE_TABLE_ENTRY *Entry)
{
#ifdef _WIN64
    return (ULONG)Entry->Attributes;
#else
    return (Entry->Attributes << 1) | Entry->ProtectFromClose;
#endif
}

/* The caller holds the entry, or still has it to itself */
FORCEINLINE
VOID
ExSetEntryAttributes(
    _Inout_ PHANDLE_TABLE_ENTRY Entry,
    _In_ ULONG Attributes)
{
    ASSERT((Attributes & ~EX_ENTRY_ATTRIBUTES) == 0);
    ASSERT(!Entry->Unlocked);

#ifdef _WIN64
    Entry->Attributes = Attributes;
#else
    Entry->Attributes = Attributes >> 1;
    Entry->ProtectFromClose = Attributes & OBJ_PROTECT_CLOSE;
#endif
}

FORCEINLINE
VOID
ExInitializeEntry(
    _Out_ PHANDLE_TABLE_ENTRY Entry,
    _In_ PVOID Pointer,
    _In_ ULONG Attributes,
    _In_ ACCESS_MASK GrantedAccess)
{
    ASSERT(Pointer != NULL);
    ASSERT(((ULONG_PTR)Pointer & (MEMORY_ALLOCATION_ALIGNMENT - 1)) == 0);

    Entry->LowValue = 0;
    Entry->HighValue = 0;
    Entry->ObjectPointerBits = (ULONG_PTR)Pointer >> EX_ENTRY_POINTER_SHIFT;
    Entry->GrantedAccessBits = GrantedAccess;
    ExSetEntryAttributes(Entry, Attributes);

    ASSERT(ExGetEntryPointer(Entry) == Pointer);
}
