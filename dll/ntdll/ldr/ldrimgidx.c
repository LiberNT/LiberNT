/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Index of the loaded images by address, kept by the loader instead of read from the PEB lists
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntdll.h>
#define NDEBUG
#include <debug.h>

static RTL_RB_TREE LdrpModuleBaseAddressIndex;

#define LDRP_INDEX_ENTRY(Node) CONTAINING_RECORD((Node), LDR_DATA_TABLE_ENTRY, BaseAddressIndexNode)

_Requires_exclusive_lock_held_(LdrpModuleDatatableLock)
VOID
LdrpInsertImageRange(
    _In_ PLDR_DATA_TABLE_ENTRY Entry)
{
    PRTL_BALANCED_NODE Parent = NULL, Node = LdrpModuleBaseAddressIndex.Root;
    ULONG_PTR Base = (ULONG_PTR)Entry->DllBase;
    BOOLEAN Right = FALSE;

    ASSERT(Entry->SizeOfImage != 0);
    ASSERT(!(Entry->Flags & LDRP_IN_INDEXES));

    while (Node != NULL)
    {
        PLDR_DATA_TABLE_ENTRY Current = LDRP_INDEX_ENTRY(Node);

        /* Two mapped images never share an address */
        ASSERT((Base + Entry->SizeOfImage <= (ULONG_PTR)Current->DllBase) ||
               ((ULONG_PTR)Current->DllBase + Current->SizeOfImage <= Base));

        Parent = Node;
        Right = (Base > (ULONG_PTR)Current->DllBase);
        Node = Node->Children[Right];
    }

    RtlRbInsertNodeEx(&LdrpModuleBaseAddressIndex, Parent, Right, &Entry->BaseAddressIndexNode);
    Entry->Flags |= LDRP_IN_INDEXES | LDRP_IN_EXCEPTION_TABLE;
}

_Requires_exclusive_lock_held_(LdrpModuleDatatableLock)
VOID
LdrpRemoveImageRange(
    _In_ PLDR_DATA_TABLE_ENTRY Entry)
{
    if (!(Entry->Flags & LDRP_IN_INDEXES))
        return;

    RtlRbRemoveNode(&LdrpModuleBaseAddressIndex, &Entry->BaseAddressIndexNode);
    RtlZeroMemory(&Entry->BaseAddressIndexNode, sizeof(Entry->BaseAddressIndexNode));
    Entry->Flags &= ~(LDRP_IN_INDEXES | LDRP_IN_EXCEPTION_TABLE);
}

_Requires_lock_held_(LdrpModuleDatatableLock)
PLDR_DATA_TABLE_ENTRY
LdrpFindImageByAddress(
    _In_ PVOID Address)
{
    PRTL_BALANCED_NODE Node = LdrpModuleBaseAddressIndex.Root;
    PLDR_DATA_TABLE_ENTRY Below = NULL;

    while (Node != NULL)
    {
        PLDR_DATA_TABLE_ENTRY Current = LDRP_INDEX_ENTRY(Node);

        if ((ULONG_PTR)Address < (ULONG_PTR)Current->DllBase)
        {
            Node = Node->Left;
        }
        else
        {
            Below = Current;
            Node = Node->Right;
        }
    }

    if ((Below != NULL) && ((ULONG_PTR)Address < (ULONG_PTR)Below->DllBase + Below->SizeOfImage))
        return Below;

    return NULL;
}
