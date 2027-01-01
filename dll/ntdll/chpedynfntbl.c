/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dynamic function tables of emulated AMD64 code
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <chpeamd64.h>

#define NDEBUG
#include <debug.h>

#define RtlAvlInsertNodeEx ChpepAvlInsertNodeEx
#define RtlAvlRemoveNode ChpepAvlRemoveNode
#include "../../sdk/lib/rtl/avltree.inl"

#define FUNCTION_TABLE_ENTRY CHPE_AMD64_RUNTIME_FUNCTION
#define FUNCTION_TABLE_HISTORY CHPE_AMD64_HISTORY_TABLE
#define FUNCTION_TABLE_CDECL NTAPI
#define FUNCTION_TABLE_API(Name) ChpepAmd64##Name
#define FUNCTION_TABLE_LOOKUP ChpepAmd64LookupDynamicFunctionEntry
#define FUNCTION_TABLE_ENTRY_END(Base, Entry) ((ULONG64)(Entry)->EndAddress)
#define FUNCTION_TABLE_ALLOCATE(Bytes) RtlAllocateHeap(RtlGetProcessHeap(), 0, (Bytes))
#define FUNCTION_TABLE_FREE(Table) RtlFreeHeap(RtlGetProcessHeap(), 0, (Table))

#include "../../sdk/lib/rtl/functiontables.inl"
