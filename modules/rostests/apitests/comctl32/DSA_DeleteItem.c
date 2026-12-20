/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check DSA_DeleteItem results, array contents and reuse after deleting the last item
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

static void
CheckDelete(HDSA Array, INT Index, BOOL Expected, INT Count, const INT *Values)
{
    BOOL Result = DSA_DeleteItem(Array, Index);
    INT i;

    ok(Result == Expected, "Delete %d returned %d, expected %d\n", Index, Result, Expected);
    ok(DSA_GetItemCount(Array) == Count, "Delete %d left %d items, expected %d\n",
       Index, DSA_GetItemCount(Array), Count);
    for (i = 0; i < Count; ++i)
    {
        const INT *Item = DSA_GetItemPtr(Array, i);
        ok(Item && *Item == Values[i], "Delete %d left the wrong item at %d, expected %d\n",
           Index, i, Values[i]);
    }
    ok(!DSA_GetItemPtr(Array, Count), "Delete %d left item %d accessible\n", Index, Count);
}

static void
CheckArray(INT Grow)
{
    INT Values[] = {11, 22, 33, 44};
    const INT Remaining[] = {11, 22, 44};
    HDSA Array = DSA_Create(sizeof(INT), Grow);
    INT i, Result;

    ok(Array != NULL, "DSA_Create failed with growth %d\n", Grow);
    if (!Array)
        return;

    CheckDelete(Array, 0, FALSE, 0, NULL);
    for (i = 0; i < (INT)ARRAYSIZE(Values); ++i)
    {
        Result = DSA_AppendItem(Array, &Values[i]);
        ok(Result == i, "Append returned %d, expected %d\n", Result, i);
        if (Result != i)
            goto Cleanup;
    }

    CheckDelete(Array, -1, FALSE, 4, Values);
    CheckDelete(Array, 4, FALSE, 4, Values);
    CheckDelete(Array, 2, TRUE, 3, Remaining);
    CheckDelete(Array, 0, TRUE, 2, Remaining + 1);
    CheckDelete(Array, 1, TRUE, 1, Remaining + 1);
    CheckDelete(Array, 0, TRUE, 0, NULL);
    CheckDelete(Array, 0, FALSE, 0, NULL);
    Result = DSA_AppendItem(Array, &Values[0]);
    ok(Result == 0, "Append to emptied array returned %d\n", Result);
    CheckDelete(Array, 1, FALSE, 1, Values);
    CheckDelete(Array, 0, TRUE, 0, NULL);

Cleanup:
    ok(DSA_Destroy(Array), "DSA_Destroy failed with growth %d\n", Grow);
}

START_TEST(DSA_DeleteItem)
{
    CheckArray(1);
    CheckArray(4);
}
