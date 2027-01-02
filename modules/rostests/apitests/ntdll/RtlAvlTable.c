/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL AVL table mutation, indexing and enumeration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct
{
    PULONG Items[127];
    ULONG Allocated;
    ULONG Freed;
    BOOLEAN Fail;
} TABLE_STATE;

static RTL_GENERIC_COMPARE_RESULTS NTAPI
Compare(PRTL_AVL_TABLE Table, PVOID A, PVOID B)
{
    ULONG Left = *(PULONG)A, Right = *(PULONG)B;
    UNREFERENCED_PARAMETER(Table);
    if (Left == Right)
        return GenericEqual;
    return Left < Right ? GenericLessThan : GenericGreaterThan;
}

static PVOID NTAPI
Allocate(PRTL_AVL_TABLE Table, CLONG Size)
{
    TABLE_STATE *State = Table->TableContext;

    ok_eq_long(Size, (CLONG)(sizeof(RTL_BALANCED_LINKS) + sizeof(ULONG)));
    if (State->Fail)
        return NULL;
    ++State->Allocated;
    return RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
}

static VOID NTAPI
Release(PRTL_AVL_TABLE Table, PVOID Buffer)
{
    TABLE_STATE *State = Table->TableContext;
    PULONG Item = (PULONG)((PRTL_BALANCED_LINKS)Buffer + 1);

    ++State->Freed;
    ok_eq_ulong(Table->DeleteCount, State->Freed);
    ok_eq_ulong(Table->NumberGenericTableElements, State->Allocated - State->Freed);
    ok(*Item < ARRAYSIZE(State->Items) && State->Items[*Item] == Item, "Wrong allocation freed\n");
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
}

static NTSTATUS NTAPI
RejectAll(PRTL_AVL_TABLE Table, PVOID Data, PVOID Context)
{
    UNREFERENCED_PARAMETER(Table);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Context);
    return STATUS_NO_MATCH;
}

static LONG
CheckTree(TABLE_STATE *State, PRTL_BALANCED_LINKS Parent, PRTL_BALANCED_LINKS Node,
          ULONG First, ULONG Limit, PULONG Count)
{
    ULONG Key;
    LONG Left, Right;

    if (!Node)
        return 0;
    Key = *(PULONG)(Node + 1);
    if (Key < First || Key >= Limit)
    {
        ok(0, "Out-of-order key %lu in [%lu, %lu)\n", Key, First, Limit);
        return 0;
    }
    ++*Count;
    ok_eq_pointer(Node->Parent, Parent);
    ok_eq_pointer(State->Items[Key], (PULONG)(Node + 1));
    Left = CheckTree(State, Node, Node->LeftChild, First, Key, Count);
    Right = CheckTree(State, Node, Node->RightChild, Key + 1, Limit, Count);
    ok(Right - Left >= -1 && Right - Left <= 1, "Unbalanced key %lu\n", Key);
    ok_eq_long((signed char)Node->Balance, Right - Left);
    return 1 + max(Left, Right);
}

static VOID
CheckTable(PRTL_AVL_TABLE Table)
{
    TABLE_STATE *State = Table->TableContext;
    PRTL_BALANCED_LINKS Root = &Table->BalancedRoot;
    ULONG Count = 0;
    LONG Height;

    ok_eq_pointer(Root->Parent, Root);
    ok_eq_pointer(Root->LeftChild, NULL);
    Height = CheckTree(State, Root, Root->RightChild, 0, ARRAYSIZE(State->Items), &Count);
    ok_eq_ulong(Table->DepthOfTree, Height);
    ok_eq_ulong(RtlNumberGenericTableElementsAvl(Table), Count);
    ok_eq_ulong(Count, State->Allocated - State->Freed);
    ok_eq_int(RtlIsGenericTableEmptyAvl(Table), !Count);
}

START_TEST(RtlAvlTable)
{
    TABLE_STATE State = {0};
    RTL_AVL_TABLE Table;
    TABLE_SEARCH_RESULT Result;
    ULONG Index, Key, Generation;
    PVOID Parent = &State, Cursor, Entry;
    BOOLEAN New;
    RTL_AVL_TABLE Empty;

    RtlZeroMemory(&Empty, sizeof(Empty));
    Empty.BalancedRoot.Parent = &Table.BalancedRoot;
    Empty.CompareRoutine = Compare;
    Empty.AllocateRoutine = Allocate;
    Empty.FreeRoutine = Release;
    Empty.TableContext = &State;
    RtlFillMemory(&Table, sizeof(Table), 0xCC);
    RtlInitializeGenericTableAvl(&Table, Compare, Allocate, Release, &State);
    ok(!memcmp(&Table, &Empty, sizeof(Table)), "The new table is not clear\n");
    CheckTable(&Table);
    Key = 0;
    Entry = RtlLookupElementGenericTableFullAvl(&Table, &Key, &Parent, &Result);
    ok_eq_pointer(Entry, NULL);
    ok_eq_pointer(Parent, &State);
    ok_eq_int(Result, TableEmptyTree);
    State.Fail = TRUE;
    New = TRUE;
    Entry = RtlInsertElementGenericTableAvl(&Table, &Key, sizeof(Key), &New);
    ok_eq_pointer(Entry, NULL);
    ok_eq_int(New, FALSE);
    CheckTable(&Table);
    State.Fail = FALSE;

    /* Visit every key once in two different orders for insertion and deletion. */
    for (Index = 0; Index < ARRAYSIZE(State.Items); ++Index)
    {
        Key = (Index * 53) % ARRAYSIZE(State.Items);
        Parent = NULL;
        Entry = RtlLookupElementGenericTableFullAvl(&Table, &Key, &Parent, &Result);
        ok_eq_pointer(Entry, NULL);
        New = FALSE;
        Entry = RtlInsertElementGenericTableFullAvl(&Table, &Key, sizeof(Key), &New, Parent, Result);
        ok(Entry && New, "Insert failed for %lu\n", Key);
        State.Items[Key] = Entry;
        CheckTable(&Table);
        Entry = RtlInsertElementGenericTableAvl(&Table, &Key, sizeof(Key), &New);
        ok_eq_pointer(Entry, State.Items[Key]);
        ok_eq_int(New, FALSE);
    }

    Cursor = NULL;
    for (Index = 0; Index < ARRAYSIZE(State.Items); ++Index)
    {
        Key = (Index * 79) % ARRAYSIZE(State.Items);
        Entry = RtlGetElementGenericTableAvl(&Table, Key);
        ok_eq_pointer(Entry, State.Items[Key]);
        ok_eq_ulong(Table.WhichOrderedElement, Key);
        ok_eq_pointer(Table.OrderedPointer, (PRTL_BALANCED_LINKS)State.Items[Key] - 1);
        Entry = RtlEnumerateGenericTableWithoutSplayingAvl(&Table, &Cursor);
        ok_eq_pointer(Entry, State.Items[Index]);
    }
    Entry = RtlEnumerateGenericTableWithoutSplayingAvl(&Table, &Cursor);
    ok_eq_pointer(Entry, NULL);
    ok_eq_pointer(Cursor, (PRTL_BALANCED_LINKS)State.Items[Index - 1] - 1);
    Entry = RtlGetElementGenericTableAvl(&Table, MAXULONG);
    ok_eq_pointer(Entry, NULL);

    Cursor = NULL;
    Generation = 77;
    Key = ARRAYSIZE(State.Items);
    for (Index = 0; Index < 2; ++Index)
    {
        Entry = RtlEnumerateGenericTableLikeADirectory(&Table, NULL, NULL, FALSE, &Cursor, &Generation, &Key);
        ok_eq_pointer(Entry, NULL);
        ok_eq_pointer(Cursor, NULL);
        ok_eq_ulong(Generation, 77);
    }
    Cursor = NULL;
    Generation = 77;
    Key = 0;
    Entry = RtlEnumerateGenericTableLikeADirectory(&Table, RejectAll, NULL, FALSE, &Cursor, &Generation, &Key);
    ok_eq_pointer(Entry, NULL);
    ok_eq_pointer(Cursor, NULL);
    ok_eq_ulong(Generation, 77);
    Entry = RtlEnumerateGenericTableAvl(&Table, TRUE);
    ok_eq_pointer(Entry, State.Items[0]);
    for (Index = 0; Index < ARRAYSIZE(State.Items); ++Index)
    {
        Key = (Index * 23) % ARRAYSIZE(State.Items);
        Entry = RtlLookupElementGenericTableAvl(&Table, &Key);
        ok_eq_pointer(Entry, State.Items[Key]);
        ok(RtlDeleteElementGenericTableAvl(&Table, &Key), "Deletion failed for %lu\n", Key);
        if (!Index)
        {
            ok_eq_pointer(Table.RestartKey, NULL);
            Entry = RtlEnumerateGenericTableAvl(&Table, FALSE);
            ok_eq_pointer(Entry, State.Items[1]);
        }
        State.Items[Key] = NULL;
        CheckTable(&Table);
        ok(!RtlDeleteElementGenericTableAvl(&Table, &Key), "Deleted %lu twice\n", Key);
    }
    ok_eq_ulong(State.Freed, ARRAYSIZE(State.Items));
}
