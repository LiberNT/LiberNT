/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dynamic function tables of the native architecture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define TAG_FUNCTION_TABLE 'tfDP'

VOID
NTAPI
RtlAvlInsertNodeEx(
    _Inout_ PRTL_AVL_TREE Tree,
    _In_opt_ PRTL_BALANCED_NODE Parent,
    _In_ BOOLEAN Right,
    _Inout_ PRTL_BALANCED_NODE Node);

VOID
NTAPI
RtlAvlRemoveNode(
    _Inout_ PRTL_AVL_TREE Tree,
    _Inout_ PRTL_BALANCED_NODE Node);

ULONG
NTAPI
RtlpRuntimeFunctionLength(
    _In_ ULONG_PTR ImageBase,
    _In_ PRUNTIME_FUNCTION FunctionEntry);

#define FUNCTION_TABLE_ENTRY RUNTIME_FUNCTION
#define FUNCTION_TABLE_HISTORY UNWIND_HISTORY_TABLE
#define FUNCTION_TABLE_CDECL __cdecl
#define FUNCTION_TABLE_API(Name) Rtl##Name
#define FUNCTION_TABLE_LOOKUP RtlpLookupDynamicFunctionEntry
#define FUNCTION_TABLE_ENTRY_END(Base, Entry) \
    ((ULONG64)(Entry)->BeginAddress + RtlpRuntimeFunctionLength((Base), (Entry)))
#define FUNCTION_TABLE_ALLOCATE(Bytes) RtlpAllocateMemory((Bytes), TAG_FUNCTION_TABLE)
#define FUNCTION_TABLE_FREE(Table) RtlpFreeMemory((Table), TAG_FUNCTION_TABLE)

#include "functiontables.inl"
