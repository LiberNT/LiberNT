/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Splay-backed generic tables with insertion-order indexing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

/* The caller serializes access, including lookups that rotate the tree.
 * Each allocation belongs to both indices until deletion unlinks it. */
typedef struct DECLSPEC_ALIGN(8)
{
    RTL_SPLAY_LINKS Links;
    LIST_ENTRY Order;
} RTL_ORDERED_ENTRY, *PRTL_ORDERED_ENTRY;

C_ASSERT(FIELD_OFFSET(RTL_ORDERED_ENTRY, Links) == 0);
C_ASSERT(sizeof(RTL_ORDERED_ENTRY) % sizeof(ULONGLONG) == 0);
C_ASSERT(sizeof(RTL_ORDERED_ENTRY) <= MAXULONG);

static PVOID
RtlpTableData(PRTL_SPLAY_LINKS Links)
{
    ASSERT(Links != NULL);
    return (PRTL_ORDERED_ENTRY)Links + 1;
}

static VOID
RtlpRewindTable(PRTL_GENERIC_TABLE Table)
{
    Table->OrderedPointer = &Table->InsertOrderList;
    Table->WhichOrderedElement = 0;
}

VOID
NTAPI
RtlInitializeGenericTable(PRTL_GENERIC_TABLE Table,
                          PRTL_GENERIC_COMPARE_ROUTINE Compare,
                          PRTL_GENERIC_ALLOCATE_ROUTINE Allocate,
                          PRTL_GENERIC_FREE_ROUTINE Free,
                          PVOID Context)
{
    ASSERT(Table != NULL);
    ASSERT(Compare != NULL);
    Table->TableRoot = NULL;
    InitializeListHead(&Table->InsertOrderList);
    RtlpRewindTable(Table);
    Table->NumberGenericTableElements = 0;
    Table->CompareRoutine = Compare;
    Table->AllocateRoutine = Allocate;
    Table->FreeRoutine = Free;
    Table->TableContext = Context;
}

ULONG
NTAPI
RtlNumberGenericTableElements(PRTL_GENERIC_TABLE Table)
{
    ASSERT(Table != NULL);
    ASSERT((Table->TableRoot == NULL) == (Table->NumberGenericTableElements == 0));
    return Table->NumberGenericTableElements;
}

BOOLEAN
NTAPI
RtlIsGenericTableEmpty(PRTL_GENERIC_TABLE Table)
{
    ASSERT(Table != NULL);
    ASSERT((Table->TableRoot == NULL) == IsListEmpty(&Table->InsertOrderList));
    return Table->TableRoot == NULL;
}

/* Return a reusable insertion hint without disturbing the current root. */
TABLE_SEARCH_RESULT
NTAPI
RtlpFindGenericTableNodeOrParent(PRTL_GENERIC_TABLE Table, PVOID Key, PVOID *Location)
{
    PRTL_SPLAY_LINKS Node;
    RTL_GENERIC_COMPARE_RESULTS Comparison;

    ASSERT(Table != NULL);
    ASSERT(Location != NULL);
    Node = Table->TableRoot;
    if (!Node)
    {
        *Location = NULL;
        return TableEmptyTree;
    }

    ASSERT(RtlIsRoot(Node));
    for (;;)
    {
        *Location = Node;
        Comparison = Table->CompareRoutine(Table, Key, RtlpTableData(Node));
        if (Comparison == GenericEqual)
            return TableFoundNode;

        if (Comparison == GenericLessThan)
        {
            if (!Node->LeftChild)
                return TableInsertAsLeft;
            Node = Node->LeftChild;
        }
        else
        {
            ASSERT(Comparison == GenericGreaterThan);
            if (!Node->RightChild)
                return TableInsertAsRight;
            Node = Node->RightChild;
        }
    }
}

PVOID
NTAPI
RtlLookupElementGenericTableFull(PRTL_GENERIC_TABLE Table,
                                 PVOID Key,
                                 PVOID *Location,
                                 TABLE_SEARCH_RESULT *Result)
{
    ASSERT(Result != NULL);
    *Result = RtlpFindGenericTableNodeOrParent(Table, Key, Location);
    if (*Result != TableFoundNode)
        return NULL;

    Table->TableRoot = RtlSplay(*Location);
    return RtlpTableData(Table->TableRoot);
}

PVOID
NTAPI
RtlLookupElementGenericTable(PRTL_GENERIC_TABLE Table, PVOID Key)
{
    TABLE_SEARCH_RESULT Result;
    PVOID Location;

    return RtlLookupElementGenericTableFull(Table, Key, &Location, &Result);
}

PVOID
NTAPI
RtlInsertElementGenericTableFull(PRTL_GENERIC_TABLE Table,
                                 PVOID Buffer,
                                 CLONG Size,
                                 PBOOLEAN Created,
                                 PVOID Location,
                                 TABLE_SEARCH_RESULT Result)
{
    PRTL_SPLAY_LINKS Parent = Location;
    PRTL_ORDERED_ENTRY Entry;

    ASSERT(Table != NULL);
    if (Created)
        *Created = FALSE;

    if (Result == TableFoundNode)
    {
        ASSERT(Parent != NULL);
        Table->TableRoot = RtlSplay(Parent);
        return RtlpTableData(Parent);
    }

    if (Size > MAXULONG - sizeof(*Entry) || Table->NumberGenericTableElements == MAXULONG)
        return NULL;

    ASSERT(Result == TableEmptyTree || Result == TableInsertAsLeft || Result == TableInsertAsRight);
    ASSERT((Result == TableEmptyTree) == (Table->TableRoot == NULL));
    ASSERT(Result == TableEmptyTree || Parent != NULL);
    ASSERT(Table->AllocateRoutine != NULL);
    Entry = Table->AllocateRoutine(Table, (CLONG)sizeof(*Entry) + Size);
    if (!Entry)
        return NULL;

    RtlInitializeSplayLinks(&Entry->Links);
    if (Size)
        RtlCopyMemory(Entry + 1, Buffer, Size);

    if (Result == TableInsertAsLeft)
    {
        ASSERT(!Parent->LeftChild);
        RtlInsertAsLeftChild(Parent, &Entry->Links);
    }
    else if (Result == TableInsertAsRight)
    {
        ASSERT(!Parent->RightChild);
        RtlInsertAsRightChild(Parent, &Entry->Links);
    }

    InsertTailList(&Table->InsertOrderList, &Entry->Order);
    ++Table->NumberGenericTableElements;
    Table->TableRoot = RtlSplay(&Entry->Links);
    if (Created)
        *Created = TRUE;
    return Entry + 1;
}

PVOID
NTAPI
RtlInsertElementGenericTable(PRTL_GENERIC_TABLE Table, PVOID Buffer, CLONG Size, PBOOLEAN Created)
{
    PVOID Location;
    TABLE_SEARCH_RESULT Result;

    Result = RtlpFindGenericTableNodeOrParent(Table, Buffer, &Location);
    return RtlInsertElementGenericTableFull(Table, Buffer, Size, Created, Location, Result);
}

BOOLEAN
NTAPI
RtlDeleteElementGenericTable(PRTL_GENERIC_TABLE Table, PVOID Key)
{
    PVOID Location;
    PRTL_ORDERED_ENTRY Entry;

    if (RtlpFindGenericTableNodeOrParent(Table, Key, &Location) != TableFoundNode)
        return FALSE;

    Entry = Location;
    ASSERT(Table->NumberGenericTableElements != 0);
    Table->TableRoot = RtlDelete(&Entry->Links);
    RemoveEntryList(&Entry->Order);
    --Table->NumberGenericTableElements;
    RtlpRewindTable(Table);

    /* A free callback must observe the post-deletion count and cursor. */
    ASSERT((Table->TableRoot == NULL) == (Table->NumberGenericTableElements == 0));
    ASSERT(Table->FreeRoutine != NULL);
    Table->FreeRoutine(Table, Entry);
    return TRUE;
}

static PRTL_SPLAY_LINKS
RtlpNextTableNode(PRTL_GENERIC_TABLE Table, PRTL_SPLAY_LINKS Previous)
{
    PRTL_SPLAY_LINKS Node;

    if (Previous)
        return RtlRealSuccessor(Previous);

    Node = Table->TableRoot;
    while (Node && Node->LeftChild)
        Node = Node->LeftChild;
    return Node;
}

PVOID
NTAPI
RtlEnumerateGenericTable(PRTL_GENERIC_TABLE Table, BOOLEAN Restart)
{
    PRTL_SPLAY_LINKS Next;

    ASSERT(Table != NULL);
    Next = RtlpNextTableNode(Table, Restart ? NULL : Table->TableRoot);
    if (!Next)
        return NULL;

    Table->TableRoot = RtlSplay(Next);
    return RtlpTableData(Next);
}

PVOID
NTAPI
RtlEnumerateGenericTableWithoutSplaying(PRTL_GENERIC_TABLE Table, PVOID *RestartKey)
{
    PRTL_SPLAY_LINKS Next;

    ASSERT(Table != NULL);
    ASSERT(RestartKey != NULL);
    Next = RtlpNextTableNode(Table, *RestartKey);
    if (!Next)
        return NULL;

    *RestartKey = Next;
    return RtlpTableData(Next);
}

PVOID
NTAPI
RtlGetElementGenericTable(PRTL_GENERIC_TABLE Table, ULONG Index)
{
    PLIST_ENTRY Cursor;
    ULONG Count, Position, Target, Distance;

    ASSERT(Table != NULL);
    Count = Table->NumberGenericTableElements;
    if (Index >= Count)
        return NULL;

    /* Ordinal zero denotes the list head. Choose the shortest walk from
     * the cached position, the first entry or the last entry. */
    Target = Index + 1;
    Cursor = Table->OrderedPointer;
    Position = Table->WhichOrderedElement;
    ASSERT(Position <= Count);
    ASSERT((Position == 0) == (Cursor == &Table->InsertOrderList));
    Distance = Position < Target ? Target - Position : Position - Target;
    if (Index < Distance)
    {
        Position = 1;
        Cursor = Table->InsertOrderList.Flink;
        Distance = Index;
    }
    if (Count - Target < Distance)
    {
        Position = Count;
        Cursor = Table->InsertOrderList.Blink;
    }

    while (Position < Target)
    {
        Cursor = Cursor->Flink;
        ++Position;
    }
    while (Position > Target)
    {
        Cursor = Cursor->Blink;
        --Position;
    }

    ASSERT(Cursor != &Table->InsertOrderList);
    Table->WhichOrderedElement = Target;
    Table->OrderedPointer = Cursor;
    return CONTAINING_RECORD(Cursor, RTL_ORDERED_ENTRY, Order) + 1;
}
