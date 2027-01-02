/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Generic table lookup hints, insertion order and callback state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct
{
    ULONG Comparisons;
    ULONG Count;
    BOOLEAN Fail;
} TABLE_STATE;

static RTL_GENERIC_COMPARE_RESULTS
NTAPI
CompareKeys(PRTL_GENERIC_TABLE Table, PVOID Key, PVOID Stored)
{
    TABLE_STATE *State = Table->TableContext;
    ULONG First = *(PULONG)Key, Second = *(PULONG)Stored;

    ++State->Comparisons;
    return First == Second ? GenericEqual : First < Second ? GenericLessThan : GenericGreaterThan;
}

static PVOID
NTAPI
AllocateEntry(PRTL_GENERIC_TABLE Table, CLONG Size)
{
    TABLE_STATE *State = Table->TableContext;
    PVOID Entry;

    if (State->Fail)
        return NULL;
    Entry = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Entry)
        ++State->Count;
    return Entry;
}

static VOID
NTAPI
FreeEntry(PRTL_GENERIC_TABLE Table, PVOID Entry)
{
    TABLE_STATE *State = Table->TableContext;

    --State->Count;
    ok_eq_ulong(RtlNumberGenericTableElements(Table), State->Count);
    ok_eq_ulong(Table->WhichOrderedElement, 0);
    ok_eq_pointer(Table->OrderedPointer, &Table->InsertOrderList);
    ok(HeapFree(GetProcessHeap(), 0, Entry), "Could not free entry\n");
}

START_TEST(RtlOrderedTable)
{
    ULONG Keys[] = {3, 1, 5, 0, 2, 4, 6};
    TABLE_STATE State = {0};
    RTL_GENERIC_TABLE Table;
    TABLE_SEARCH_RESULT Where;
    PVOID Parent = NULL, Restart = NULL, Last, Root;
    PULONG Data[ARRAYSIZE(Keys)], Value;
    ULONG Index, Missing = 7;
    BOOLEAN Created;

    RtlInitializeGenericTable(&Table, CompareKeys, AllocateEntry, FreeEntry, &State);
    for (Index = 0; Index < ARRAYSIZE(Keys); ++Index)
    {
        Root = Table.TableRoot;
        Value = RtlLookupElementGenericTableFull(&Table, &Keys[Index], &Parent, &Where);
        ok_eq_pointer(Value, NULL);
        ok_eq_pointer(Table.TableRoot, Root);
        if (Index == 0)
            ok_eq_ulong(Where, TableEmptyTree);
        else
            ok(Where == TableInsertAsLeft || Where == TableInsertAsRight, "Missing insertion hint\n");

        State.Comparisons = 0;
        Created = FALSE;
        Value = RtlInsertElementGenericTableFull(&Table, &Keys[Index], sizeof(ULONG), &Created, Parent, Where);
        ok(Created && Value && *Value == Keys[Index], "Failed to insert key %lu\n", Keys[Index]);
        if (!Value)
            goto Cleanup;
        Data[Index] = Value;
        ok_eq_ulong(State.Comparisons, 0);
        ok_eq_ulong(State.Count, Index + 1);
    }

    Value = RtlLookupElementGenericTableFull(&Table, &Keys[0], &Parent, &Where);
    ok_eq_ulong(Where, TableFoundNode);
    ok_eq_pointer(Value, Data[0]);
    ok_eq_pointer(Parent, Table.TableRoot);
    State.Fail = TRUE;
    Value = RtlInsertElementGenericTable(&Table, &Keys[0], sizeof(ULONG), &Created);
    ok_eq_pointer(Value, Data[0]);
    ok(!Created, "Duplicate inserted\n");
    Root = Table.TableRoot;
    Created = TRUE;
    Value = RtlInsertElementGenericTable(&Table, &Missing, sizeof(ULONG), &Created);
    ok_eq_pointer(Value, NULL);
    ok(!Created, "Allocation failure reported a new entry\n");
    ok_eq_pointer(Table.TableRoot, Root);
    ok_eq_ulong(RtlNumberGenericTableElements(&Table), ARRAYSIZE(Keys));

    for (Index = 0; Index < ARRAYSIZE(Keys); ++Index)
    {
        Value = RtlEnumerateGenericTableWithoutSplaying(&Table, &Restart);
        ok(Value && *Value == Index, "Incorrect key at position %lu\n", Index);
        ok_eq_pointer(Table.TableRoot, Root);
        ok_eq_pointer(RtlGetElementGenericTable(&Table, Index), Data[Index]);
        ok_eq_ulong(Table.WhichOrderedElement, Index + 1);
    }
    Last = Restart;
    ok_eq_pointer(RtlEnumerateGenericTableWithoutSplaying(&Table, &Restart), NULL);
    ok_eq_pointer(Restart, Last);
    ok_eq_pointer(RtlGetElementGenericTable(&Table, MAXULONG), NULL);
    ok_eq_pointer(RtlGetElementGenericTable(&Table, 1), Data[1]);
    ok(RtlDeleteElementGenericTable(&Table, &Keys[1]), "Delete failed\n");
    ok_eq_pointer(RtlGetElementGenericTable(&Table, 1), Data[2]);
    ok_eq_pointer(RtlEnumerateGenericTable(&Table, TRUE), Data[3]);
    ok_eq_pointer(RtlEnumerateGenericTable(&Table, FALSE), Data[4]);

Cleanup:
    for (Index = 0; Index < ARRAYSIZE(Keys); ++Index)
        RtlDeleteElementGenericTable(&Table, &Keys[Index]);
    ok_eq_ulong(State.Count, 0);
    ok(RtlIsGenericTableEmpty(&Table), "Still populated\n");
}
